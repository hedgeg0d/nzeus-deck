"""Run the driver's actual IRQ and poll functions with fake GPIO/workqueues.

No kernel headers or console needed. scripts/build_nzeus_gui.sh runs this alongside
the menu tests, so the kernel and Deck sides of a double press are covered.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

source = Path(__file__).with_name("nzeus-r36s-power.c").read_text()
start = source.index("static irqreturn_t r36s_power_irq(")
end = source.index("static int r36s_power_off(", start)
functions = source[start:end]
timing_defines = "\n".join(
    re.search(rf"^#define\s+{name}\s+\d+", source, re.MULTILINE).group(0)
    for name in ("BUTTON_POLL_MS", "DOUBLE_PRESS_MS", "HOLD_TO_OFF_MS")
)

stubs = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#define PM_SUSPEND_TO_IDLE 1
#define KEY_POWER 116
#define KEY_VOLUMEDOWN 114
#define IRQ_HANDLED 1
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define dev_warn(...) ((void)0)
#define dev_emerg(...) ((void)0)
typedef int irqreturn_t;
struct work_struct { int unused; };
struct delayed_work { struct work_struct work; bool pending; };
struct input_dev { struct { void *parent; } dev; };
struct r36s_power {
    struct input_dev *button;
    int *power, *voldown, power_irq, held_ms, voldown_lock;
    int sleep_in_progress;
    bool wake_press, suppress_short, off_requested;
    struct delayed_work poll, sleep;
    void *sleep_queue;
};
static int pm_suspend_target_state, reported_power, wakes, poweroffs, suspends;
static bool sleep_on_short_press;
static int atomic_read(int *v) { return *v; }
static void atomic_set(int *v, int n) { *v = n; }
static struct delayed_work *to_delayed_work(struct work_struct *w)
{ return container_of(w, struct delayed_work, work); }
static int gpiod_get_value(int *v) { return *v; }
static void mutex_lock(int *m) { (void)m; }
static void mutex_unlock(int *m) { (void)m; }
static int msecs_to_jiffies(int ms) { return ms; }
static void schedule_delayed_work(struct delayed_work *w, int delay)
{ (void)w; assert(delay == BUTTON_POLL_MS); }
static void queue_delayed_work(void *q, struct delayed_work *w, int delay)
{ (void)q; assert(delay == 350); w->pending = true; }
static int cancel_delayed_work(struct delayed_work *w)
{ bool was = w->pending; w->pending = false; return was; }
static void input_report_key(struct input_dev *i, int key, int down)
{ (void)i; if (key == KEY_POWER) reported_power = down; }
static void input_sync(struct input_dev *i) { (void)i; }
static void pm_system_wakeup(void) { wakes++; }
static int pm_suspend(int state)
{ assert(state == PM_SUSPEND_TO_IDLE); suspends++; return 0; }
static void orderly_poweroff(bool force) { assert(force); poweroffs++; }
'''

tests = r'''
int main(void)
{
    struct input_dev input = {0};
    int gpio = 0;
    struct r36s_power p = {.button = &input, .power = &gpio, .power_irq = 1};
    sleep_on_short_press = true;
    gpio = 1; r36s_button_poll(&p.poll.work); assert(reported_power == 1);
    gpio = 0; r36s_button_poll(&p.poll.work); assert(p.sleep.pending);
    gpio = 1; r36s_button_poll(&p.poll.work);
    assert(!p.sleep.pending && p.suppress_short && reported_power == 1);
    gpio = 0; r36s_button_poll(&p.poll.work);
    assert(!p.sleep.pending && !p.suppress_short);
    puts("PASS  Power driver: a double press reports both presses and cancels sleep");

    pm_suspend_target_state = PM_SUSPEND_TO_IDLE;
    gpio = 1; r36s_power_irq(0, &p);
    pm_suspend_target_state = 0;
    r36s_button_poll(&p.poll.work);
    assert(p.wake_press && !reported_power && wakes == 1);
    gpio = 0; r36s_button_poll(&p.poll.work);
    assert(!p.wake_press && !p.sleep.pending && !reported_power);
    gpio = 1; r36s_button_poll(&p.poll.work); assert(reported_power == 1);
    gpio = 0; r36s_button_poll(&p.poll.work); assert(p.sleep.pending);
    gpio = 1; r36s_button_poll(&p.poll.work); assert(!p.sleep.pending);
    gpio = 0; r36s_button_poll(&p.poll.work); assert(!p.sleep.pending);
    puts("PASS  Power driver: wake is consumed; two fresh presses cancel sleep");

    /* A very short wake tap may be released before polling resumes. */
    pm_suspend_target_state = PM_SUSPEND_TO_IDLE;
    r36s_power_irq(0, &p);
    pm_suspend_target_state = 0;
    r36s_button_poll(&p.poll.work);
    assert(!reported_power && !p.sleep.pending && !p.wake_press);
    puts("PASS  Power driver: a wake tap released before polling cannot schedule sleep");

    /* The sleep worker may still be returning when the poll runs. */
    atomic_set(&p.sleep_in_progress, 1);
    gpio = 1; r36s_button_poll(&p.poll.work); assert(!reported_power);
    atomic_set(&p.sleep_in_progress, 0);
    gpio = 0; r36s_button_poll(&p.poll.work); assert(!p.sleep.pending);
    puts("PASS  Power driver: polling during resume also consumes the wake press");

    p.wake_press = true; gpio = 1;
    for (int i = 0; i < HOLD_TO_OFF_MS / BUTTON_POLL_MS; i++)
        r36s_button_poll(&p.poll.work);
    assert(poweroffs == 1 && !reported_power);
    gpio = 0; r36s_button_poll(&p.poll.work);
    assert(!p.sleep.pending);
    puts("PASS  Power driver: holding the wake press still powers off after 3 s");

    p.off_requested = false; sleep_on_short_press = false;
    gpio = 1; r36s_button_poll(&p.poll.work);
    gpio = 0; r36s_button_poll(&p.poll.work); assert(!p.sleep.pending);
    r36s_sleep(&p.sleep.work);
    assert(suspends == 1 && !p.sleep_in_progress);
    gpio = 1; r36s_sleep(&p.sleep.work); assert(suspends == 1);
    puts("PASS  Power driver: short-press sleep is opt-in; the worker refuses a held button");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="nzeus-power-test-") as tmp:
    path = Path(tmp)
    (path / "test.c").write_text(timing_defines + "\n" + stubs + functions + tests)
    subprocess.run([os.environ.get("HOSTCC", "cc"), "-std=gnu11", "-Wall", "-Wextra",
                    "-Werror", "-Wno-unused-parameter", str(path / "test.c"),
                    "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
