// SPDX-License-Identifier: GPL-2.0
/*
 * HiChip HC16xx 2D graphics engine (GE).
 *
 * The engine reads a queue of 32-bit command words from memory and draws
 * stretched, blended and copied rectangles. This driver owns the block (clock,
 * reset, registers) and one DMA-coherent command queue that a single process
 * maps and fills. The words are not interpreted here - the players document
 * them. Pictures are read from the framebuffer, which userspace already maps,
 * or from a picture buffer the driver allocates on request.
 *
 * The picture buffer is for emulators that keep their own video memory: they
 * put it there and the engine stretches the frame straight out of it, where a
 * copy into the framebuffer would cost the CPU about 2 ms per frame. It is
 * mapped cached, because the CPU reads it as much as it writes it, and
 * HC16XX_GE_SYNC writes a range back before a queue reads it. The data cache
 * of the 74Kc can alias (a 4 KiB page, 8 KiB per way): a line written through
 * the user mapping is only found by a write-back through the kernel's own
 * address when both addresses have the same page colour. The buffer starts
 * on a 64 KiB boundary (checked) and is mapped at a 64 KiB offset, so the
 * colours match; MIPS mmap() places a shared mapping by its offset's colour
 * and refuses a MAP_FIXED address of the wrong colour.
 *
 * Register map and set-up sequence come from the factory kernel's driver and
 * its libge, checked on the console (2026-11-27): registers at 0x18806000
 * (0x2000 bytes), clock gate bit 4 (0 = clock on), reset bit 4. A queue is
 * finished when the engine's read pointer has moved past the last word and the
 * busy bit has dropped.
 *
 * At the end of a queue the engine also sets bit 0 of the status register and
 * raises intc line 4 until that value is written back, as the factory
 * interrupt handler does. Checked on the console: with the handler in place
 * 1000 queues waited 60 us on average, against the 100 ms sleep each would
 * have hit without it. The wait still ends on the registers, and polls them
 * for the full timeout when no interrupt is available or none comes.
 *
 * The block is put into a known state at probe, open, reset, timeout and
 * release, so nothing here relies on what ran before. A second open is
 * refused: the queue and its addresses are shared state.
 *
 * Pictures at the vertical blank (HC16XX_GE_PRESENT, 2026-12-02): a player
 * hands over the queue that puts a picture on the screen, and an hrtimer
 * starts it in the window around the next blank, where the engine (which
 * writes the screen several times faster than it is scanned out) stays clear
 * of the scan-out: no tearing, and the player does not have to be there at
 * that moment. The phase comes from the display driver's line counter
 * (hc16xx_gma_scan, a register read). A picture queue never runs while
 * another queue does: if the engine is still busy in the window, the
 * completion interrupt and a short retry timer start it as soon as it is free,
 * still inside the window, or else in the next one.
 *
 * Opening the device is a grant of physical memory access. The queue holds
 * physical addresses that the engine reads and writes without any check, so
 * whoever fills it can overwrite any memory, kernel included. The node is
 * therefore root-only (0600), and open() also requires CAP_SYS_RAWIO, as
 * /dev/mem does.
 */
#include <linux/capability.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <linux/sizes.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include <uapi/linux/hc16xx-ge.h>

#define GE_CTL		0x00
#define GE_KICK		0x04
#define GE_STATUS	0x08
#define GE_Q_PTR	0x10
#define GE_Q_END	0x14
#define GE_VERSION	0xac
#define GE_INIT		0xf0	/* cleared after every reset, as the vendor driver does */

#define GE_STATUS_BUSY	BIT(31)
#define GE_STATUS_DONE	BIT(0)	/* set at the end of a queue, write 1 to clear */
#define GE_CTL_RUN	BIT(31)	/* both set, in this order, before a kick */
#define GE_CTL_EN	BIT(17)
#define GE_KICK_START	2	/* GE_KICK bits 1:0 */
#define GE_KICK_MASK	0x3

#define GE_TIMEOUT_US	100000
#define GE_POLL_US	50

/* The window a picture queue may start in, around the blank's start. Measured on
 * the E3100 (60.05 Hz, 518 lines, 480 shown): the engine writes the screen about
 * 4 times faster than the scan-out, so a stretch started up to about 3.8 ms
 * before the blank never overtakes the beam on the old picture, and one started
 * up to about 1.2 ms after it stays ahead of the beam on the new one. */
