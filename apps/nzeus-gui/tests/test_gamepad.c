/* test_gamepad.c - gamepad.c against fake /dev/input devices (PC test).
 *
 * gamepad.c is compiled with open/read/close/ioctl/poll/clock_gettime renamed
 * to the t_ versions below (see scripts/build_nzeus_gui.sh), so it talks to up to 12
 * pretend eventN devices and a fake clock instead of real hardware: a
 * keyboard, a mouse, a touch screen, the console's own buttons, and game
 * controllers that can be plugged in, pressed, overflow (SYN_DROPPED) and be
 * unplugged. What gamepad.c reports (its out() calls) is checked. */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>

#include "../gamepad.h"
#include "../settings.h"
#include "../console_conf.h"

/* ---------------------------------------------------------------- the fake devices */
#define DEVICES 12
#define FAKE_DIR "/fake/input"
typedef struct {
    int present, has_abs;
    char name[64];
    unsigned char keys[KEY_MAX / 8 + 1];     /* the buttons it has (EVIOCGBIT EV_KEY) */
    unsigned char down[KEY_MAX / 8 + 1];     /* the ones held now (EVIOCGKEY) */
    struct input_absinfo abs[ABS_CNT];       /* its axes (EVIOCGABS) */
    struct input_event q[64];                /* what it will report */
    int head, tail;
    int open_now;                            /* times opened minus times closed */
} Dev;
static Dev dev[DEVICES];
static long long fake_ms = 100000;

static void set_bit(unsigned char *b, int n) { b[n / 8] |= (unsigned char)(1 << (n % 8)); }
static void clear_bit(unsigned char *b, int n) { b[n / 8] &= (unsigned char)~(1 << (n % 8)); }

int t_clock_gettime(clockid_t c, struct timespec *t)
{
    (void)c;
    t->tv_sec = fake_ms / 1000;
    t->tv_nsec = (fake_ms % 1000) * 1000000;
    return 0;
}

int t_open(const char *path, int flags, ...)
{
    int n;
    (void)flags;
    if (sscanf(path, FAKE_DIR "/event%d", &n) != 1 || n < 0 || n >= DEVICES || !dev[n].present) { errno = ENOENT; return -1; }
    dev[n].open_now++;
    return 100 + n;
}

int t_close(int fd)
{
    if (fd >= 100 && fd < 100 + DEVICES) dev[fd - 100].open_now--;
    return 0;
}

ssize_t t_read(int fd, void *buf, size_t size)
{
    Dev *d = &dev[fd - 100];
    if (!d->present) { errno = ENODEV; return -1; }          /* unplugged */
    if (d->head == d->tail) { errno = EAGAIN; return -1; }   /* nothing yet */
    if (size < sizeof(struct input_event)) { errno = EINVAL; return -1; }
    memcpy(buf, &d->q[d->head++ % 64], sizeof(struct input_event));
    return sizeof(struct input_event);
}

/* the fake clock moves on by the time gamepad.c would have waited */
int t_poll(struct pollfd *fds, nfds_t n, int timeout)
{
    (void)fds; (void)n;
    if (timeout > 0) fake_ms += timeout;
    return 0;
}

int t_ioctl(int fd, unsigned long req, ...)
{
    va_list ap;
    va_start(ap, req);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    Dev *d = &dev[fd - 100];
    unsigned nr = _IOC_NR(req), size = _IOC_SIZE(req);
    if (!d->present) { errno = ENODEV; return -1; }
    if (_IOC_TYPE(req) != 'E') { errno = EINVAL; return -1; }
    if (nr == 0x06) {                                         /* EVIOCGNAME */
        snprintf(arg, size, "%s", d->name);
        return (int)strlen(arg);
    }
    if (nr == 0x18) {                                         /* EVIOCGKEY */
        memcpy(arg, d->down, size < sizeof d->down ? size : sizeof d->down);
        return (int)size;
    }
    if (nr == 0x20 + EV_KEY) {                                /* EVIOCGBIT(EV_KEY) */
        memset(arg, 0, size);
        memcpy(arg, d->keys, size < sizeof d->keys ? size : sizeof d->keys);
        return (int)size;
    }
    if (nr >= 0x40 && nr < 0x40 + ABS_CNT) {                  /* EVIOCGABS(axis) */
        if (!d->has_abs) { errno = EINVAL; return -1; }
        memcpy(arg, &d->abs[nr - 0x40], sizeof(struct input_absinfo));
        return 0;
    }
    errno = EINVAL;
    return -1;
}

