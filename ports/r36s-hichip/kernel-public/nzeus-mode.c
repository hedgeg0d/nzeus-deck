// SPDX-License-Identifier: GPL-2.0
/*
 * NZEUS boot mode: Normal or Turbo, chosen at power-on by what the previous run left in RAM.
 *
 *   Normal  900 MHz, hardware FPU            (the default)
 *   Turbo   1188 MHz (the loader's own clock), "nofpu"
 *
 * The factory loader starts the kernel with nothing from the SD card, and the clock and the FPU
 * are set before any storage works. But the loader does not clear RAM, and a normal restart
 * (the watchdog) keeps it, so the previous system can leave a note. This file is the reader and
 * the writer of that note:
 *
 *  - Two pages of RAM (MAILBOX below) are reserved, so Linux never uses them. Each holds one
 *    16-byte record: a magic, the wanted mode, and a check word.
 *  - Very early (plat_mem_setup) the record is read and erased, so it is good for ONE start.
 *    A valid record sets the mode, no record means Normal.
 *  - The mode becomes command-line words, "nofpu nzmode=turbo" or "nzclk=900 nzmode=normal",
 *    appended to what the loader gave us (arcs_cmdline), where "nofpu" (MIPS) and "nzclk="
 *    (nzeus-fpudiag.c, applied before the timer rate is read) pick them up. They also show in
 *    /proc/cmdline. The DTB must not carry nzclk=, nofpu or nzmode= itself.
 *  - /sys/kernel/nzeus_mode/ctl: "set turbo", "set normal" leave a note for the next start,
 *    "clear" erases it. /sys/kernel/nzeus_mode/mode says what this start runs and why.
 *
 * Measured on the console (2026-12-05): a record written before "reboot" is still there at the
 * next start in 0x02800000 and 0x02f00000; 0x02000000 is rewritten by the loader (not usable).
 * Stores go through KSEG1 (uncached), so nothing waits in a cache over the reset.
 */
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/memblock.h>
#include <linux/printk.h>
#include <linux/string.h>
#include <linux/sysfs.h>

#include <asm/addrspace.h>
#include <asm/bootinfo.h>

#define NZM_MAGIC	0x4e5a4d42u		/* 'NZMB' */
#define NZM_NORMAL	1
#define NZM_TURBO	2

struct nzm_rec {
	u32 magic, mode, zero, check;
};

static const phys_addr_t mailbox[] = { 0x02800000, 0x02f00000 };
#define NSLOT	ARRAY_SIZE(mailbox)

static u32 running_mode = NZM_NORMAL;
static const char *running_why = "default";

static volatile struct nzm_rec *slot(int i)
{
	return (volatile struct nzm_rec *)CKSEG1ADDR(mailbox[i]);
}

static u32 check_of(u32 mode)
{
	return NZM_MAGIC ^ mode ^ 0xa5a5a5a5u;
}

static void put_record(u32 mode)	/* mode 0 = erase */
{
	int i;

	for (i = 0; i < NSLOT; i++) {
		volatile struct nzm_rec *r = slot(i);

		r->magic = 0;			/* first: a half record is no record */
		wmb();
		r->mode = mode;
		r->zero = 0;
		r->check = mode ? check_of(mode) : 0;
		wmb();
		if (mode)
			r->magic = NZM_MAGIC;
		wmb();
	}
}

void __init nzeus_mode_early(void)
{
	int i;

	for (i = 0; i < NSLOT; i++) {
		volatile struct nzm_rec *r = slot(i);
		u32 mode = r->mode;

		memblock_reserve(mailbox[i], PAGE_SIZE);
		if (r->magic == NZM_MAGIC && r->check == check_of(mode) &&
		    (mode == NZM_NORMAL || mode == NZM_TURBO)) {
			running_mode = mode;
			running_why = "mailbox";
		}
	}
	put_record(0);				/* good for one start only */

	if (running_mode == NZM_TURBO)
		strlcat(arcs_cmdline, " nofpu nzmode=turbo", sizeof(arcs_cmdline));
	else
		strlcat(arcs_cmdline, " nzclk=900 nzmode=normal", sizeof(arcs_cmdline));
	pr_info("NZEUS_MODE %s (%s)\n", running_mode == NZM_TURBO ? "turbo" : "normal", running_why);
}

static ssize_t mode_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
	return sysfs_emit(buf, "%s\nsource %s\n", running_mode == NZM_TURBO ? "turbo" : "normal",
			  running_why);
}

static ssize_t ctl_store(struct kobject *k, struct kobj_attribute *a, const char *buf, size_t count)
{
	if (sysfs_streq(buf, "set turbo"))
		put_record(NZM_TURBO);
	else if (sysfs_streq(buf, "set normal"))
		put_record(NZM_NORMAL);
	else if (sysfs_streq(buf, "clear"))
		put_record(0);
	else
		return -EINVAL;
	return count;
}

static struct kobj_attribute mode_attr = __ATTR_RO(mode);
static struct kobj_attribute ctl_attr = __ATTR_WO(ctl);

static int __init nzeus_mode_sysfs(void)
{
	struct kobject *kobj = kobject_create_and_add("nzeus_mode", kernel_kobj);

	if (!kobj)
		return -ENOMEM;
	if (sysfs_create_file(kobj, &mode_attr.attr) || sysfs_create_file(kobj, &ctl_attr.attr))
		pr_warn("NZEUS_MODE: sysfs files failed\n");
	return 0;
}
late_initcall(nzeus_mode_sysfs);