#define PRESENT_EARLY_NS	3500000
#define PRESENT_LATE_NS		1000000
#define PRESENT_RETRY_NS	100000

#if IS_BUILTIN(CONFIG_FB_HC16XX_GMA_FIRMWARE)
int hc16xx_gma_scan(u32 *line, u32 *vtotal, u32 *vend, u32 *line_ns);	/* hc16xx-gma-fb.c */
#else
static inline int hc16xx_gma_scan(u32 *line, u32 *vtotal, u32 *vend, u32 *line_ns)
{
	return -ENODEV;
}
#endif

struct hc16xx_ge {
	struct device *dev;
	void __iomem *regs;
	struct reset_control *rst;
	struct miscdevice misc;

	void *queue;
	dma_addr_t queue_phys;
	u32 version;

	struct page *buf;	/* the picture buffer, or NULL */
	dma_addr_t buf_phys;

	int irq;		/* completion interrupt, or <= 0 to poll */
	bool irq_on;		/* requested, while the device is open */
	bool done;		/* set by the interrupt handler */
	wait_queue_head_t wq;

	struct mutex lock;	/* serialises open, release and the ioctls */
	bool opened;

	/* also used by the present timer and the interrupt: under slock */
	spinlock_t slock;
	bool busy;
	u32 q_end;		/* physical address of the last queued word */
	struct {
		u32 start, end, flags, cookie;
		ktime_t queued;
	} pq[HC16XX_GE_PRESENT_MAX];	/* picture queues waiting for a blank, oldest first */
	unsigned int pqn;
	u32 running;		/* cookie of the picture queue the engine runs, or ~0 */
	bool upend;		/* a player's queue waits for the engine */
	u32 up_start, up_end;
	u32 user_started;	/* players' queues started; finished ones: HC16XX_GE_DONE_OFFSET */
	ktime_t last_ws;	/* the window the last picture started in */
	ktime_t busy_ws;	/* the window last counted in stats.busy */
	struct hc16xx_ge_present_stats stats;
	struct hrtimer present_timer;
};

static inline struct hc16xx_ge *to_hc16xx_ge(struct file *file)
{
	return container_of(file->private_data, struct hc16xx_ge, misc);
}

/* The read pointer has passed the last word and the engine is idle. */
static bool hc16xx_ge_idle(struct hc16xx_ge *ge)
{
	return readl(ge->regs + GE_Q_PTR) == ge->q_end + 4 &&
	       !(readl(ge->regs + GE_STATUS) & GE_STATUS_BUSY);
}

/*
 * No leftovers from an earlier queue or from whatever the boot firmware left
 * in the engine.
 */
static void hc16xx_ge_setup(struct hc16xx_ge *ge)
{
	if (reset_control_reset(ge->rst))
		dev_warn(ge->dev, "reset failed\n");

	writel(0, ge->regs + GE_INIT);
	writel(readl(ge->regs + GE_STATUS), ge->regs + GE_STATUS);	/* write 1 to clear */
	writel(readl(ge->regs + GE_CTL) | GE_CTL_EN, ge->regs + GE_CTL);
	writel(readl(ge->regs + GE_CTL) | GE_CTL_RUN, ge->regs + GE_CTL);
	spin_lock_irq(&ge->slock);
	ge->busy = false;
	ge->q_end = 0;
	ge->running = ~0U;
	ge->upend = false;
	WRITE_ONCE(((u32 *)ge->queue)[HC16XX_GE_DONE_OFFSET / 4], ge->user_started);
	spin_unlock_irq(&ge->slock);
}

/* Start a queue (byte offsets into the mapping). Called with slock held, the engine free. */
static void hc16xx_ge_start(struct hc16xx_ge *ge, u32 start, u32 end, u32 cookie)
{
	ge->running = cookie;
	if (cookie == ~0U)
		ge->user_started++;
	ge->q_end = ge->queue_phys + end;
	ge->busy = true;
	WRITE_ONCE(ge->done, false);
	writel(ge->queue_phys + start, ge->regs + GE_Q_PTR);
	writel(ge->q_end, ge->regs + GE_Q_END);
	writel(readl(ge->regs + GE_CTL) | GE_CTL_RUN, ge->regs + GE_CTL);
	writel(readl(ge->regs + GE_CTL) | GE_CTL_EN, ge->regs + GE_CTL);
	writel((readl(ge->regs + GE_KICK) & ~GE_KICK_MASK) | GE_KICK_START, ge->regs + GE_KICK);
}