/* a device that reports this event next */
static void queue(int n, int type, int code, int value)
{
    struct input_event *e = &dev[n].q[dev[n].tail++ % 64];
    memset(e, 0, sizeof *e);
    e->type = (unsigned short)type;
    e->code = (unsigned short)code;
    e->value = value;
}
static void press(int n, int code, int value)
{
    queue(n, EV_KEY, code, value);
    queue(n, EV_SYN, SYN_REPORT, 0);
    if (value) set_bit(dev[n].down, code); else clear_bit(dev[n].down, code);
}

static void plug(int n, const char *name)
{
    memset(&dev[n], 0, sizeof dev[n]);
    dev[n].present = 1;
    snprintf(dev[n].name, sizeof dev[n].name, "%s", name);
}
/* a gamepad (Linux's standard buttons) with a hat and a -32768..32767 stick */
static void plug_gamepad(int n, const char *name)
{
    static const int b[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2,
                             BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
    plug(n, name);
    for (size_t i = 0; i < sizeof b / sizeof b[0]; i++) set_bit(dev[n].keys, b[i]);
    dev[n].has_abs = 1;
    dev[n].abs[ABS_X].minimum = dev[n].abs[ABS_Y].minimum = -32768;
    dev[n].abs[ABS_X].maximum = dev[n].abs[ABS_Y].maximum = 32767;
    dev[n].abs[ABS_HAT0X].minimum = dev[n].abs[ABS_HAT0Y].minimum = -1;
    dev[n].abs[ABS_HAT0X].maximum = dev[n].abs[ABS_HAT0Y].maximum = 1;
}
/* a plain "USB Gamepad": joystick buttons 1-10, its D-pad = a 0..255 stick resting at 128 */
static void plug_usb_pad(int n)
{
    plug(n, "USB Gamepad");
    for (int c = BTN_TRIGGER; c <= BTN_BASE4; c++) set_bit(dev[n].keys, c);
    dev[n].has_abs = 1;
    dev[n].abs[ABS_X].maximum = dev[n].abs[ABS_Y].maximum = 255;
    dev[n].abs[ABS_X].value = dev[n].abs[ABS_Y].value = 128;
}

/* ---------------------------------------------------------------- what gamepad.c reports */
static uint32_t down_now;                     /* one bit per console key below */
static int syncs, bad_codes;
static const int keys_watched[] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_LEFTCTRL, KEY_LEFTALT, KEY_SPACE,
                                    KEY_LEFTSHIFT, KEY_TAB, KEY_BACKSPACE, KEY_PAGEUP, KEY_PAGEDOWN, KEY_ESC, KEY_ENTER };
enum { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_A, K_B, K_X, K_Y, K_L1, K_R1, K_L2, K_R2, K_SELECT, K_START };
#define K(x) (1u << (x))

static void out(int code, int value)
{
    if (code < 0) { syncs++; return; }
    for (int i = 0; i < 14; i++) {
        if (keys_watched[i] != code) continue;
        if (value) down_now |= 1u << i; else down_now &= ~(1u << i);
        return;
    }
    bad_codes++;                                  /* a key the console doesn't have */
}