/* Called with slock held: the engine has finished the last queue (or never had one). */
static bool hc16xx_ge_free(struct hc16xx_ge *ge)
{
	if (ge->busy && hc16xx_ge_idle(ge)) {
		ge->busy = false;
		if (ge->running == ~0U)	/* a player's queue: tell it */
			WRITE_ONCE(((u32 *)ge->queue)[HC16XX_GE_DONE_OFFSET / 4], ge->user_started);
	}
	return !ge->busy;
}

/* Called with slock held: start the player's waiting queue if the engine is free. */
static void hc16xx_ge_run_pending(struct hc16xx_ge *ge)
{
	if (ge->upend && hc16xx_ge_free(ge)) {
		ge->upend = false;
		hc16xx_ge_start(ge, ge->up_start, ge->up_end, ~0U);
	}
}

static bool hc16xx_ge_settled(struct hc16xx_ge *ge)
{
	unsigned long flags;
	bool free;

	spin_lock_irqsave(&ge->slock, flags);
	hc16xx_ge_run_pending(ge);
	free = hc16xx_ge_free(ge) && !ge->upend;
	spin_unlock_irqrestore(&ge->slock, flags);
	return free;
}

/* ns since the blank last began, and the frame period */
static int hc16xx_ge_phase(u64 *since, u64 *period)
{
	u32 line, vtotal, vend, line_ns;

	if (hc16xx_gma_scan(&line, &vtotal, &vend, &line_ns) || !vtotal)
		return -ENODEV;
	*period = (u64)vtotal * line_ns;
	*since = (u64)((line + vtotal - vend) % vtotal) * line_ns;
	return 0;
}

static void hc16xx_ge_present_arm(struct hc16xx_ge *ge, ktime_t at)
{
	hrtimer_start(&ge->present_timer, at, HRTIMER_MODE_ABS_HARD);
}

/*
 * Start the oldest picture queue if this is its moment, else set the timer for
 * the next one. Called with slock held, from the ioctls, the timer and the
 * completion interrupt.
 */
static void hc16xx_ge_present_try(struct hc16xx_ge *ge)
{
	u64 since, period;
	ktime_t now, ws;
	s64 at_us;

	if (!ge->pqn || hc16xx_ge_phase(&since, &period))
		return;
	now = ktime_get();
	if (since <= PRESENT_LATE_NS) {
		ws = ktime_sub_ns(now, since + PRESENT_EARLY_NS);
		at_us = div_u64(since, 1000);
	} else if (since >= period - PRESENT_EARLY_NS) {
		ws = ktime_sub_ns(now, since - (period - PRESENT_EARLY_NS));
		at_us = -(s64)div_u64(period - since, 1000);
	} else {			/* between windows: wait for the next */
		hc16xx_ge_present_arm(ge, ktime_add_ns(now, period - PRESENT_EARLY_NS - since));
		return;
	}
	/* one picture a window, and a "next" one not in the window open when it came */
	if ((ge->last_ws && ktime_to_ns(ktime_sub(ws, ge->last_ws)) < (s64)(period / 2)) ||
	    ((ge->pq[0].flags & HC16XX_GE_PRESENT_NEXT) && !ktime_after(ws, ge->pq[0].queued))) {
		hc16xx_ge_present_arm(ge, ktime_add_ns(ws, period));
		return;
	}
	if (!hc16xx_ge_free(ge)) {	/* the interrupt or the retry starts it */
		if (ge->busy_ws != ws) {
			ge->busy_ws = ws;
			ge->stats.busy++;
		}
		hc16xx_ge_present_arm(ge, ktime_add_ns(now, PRESENT_RETRY_NS));
		return;
	}
	hc16xx_ge_start(ge, ge->pq[0].start, ge->pq[0].end, ge->pq[0].cookie);
	ge->last_ws = ws;
	ge->stats.shown++;
	if (at_us < ge->stats.min_us)
		ge->stats.min_us = at_us;
	if (at_us > ge->stats.max_us)
		ge->stats.max_us = at_us;
	ge->pqn--;
	memmove(&ge->pq[0], &ge->pq[1], ge->pqn * sizeof(ge->pq[0]));
	if (ge->pqn)
		hc16xx_ge_present_arm(ge, ktime_add_ns(ws, period));
}

static enum hrtimer_restart hc16xx_ge_present_timer(struct hrtimer *timer)
{
	struct hc16xx_ge *ge = container_of(timer, struct hc16xx_ge, present_timer);
	unsigned long flags;

	spin_lock_irqsave(&ge->slock, flags);
	hc16xx_ge_present_try(ge);
	hc16xx_ge_run_pending(ge);
	spin_unlock_irqrestore(&ge->slock, flags);
	return HRTIMER_NORESTART;
}

/* forget the waiting pictures (release, reset, timeout); not with slock held */
static void hc16xx_ge_present_clear(struct hc16xx_ge *ge)
{
	hrtimer_cancel(&ge->present_timer);
	spin_lock_irq(&ge->slock);
	ge->pqn = 0;
	spin_unlock_irq(&ge->slock);
	hrtimer_cancel(&ge->present_timer);	/* (the interrupt may have set it again) */
}

static irqreturn_t hc16xx_ge_irq(int irq, void *data)
{
	struct hc16xx_ge *ge = data;
	u32 status = readl(ge->regs + GE_STATUS);

	if (!(status & GE_STATUS_DONE))
		return IRQ_NONE;
	writel(status, ge->regs + GE_STATUS);
	WRITE_ONCE(ge->done, true);
	wake_up(&ge->wq);
	spin_lock(&ge->slock);
	if (ge->busy) {		/* the interrupt may come just before the engine is idle */
		u32 st;

		readl_poll_timeout_atomic(ge->regs + GE_STATUS, st, hc16xx_ge_idle(ge), 1, 100);
	}
	hc16xx_ge_free(ge);
	if (ge->pqn)			/* a picture waiting for the engine (first: it has a window) */
		hc16xx_ge_present_try(ge);
	hc16xx_ge_run_pending(ge);	/* a player's queue */
	spin_unlock(&ge->slock);

	return IRQ_HANDLED;
}

/*
 * Wait until the engine is free: the last queue, a player's or a picture
 * started by the timer, has finished. Sleeps until the interrupt and confirms
 * with the registers; without the interrupt it polls them. Called with the
 * mutex held.
 */
static int hc16xx_ge_wait(struct hc16xx_ge *ge)
{
	ktime_t deadline = ktime_add_us(ktime_get(), GE_TIMEOUT_US);

	while (!hc16xx_ge_settled(ge)) {
		if (ktime_after(ktime_get(), deadline)) {
			dev_err(ge->dev, "queue did not finish, resetting\n");
			hc16xx_ge_present_clear(ge);
			hc16xx_ge_setup(ge);
			return -ETIMEDOUT;
		}
		if (ge->irq_on && !READ_ONCE(ge->done))
			wait_event_timeout(ge->wq, READ_ONCE(ge->done), usecs_to_jiffies(10000));
		else
			usleep_range(GE_POLL_US, GE_POLL_US + 20);
	}

	return 0;
}

/* Called with the lock held. */
static int hc16xx_ge_buffer_get(struct hc16xx_ge *ge)
{
	if (ge->buf)
		return 0;

	ge->buf = dma_alloc_pages(ge->dev, HC16XX_GE_BUF_SIZE, &ge->buf_phys, DMA_TO_DEVICE,
				  GFP_KERNEL | __GFP_NOWARN);
	if (!ge->buf)
		return -ENOMEM;
	if (!IS_ALIGNED(ge->buf_phys, SZ_64K)) {	/* see the page colours above */
		dev_err(ge->dev, "picture buffer at %pad is not 64 KiB aligned\n", &ge->buf_phys);
		dma_free_pages(ge->dev, HC16XX_GE_BUF_SIZE, ge->buf, ge->buf_phys, DMA_TO_DEVICE);
		ge->buf = NULL;
		return -ENOMEM;
	}

	return 0;
}