static int failures, checks;
static void check(int ok, const char *what)
{
    checks++;
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

#define STATUS "/tmp/nzeus-gamepad-test/gamepads.txt"
static int status_is(const char *text)
{
    char buf[400];
    FILE *f = fopen(STATUS, "r");
    if (!f) return text == NULL;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    return text && !strcmp(buf, text);
}

/* poll until the 1.5 s look-again has passed (the fake clock moves with poll) */
static void wait_for_look(void) { for (int i = 0; i < 4; i++) gamepad_poll(500); }

int main(void)
{
    unsigned char bits[KEY_MAX / 8 + 1];
    char names[200];
    if (system("rm -rf /tmp/nzeus-gamepad-test && mkdir -p /tmp/nzeus-gamepad-test/nzeus") != 0) return 1;
    gamepad_input_dir = FAKE_DIR;
    gamepad_status_file = STATUS;

    /* 1) which devices are game controllers */
    memset(bits, 0, sizeof bits); set_bit(bits, BTN_SOUTH);
    int pad = gamepad_is_controller("Xbox Wireless Controller", bits, sizeof bits);
    int ours = gamepad_is_controller("r36s-keys", bits, sizeof bits) || gamepad_is_controller("nzeus-browser-keys", bits, sizeof bits) ||
               gamepad_is_controller("gpio-keys", bits, sizeof bits);
    memset(bits, 0, sizeof bits); set_bit(bits, BTN_TRIGGER);
    int joy = gamepad_is_controller("USB Gamepad", bits, sizeof bits);
    memset(bits, 0, sizeof bits); set_bit(bits, KEY_Q); set_bit(bits, KEY_SPACE); set_bit(bits, KEY_ENTER);
    int kbd = gamepad_is_controller("USB Keyboard", bits, sizeof bits);
    memset(bits, 0, sizeof bits); set_bit(bits, BTN_LEFT); set_bit(bits, BTN_RIGHT);
    int mouse = gamepad_is_controller("USB Mouse", bits, sizeof bits);
    memset(bits, 0, sizeof bits); set_bit(bits, BTN_TOUCH); set_bit(bits, BTN_TOOL_FINGER);
    int touch = gamepad_is_controller("Touch screen", bits, sizeof bits);
    memset(bits, 0, sizeof bits); set_bit(bits, BTN_SOUTH);
    int short_bits = gamepad_is_controller("x", bits, 8);    /* (a too-short bit list is never read past) */
    check(pad && joy && !ours && !kbd && !mouse && !touch && !short_bits,
          "detect: gamepads and joysticks yes; keyboards, mice, touch screens and the console's own buttons no");

    /* 2) at start: only the controller among the devices plugged in is opened */
    plug(0, "r36s-keys");      set_bit(dev[0].keys, KEY_LEFTCTRL); set_bit(dev[0].keys, KEY_ENTER);
    plug(1, "USB Keyboard");   set_bit(dev[1].keys, KEY_Q); set_bit(dev[1].keys, KEY_SPACE);
    plug(2, "USB Mouse");      set_bit(dev[2].keys, BTN_LEFT);
    plug_gamepad(3, "Xbox Wireless Controller");
    gamepad_init(out);
    check(gamepad_poll(0) == 1 && status_is("Xbox Wireless Controller\n") && dev[3].open_now == 1 &&
          !dev[0].open_now && !dev[1].open_now && !dev[2].open_now,
          "start: the controller is opened and listed; the other devices are closed again");
    check(down_now == 0 && syncs == 0, "start: nothing held, nothing sent");

    /* 3) buttons -> the console's keys (A accepts) */
    press(3, BTN_SOUTH, 1); gamepad_poll(10);
    int a = down_now == K(K_A) && syncs == 1;
    press(3, BTN_SOUTH, 0); gamepad_poll(10);
    check(a && down_now == 0 && syncs == 2, "buttons: bottom = A (Left Ctrl), one group of changes each");
    press(3, BTN_EAST, 1); press(3, BTN_NORTH, 1); press(3, BTN_WEST, 1); gamepad_poll(10);
    int faces = down_now == (K(K_B) | K(K_X) | K(K_Y));
    press(3, BTN_EAST, 0); press(3, BTN_NORTH, 0); press(3, BTN_WEST, 0); gamepad_poll(10);
    check(faces && down_now == 0, "buttons: right = B (Left Alt), top = X (Space), left = Y (Left Shift)");
    press(3, BTN_TL, 1); press(3, BTN_TR, 1); press(3, BTN_TL2, 1); press(3, BTN_TR2, 1);
    press(3, BTN_SELECT, 1); press(3, BTN_START, 1); press(3, BTN_MODE, 1); press(3, BTN_THUMBL, 1);
    gamepad_poll(10);
    int rest = down_now == (K(K_L1) | K(K_R1) | K(K_L2) | K(K_R2) | K(K_SELECT) | K(K_START));
    press(3, BTN_TL, 0); press(3, BTN_TR, 0); press(3, BTN_TL2, 0); press(3, BTN_TR2, 0);
    press(3, BTN_SELECT, 0); press(3, BTN_START, 0); press(3, BTN_MODE, 0); press(3, BTN_THUMBL, 0);
    gamepad_poll(10);
    check(rest && down_now == 0 && bad_codes == 0,
          "buttons: L1 L2 R1 R2 SELECT START are the console's (Tab, Page Up, Backspace, Page Down, Esc, Enter); Home/sticks ignored");
    int syncs_before = syncs;
    queue(3, EV_KEY, BTN_SOUTH, 1); queue(3, EV_KEY, BTN_SOUTH, 2); queue(3, EV_SYN, SYN_REPORT, 0);
    gamepad_poll(10);
    int held_repeat = down_now == K(K_A) && syncs == syncs_before + 1;
    press(3, BTN_SOUTH, 0); gamepad_poll(10);
    check(held_repeat, "buttons: a held button (value 2) stays down and sends nothing new");

    /* 4) the D-pad: hat, stick, both */
    queue(3, EV_ABS, ABS_HAT0X, -1); queue(3, EV_ABS, ABS_HAT0Y, 1); queue(3, EV_SYN, SYN_REPORT, 0); gamepad_poll(10);
    int hat = down_now == (K(K_LEFT) | K(K_DOWN));
    queue(3, EV_ABS, ABS_HAT0X, 0); queue(3, EV_ABS, ABS_HAT0Y, 0); gamepad_poll(10);
    check(hat && down_now == 0, "D-pad: the hat is the D-pad");
    queue(3, EV_ABS, ABS_Y, -30000); gamepad_poll(10); int up = down_now == K(K_UP);
    queue(3, EV_ABS, ABS_Y, -10000); gamepad_poll(10); int up_kept = down_now == K(K_UP);
    queue(3, EV_ABS, ABS_Y, -9000); gamepad_poll(10); int up_gone = down_now == 0;
    queue(3, EV_ABS, ABS_Y, -15000); gamepad_poll(10); int not_yet = down_now == 0;
    queue(3, EV_ABS, ABS_Y, 0); gamepad_poll(10);
    check(up && up_kept && up_gone && not_yet, "D-pad: the left stick past half way; let go below 30 % (no flicker)");
    queue(3, EV_ABS, ABS_RX, 32767); queue(3, EV_ABS, ABS_Z, 32767); gamepad_poll(10);
    check(down_now == 0, "D-pad: the right stick and the analog triggers are ignored");

    /* 5) a controller plugged in later: found within 1.5 s, a button already held counts */
    plug_usb_pad(4);
    set_bit(dev[4].down, BTN_BASE4);                 /* START held while it is plugged in */
    gamepad_poll(10);
    int not_seen = !dev[4].open_now;
    wait_for_look();
    check(not_seen && dev[4].open_now == 1 && status_is("Xbox Wireless Controller\nUSB Gamepad\n") && down_now == K(K_START),
          "plug in: found at the next look (every 1.5 s), listed, its held START counts at once");
    press(4, BTN_BASE4, 0); gamepad_poll(10);
    check(down_now == 0, "plug in: a 0..255 stick resting at 128 holds nothing");
    press(4, BTN_THUMB2, 1); queue(4, EV_ABS, ABS_X, 0); gamepad_poll(10);
    int usb = down_now == (K(K_A) | K(K_LEFT));
    press(4, BTN_THUMB2, 0); queue(4, EV_ABS, ABS_X, 128); gamepad_poll(10);
    check(usb && down_now == 0, "USB Gamepad: button 3 (bottom) = A, its 0..255 stick = D-pad");

    /* 6) two controllers hold the same button */
    press(3, BTN_SOUTH, 1); press(4, BTN_THUMB2, 1); gamepad_poll(10);
    press(3, BTN_SOUTH, 0); gamepad_poll(10);
    int still = down_now == K(K_A);
    press(4, BTN_THUMB2, 0); gamepad_poll(10);
    check(still && down_now == 0, "two controllers: A stays down until both let go");

    /* 7) the kernel lost events (SYN_DROPPED): ask the device what is held */
    queue(3, EV_SYN, SYN_DROPPED, 0);
    set_bit(dev[3].down, BTN_EAST);                  /* (its press was lost) */
    dev[3].abs[ABS_HAT0X].value = 1;
    gamepad_poll(10);
    check(down_now == (K(K_B) | K(K_RIGHT)), "lost events: the held buttons and hat are read again from the device");
    clear_bit(dev[3].down, BTN_EAST); dev[3].abs[ABS_HAT0X].value = 0;
    queue(3, EV_KEY, BTN_EAST, 0); queue(3, EV_ABS, ABS_HAT0X, 0); gamepad_poll(10);

    /* 8) Settings > Controls > Confirm button = B: the bottom button is B */
    FILE *f = fopen(SETTINGS_FILE, "w");
    if (f) { fputs("accept_button=b\n", f); fclose(f); }
    gamepad_follow_settings();
    press(3, BTN_SOUTH, 1); press(3, BTN_EAST, 1); gamepad_poll(10);
    int swapped_both = down_now == (K(K_A) | K(K_B));
    press(3, BTN_EAST, 0); gamepad_poll(10);
    int south_b = down_now == K(K_B);
    rename(SETTINGS_FILE, SETTINGS_FILE ".old");     /* (no file = A, the default) */
    gamepad_follow_settings();
    int switched = down_now == K(K_A);               /* (still held: it now means A) */
    press(3, BTN_SOUTH, 0); gamepad_poll(10);
    check(swapped_both && south_b && switched && down_now == 0,
          "Confirm button B: bottom = B, right = A; changing it while held moves the held key");

    /* 9) at most 4 controllers */
    plug_gamepad(5, "Pad 3"); plug_gamepad(6, "Pad 4"); plug_gamepad(7, "Pad 5");
    wait_for_look();
    check(gamepad_poll(0) == GAMEPAD_MAX && dev[5].open_now == 1 && dev[6].open_now == 1 && !dev[7].open_now,
          "four controllers at most (a fifth waits for a free place)");
    gamepad_connected(names, sizeof names);
    check(!strcmp(names, "Xbox Wireless Controller, USB Gamepad, Pad 3, Pad 4"),
          "the list for Settings > Controls names them in order");

    /* 10) unplugged while a button is held: it is let go, the list forgets it, the fifth gets its place */
    press(4, BTN_TOP2, 1); gamepad_poll(10);
    int l1 = down_now == K(K_L1);
    dev[4].present = 0;                              /* (reads now fail with ENODEV) */
    gamepad_poll(10);
    check(l1 && down_now == 0 && dev[4].open_now == 0 && gamepad_poll(0) == 3 &&
          gamepad_connected(names, sizeof names) == 3 && !strstr(names, "USB Gamepad"),
          "unplugged: its held L1 is let go, its file is closed, the list forgets it at once");
    wait_for_look();
    check(dev[7].open_now == 1 && gamepad_connected(names, sizeof names) == 4 && !strstr(names, "USB Gamepad"),
          "unplugged: the waiting fifth controller takes the free place");

    /* 11) a Bluetooth name with a line break can't add a fake line to the list */
    dev[7].present = 0; gamepad_poll(10);
    plug_gamepad(8, "Evil\nPad");
    wait_for_look();
    check(gamepad_connected(names, sizeof names) == 4 && strstr(names, "Evil Pad"),
          "names: control characters become spaces");

    /* 12) the end: everything let go, the list removed */
    press(3, BTN_START, 1); gamepad_poll(10);
    gamepad_close();
    int open_left = 0;
    for (int i = 0; i < DEVICES; i++) open_left += dev[i].open_now;
    check(down_now == 0 && status_is(NULL) && open_left == 0, "close: START let go, every file closed, the list removed");

    /* 13) the console's own analog sticks (console.conf stick_devices: the
     * RK3326's adc-joystick): no buttons, two 0..1023 sticks resting near 512 */
    for (int i = 0; i < DEVICES; i++) dev[i].present = 0;
    plug(9, "adc-joystick");
    dev[9].has_abs = 1;
    static const int axes[] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };
    for (int i = 0; i < 4; i++) { dev[9].abs[axes[i]].maximum = 1023; dev[9].abs[axes[i]].value = 512; }
#define STICK(code, v) (queue(9, EV_ABS, (code), (v)), queue(9, EV_SYN, SYN_REPORT, 0), gamepad_poll(10))

    console_conf_clear();                            /* no console.conf (the HiChip) */
    gamepad_init(out);
    check(dev[9].open_now == 0, "no stick_devices setting (the HiChip): a buttonless stick device is not opened");
    gamepad_close();

    FILE *cf = fopen("/tmp/nzeus-gamepad-test/console.conf", "w");
    if (cf) { fputs("stick_devices = adc-joystick\n", cf); fclose(cf); }
    console_conf_load("/tmp/nzeus-gamepad-test/console.conf");
    gamepad_init(out);
    check(dev[9].open_now == 1 && down_now == 0 && gamepad_connected(names, sizeof names) == 0,
          "stick_devices = adc-joystick: opened, resting holds nothing, not listed as a controller");
    STICK(ABS_X, 1000); int right = down_now == K(K_RIGHT);
    STICK(ABS_X, 512);  int let_go = down_now == 0;
    STICK(ABS_Y, 20);   int s_up = down_now == K(K_UP);
    STICK(ABS_Y, 512);
    check(right && let_go && s_up, "left stick: x high = Right, back to the middle = let go, y low = Up");
    STICK(ABS_RX, 15);  int rleft = down_now == K(K_LEFT);
    STICK(ABS_RX, 512);
    STICK(ABS_RY, 1010); int rdown = down_now == K(K_DOWN);
    STICK(ABS_RY, 512);
    check(rleft && rdown && down_now == 0, "the right stick works too (built-in sticks only): x low = Left, y high = Down");
    gamepad_close();

    cf = fopen("/tmp/nzeus-gamepad-test/console.conf", "w");
    if (cf) { fputs("stick_devices = adc-joystick\nstick_swap_xy = yes\nstick_invert_y = yes\n", cf); fclose(cf); }
    console_conf_clear();
    console_conf_load("/tmp/nzeus-gamepad-test/console.conf");
    gamepad_init(out);
    STICK(ABS_X, 1000); int swapped = down_now == K(K_UP);  /* x is really y, and y is flipped: high = Up */
    STICK(ABS_X, 512);
    STICK(ABS_Y, 1000); int sw_right = down_now == K(K_RIGHT);
    STICK(ABS_Y, 512);
    check(swapped && sw_right && down_now == 0, "stick_swap_xy + stick_invert_y: x high = Up, y high = Right");
    gamepad_close();
    console_conf_clear();
#undef STICK

    printf("GAMEPAD TEST: %s (%d checks)\n", failures ? "FAILED" : "ALL PASS", checks);
    return failures ? 1 : 0;
}