static void hc16xx_ge_buffer_put(struct hc16xx_ge *ge)
{
	if (!ge->buf)
		return;
	dma_free_pages(ge->dev, HC16XX_GE_BUF_SIZE, ge->buf, ge->buf_phys, DMA_TO_DEVICE);
	ge->buf = NULL;
}

static int hc16xx_ge_open(struct inode *inode, struct file *file)
{
	struct hc16xx_ge *ge = to_hc16xx_ge(file);
	int ret = 0;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;

	mutex_lock(&ge->lock);
	if (ge->opened) {
		ret = -EBUSY;
	} else {
		hc16xx_ge_setup(ge);
		spin_lock_irq(&ge->slock);
		memset(&ge->stats, 0, sizeof(ge->stats));
		ge->stats.min_us = S32_MAX;
		ge->stats.max_us = S32_MIN;
		ge->last_ws = 0;
		ge->busy_ws = 0;
		spin_unlock_irq(&ge->slock);
		ge->opened = true;
		/*
		 * Only while open: the players may still drive the engine
		 * through /dev/mem, and the intc flow handler cannot mask a line.
		 */
		if (ge->irq > 0 && !request_irq(ge->irq, hc16xx_ge_irq, 0, "hc16xx-ge", ge))
			ge->irq_on = true;
	}
	mutex_unlock(&ge->lock);

	return ret;
}

static int hc16xx_ge_release(struct inode *inode, struct file *file)
{
	struct hc16xx_ge *ge = to_hc16xx_ge(file);

	mutex_lock(&ge->lock);
	hc16xx_ge_present_clear(ge);
	hc16xx_ge_wait(ge);
	hc16xx_ge_setup(ge);
	if (ge->irq_on)
		free_irq(ge->irq, ge);
	ge->irq_on = false;
	hc16xx_ge_buffer_put(ge);	/* no mapping is left: each one holds the file */
	ge->opened = false;
	mutex_unlock(&ge->lock);

	return 0;
}

static int hc16xx_ge_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct hc16xx_ge *ge = to_hc16xx_ge(file);
	size_t size = vma->vm_end - vma->vm_start;
	int ret = -EINVAL;

	if (!vma->vm_pgoff) {
		if (size > HC16XX_GE_QUEUE_SIZE)
			return -EINVAL;
		return dma_mmap_coherent(ge->dev, vma, ge->queue, ge->queue_phys, size);
	}

	/* the picture buffer, cached: see the page colours above */
	if (vma->vm_pgoff != HC16XX_GE_BUF_OFFSET >> PAGE_SHIFT || size > HC16XX_GE_BUF_SIZE)
		return -EINVAL;
	mutex_lock(&ge->lock);
	if (ge->buf)
		ret = remap_pfn_range(vma, vma->vm_start, page_to_pfn(ge->buf), size,
				      vma->vm_page_prot);
	mutex_unlock(&ge->lock);

	return ret;
}

static long hc16xx_ge_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct hc16xx_ge *ge = to_hc16xx_ge(file);
	struct hc16xx_ge_info info;
	struct hc16xx_ge_kick kick;
	struct hc16xx_ge_buffer buf;
	struct hc16xx_ge_sync sync;
	struct hc16xx_ge_present pr;
	struct hc16xx_ge_present_stats st;
	unsigned long flags;
	unsigned int i;
	u64 since, period;
	u32 cookie;
	long ret = 0;

	switch (cmd) {
	case HC16XX_GE_GET_INFO:
		info.version = ge->version;
		info.queue_phys = (u32)ge->queue_phys;
		info.queue_size = HC16XX_GE_QUEUE_SIZE;
		if (copy_to_user((void __user *)arg, &info, sizeof(info)))
			return -EFAULT;
		return 0;

	case HC16XX_GE_KICK:
		if (copy_from_user(&kick, (void __user *)arg, sizeof(kick)))
			return -EFAULT;
		if ((kick.start | kick.end) & 3 || kick.start > kick.end ||
		    kick.end >= HC16XX_GE_DONE_OFFSET)
			return -EINVAL;

		mutex_lock(&ge->lock);
		for (;;) {		/* the engine may run a picture started by the timer */
			spin_lock_irqsave(&ge->slock, flags);
			if (!ge->upend && hc16xx_ge_free(ge)) {
				hc16xx_ge_start(ge, kick.start, kick.end, ~0U);
				spin_unlock_irqrestore(&ge->slock, flags);
				break;
			}
			if (!ge->upend) {	/* started when it is free */
				ge->upend = true;
				ge->up_start = kick.start;
				ge->up_end = kick.end;
				spin_unlock_irqrestore(&ge->slock, flags);
				break;
			}
			spin_unlock_irqrestore(&ge->slock, flags);
			ret = hc16xx_ge_wait(ge);
			if (ret)
				break;
		}
		mutex_unlock(&ge->lock);
		return ret;

	case HC16XX_GE_WAIT:
		mutex_lock(&ge->lock);
		ret = hc16xx_ge_wait(ge);
		mutex_unlock(&ge->lock);
		return ret;

	case HC16XX_GE_RESET:
		mutex_lock(&ge->lock);
		hc16xx_ge_present_clear(ge);
		hc16xx_ge_setup(ge);
		mutex_unlock(&ge->lock);
		return 0;

	case HC16XX_GE_BUFFER:
		mutex_lock(&ge->lock);
		ret = hc16xx_ge_buffer_get(ge);
		buf.phys = (u32)ge->buf_phys;
		mutex_unlock(&ge->lock);
		if (ret)
			return ret;
		buf.size = HC16XX_GE_BUF_SIZE;
		if (copy_to_user((void __user *)arg, &buf, sizeof(buf)))
			return -EFAULT;
		return 0;

	case HC16XX_GE_SYNC:
		if (copy_from_user(&sync, (void __user *)arg, sizeof(sync)))
			return -EFAULT;
		if (sync.offset > HC16XX_GE_BUF_SIZE ||
		    sync.size > HC16XX_GE_BUF_SIZE - sync.offset)
			return -EINVAL;
		mutex_lock(&ge->lock);
		if (!ge->buf)
			ret = -EINVAL;
		else if (sync.size)
			dma_sync_single_for_device(ge->dev, ge->buf_phys + sync.offset, sync.size,
						   DMA_TO_DEVICE);
		mutex_unlock(&ge->lock);
		return ret;

	case HC16XX_GE_PRESENT:
		if (copy_from_user(&pr, (void __user *)arg, sizeof(pr)))
			return -EFAULT;
		if ((pr.start | pr.end) & 3 || pr.start > pr.end ||
		    pr.end >= HC16XX_GE_DONE_OFFSET || pr.flags & ~HC16XX_GE_PRESENT_NEXT)
			return -EINVAL;
		if (hc16xx_ge_phase(&since, &period))
			return -ENODEV;
		spin_lock_irqsave(&ge->slock, flags);
		if (ge->pqn == HC16XX_GE_PRESENT_MAX) {	/* the oldest is not shown */
			ge->pqn--;
			memmove(&ge->pq[0], &ge->pq[1], ge->pqn * sizeof(ge->pq[0]));
			ge->stats.dropped++;
		}
		i = ge->pqn++;
		ge->pq[i].start = pr.start;
		ge->pq[i].end = pr.end;
		ge->pq[i].flags = pr.flags;
		ge->pq[i].cookie = pr.cookie;
		ge->pq[i].queued = ktime_get();
		if (i == 0)
			hc16xx_ge_present_try(ge);
		spin_unlock_irqrestore(&ge->slock, flags);
		return 0;

	case HC16XX_GE_PRESENT_CANCEL:
		if (get_user(cookie, (u32 __user *)arg))
			return -EFAULT;
		ret = -ENOENT;
		spin_lock_irqsave(&ge->slock, flags);
		for (i = 0; i < ge->pqn; i++) {
			if (ge->pq[i].cookie != cookie)
				continue;
			ge->pqn--;
			memmove(&ge->pq[i], &ge->pq[i + 1], (ge->pqn - i) * sizeof(ge->pq[0]));
			ge->stats.cancelled++;
			ret = 0;
			break;
		}
		if (ret && !hc16xx_ge_free(ge) && ge->running == cookie)
			ret = -EBUSY;	/* running now: its words are still read */
		spin_unlock_irqrestore(&ge->slock, flags);
		return ret;

	case HC16XX_GE_PRESENT_STATS:
		spin_lock_irqsave(&ge->slock, flags);
		st = ge->stats;
		st.pending = ge->pqn;
		spin_unlock_irqrestore(&ge->slock, flags);
		if (copy_to_user((void __user *)arg, &st, sizeof(st)))
			return -EFAULT;
		return 0;

	default:
		return -ENOTTY;
	}
}

static const struct file_operations hc16xx_ge_fops = {
	.owner		= THIS_MODULE,
	.open		= hc16xx_ge_open,
	.release	= hc16xx_ge_release,
	.mmap		= hc16xx_ge_mmap,
	.unlocked_ioctl	= hc16xx_ge_ioctl,
	.llseek		= noop_llseek,
};

static int hc16xx_ge_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct hc16xx_ge *ge;
	int ret;

	ge = devm_kzalloc(dev, sizeof(*ge), GFP_KERNEL);
	if (!ge)
		return -ENOMEM;
	ge->dev = dev;
	mutex_init(&ge->lock);
	spin_lock_init(&ge->slock);
	init_waitqueue_head(&ge->wq);
	hrtimer_setup(&ge->present_timer, hc16xx_ge_present_timer, CLOCK_MONOTONIC,
		      HRTIMER_MODE_ABS_HARD);

	ge->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(ge->regs))
		return PTR_ERR(ge->regs);

	/* devm_clk_get_enabled() keeps the gate open for the driver's lifetime. */
	ret = PTR_ERR_OR_ZERO(devm_clk_get_enabled(dev, "ge"));
	if (ret)
		return dev_err_probe(dev, ret, "no clock\n");

	ge->irq = platform_get_irq_optional(pdev, 0);
	if (ge->irq < 0 && ge->irq != -ENXIO)
		return dev_err_probe(dev, ge->irq, "bad interrupt\n");

	ge->rst = devm_reset_control_get_exclusive(dev, NULL);
	if (IS_ERR(ge->rst))
		return dev_err_probe(dev, PTR_ERR(ge->rst), "no reset\n");

	ge->queue = dma_alloc_coherent(dev, HC16XX_GE_QUEUE_SIZE, &ge->queue_phys,
				       GFP_KERNEL);
	if (!ge->queue)
		return -ENOMEM;

	hc16xx_ge_setup(ge);
	ge->version = readl(ge->regs + GE_VERSION);

	ge->misc.minor = MISC_DYNAMIC_MINOR;
	ge->misc.name = "hc16xx-ge";
	ge->misc.fops = &hc16xx_ge_fops;
	ge->misc.mode = 0600;
	ge->misc.parent = dev;
	ret = misc_register(&ge->misc);
	if (ret) {
		dma_free_coherent(dev, HC16XX_GE_QUEUE_SIZE, ge->queue, ge->queue_phys);
		return ret;
	}

	platform_set_drvdata(pdev, ge);
	dev_info(dev, "version %08x, queue at %pad, irq %d\n", ge->version, &ge->queue_phys,
		 ge->irq);

	return 0;
}

static void hc16xx_ge_remove(struct platform_device *pdev)
{
	struct hc16xx_ge *ge = platform_get_drvdata(pdev);

	misc_deregister(&ge->misc);
	mutex_lock(&ge->lock);
	hc16xx_ge_present_clear(ge);
	hc16xx_ge_wait(ge);
	hc16xx_ge_setup(ge);
	hc16xx_ge_buffer_put(ge);
	mutex_unlock(&ge->lock);
	dma_free_coherent(ge->dev, HC16XX_GE_QUEUE_SIZE, ge->queue, ge->queue_phys);
}

static const struct of_device_id hc16xx_ge_of_match[] = {
	{ .compatible = "hichip,hc16xx-ge" },
	{ }
};
MODULE_DEVICE_TABLE(of, hc16xx_ge_of_match);

static struct platform_driver hc16xx_ge_driver = {
	.probe	= hc16xx_ge_probe,
	.remove	= hc16xx_ge_remove,
	.driver	= {
		.name		= "hc16xx-ge",
		.of_match_table	= hc16xx_ge_of_match,
	},
};
builtin_platform_driver(hc16xx_ge_driver);

MODULE_DESCRIPTION("HiChip HC16xx 2D graphics engine");
MODULE_LICENSE("GPL");
