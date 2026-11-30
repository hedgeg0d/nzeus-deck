/* gamepad.c - game controllers as the console's buttons (see gamepad.h). */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>

#include "console_conf.h"       /* stick_devices, stick_swap_xy, stick_invert_x/y (per console) */
#include "gamepad.h"
#include "settings.h"           /* SETTINGS_FILE, settings_accept_is_b (the Confirm button) */

/* (older kernel headers, like the console SDK's, may not have these names yet) */
#ifndef BTN_SOUTH
#define BTN_SOUTH 0x130
#define BTN_EAST  0x131
#define BTN_NORTH 0x133
#define BTN_WEST  0x134
#endif
#ifndef BTN_DPAD_UP
#define BTN_DPAD_UP    0x220
#define BTN_DPAD_DOWN  0x221
#define BTN_DPAD_LEFT  0x222
#define BTN_DPAD_RIGHT 0x223
#endif

#define LOOK_AGAIN_MS   1500    /* how often to look for a newly connected controller */
#define EVENT_FILES       32    /* /dev/input/event0 .. event31 are looked at */

const char *gamepad_status_file = GAMEPAD_STATUS_FILE;
const char *gamepad_input_dir = "/dev/input";      /* (the PC tests point it at an empty folder) */

#define BIT(n) (1u << (n))

/* ---------- the console's buttons ----------
 * The Linux key codes the console's own button driver sends for them (the
 * same list as nzeus-modern.c's keymap and Retro Games' button table). */
enum { C_UP, C_DOWN, C_LEFT, C_RIGHT, C_A, C_B, C_X, C_Y, C_L1, C_R1, C_L2, C_R2, C_SELECT, C_START, C_COUNT };
static const int console_key[C_COUNT] = {
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_LEFTCTRL, KEY_LEFTALT, KEY_SPACE, KEY_LEFTSHIFT,
    KEY_TAB, KEY_BACKSPACE, KEY_PAGEUP, KEY_PAGEDOWN, KEY_ESC, KEY_ENTER,
};

/* ---------- a controller's buttons, named by where they are ----------
 * The D-pad, shoulders, SELECT and START have the same numbers as the
 * console's buttons above; only the four face buttons (4..7) are named by
 * position: bottom (south), right (east), top (north), left (west). */
enum { P_UP, P_DOWN, P_LEFT, P_RIGHT, P_SOUTH, P_EAST, P_NORTH, P_WEST,
       P_L1, P_R1, P_L2, P_R2, P_SELECT, P_START };

static const struct { int code, button; } button_map[] = {
    /* gamepads (Linux's standard layout: Xbox, PlayStation, 8BitDo...) */
    { BTN_SOUTH, P_SOUTH }, { BTN_EAST, P_EAST }, { BTN_NORTH, P_NORTH }, { BTN_WEST, P_WEST },
    { BTN_TL, P_L1 }, { BTN_TR, P_R1 }, { BTN_TL2, P_L2 }, { BTN_TR2, P_R2 },
    { BTN_SELECT, P_SELECT }, { BTN_START, P_START },
    { BTN_DPAD_UP, P_UP }, { BTN_DPAD_DOWN, P_DOWN }, { BTN_DPAD_LEFT, P_LEFT }, { BTN_DPAD_RIGHT, P_RIGHT },
    /* plain "USB Gamepad"s report joystick buttons 1..10 (BTN_TRIGGER ..
     * BTN_BASE4): 1 top, 2 right, 3 bottom, 4 left, 5 L1, 6 R1, 7 L2, 8 R2,
     * 9 SELECT, 10 START (both the SNES- and the PlayStation-style ones) */
    { BTN_TRIGGER, P_NORTH }, { BTN_THUMB, P_EAST }, { BTN_THUMB2, P_SOUTH }, { BTN_TOP, P_WEST },
    { BTN_TOP2, P_L1 }, { BTN_PINKIE, P_R1 }, { BTN_BASE, P_L2 }, { BTN_BASE2, P_R2 },
    { BTN_BASE3, P_SELECT }, { BTN_BASE4, P_START },
};
#define BUTTON_MAP_N ((int)(sizeof button_map / sizeof button_map[0]))

/* ---------- the open controllers ---------- */
typedef struct {
    int fd;                     /* its /dev/input/eventN (-1: a test controller without one) */
    int number;                 /* the N of eventN (-1: a test controller) */
    char name[64];
    uint32_t pressed;           /* P_* buttons held */
    uint32_t hat;               /* D-pad directions (P_UP..P_RIGHT) held on the hat */
    uint32_t stick[2];          /* ... on the left stick [0] and (built-in sticks only) the right one [1] */
    int lo[4], hi[4];           /* the sticks' ranges: [0] x, [1] y, [2] right x, [3] right y */
    int builtin;                /* 1 = the console's own sticks (console.conf stick_devices) */
} Pad;

/* ---------- the console's own analog sticks ----------
 * console.conf "stick_devices" names them (the RK3326 console: adc-joystick).
 * They have no buttons, so the controller rule below would skip them; here
 * they are taken anyway, and BOTH sticks work as the D-pad. Boards wire their
 * sticks differently, so three per-console switches (yes / no, default no):
 *   stick_swap_xy    the x and y numbers are the other way round
 *   stick_invert_x   pushing right gives the low numbers
 *   stick_invert_y   pushing down gives the low numbers
 * The HiChip console has no such setting: nothing changes there. */
static int builtin_stick(const char *name)
{
    return name && name[0] && console_conf_list_has(console_conf_get("stick_devices", ""), name);
}

static int conf_yes(const char *key)
{
    const char *v = console_conf_get(key, "no");
    return !strcmp(v, "yes") || !strcmp(v, "1");
}

static Pad pads[GAMEPAD_MAX];
static int pad_count;
static GamepadOut out_fn;
static uint32_t sent;           /* the console buttons (C_* bits) reported as down */
static int accept_b;            /* 1 = B is the Confirm button */
static long long looked_at_ms;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int has_bit(const unsigned char *bits, size_t size, int n)
{
    return (size_t)(n / 8) < size && (bits[n / 8] >> (n % 8) & 1);
}

/* a controller's held buttons -> the console's buttons */
static uint32_t to_console(uint32_t p)
{
    uint32_t face = BIT(P_SOUTH) | BIT(P_EAST) | BIT(P_NORTH) | BIT(P_WEST);
    uint32_t c = p & ~face;                          /* D-pad, shoulders, SELECT, START: the same numbers */
    if (p & BIT(P_SOUTH)) c |= BIT(accept_b ? C_B : C_A);   /* the bottom button always confirms */
    if (p & BIT(P_EAST))  c |= BIT(accept_b ? C_A : C_B);   /* ... and the right one goes back */
    if (p & BIT(P_NORTH)) c |= BIT(C_X);
    if (p & BIT(P_WEST))  c |= BIT(C_Y);
    return c;
}

/* Tell out() which console buttons went down or up since last time. */
static void send_changes(void)
{
    uint32_t want = 0;
    for (int i = 0; i < pad_count; i++)
        want |= to_console(pads[i].pressed | pads[i].hat | pads[i].stick[0] | pads[i].stick[1]);
    if (!out_fn || want == sent) return;
    for (int c = 0; c < C_COUNT; c++)
        if ((want ^ sent) & BIT(c)) out_fn(console_key[c], (want & BIT(c)) ? 1 : 0);
    out_fn(-1, 0);                                   /* (that was all for now) */
    sent = want;
}

/* One stick axis -> its two directions. Pushed more than half way = held;
 * it is let go again below 30 %, so a stick resting near the line does not
 * flicker. ax = which range (0..3, see Pad.lo); dir 0 = left/right, 1 = up/down;
 * held = the directions this stick holds now. */
static uint32_t stick_dirs(const Pad *p, int ax, int dir, uint32_t held, int value)
{
    uint32_t low = BIT(dir ? P_UP : P_LEFT), high = BIT(dir ? P_DOWN : P_RIGHT);
    int half = (p->hi[ax] - p->lo[ax]) / 2;
    if (half <= 0) return 0;                         /* (no such stick) */
    int d = value - (p->lo[ax] + half);              /* how far from the middle */
    uint32_t now = 0;
    if (d <= -half / 2 || (d < -half * 3 / 10 && (held & low))) now |= low;
    if (d >= half / 2 || (d > half * 3 / 10 && (held & high))) now |= high;
    return now;
}

/* one stick axis moved: ax 0/1 = left stick x/y, 2/3 = right stick x/y */
static void stick_moved(Pad *p, int ax, int value)
{
    int s = ax / 2, dir = ax % 2;
    if (p->builtin) {                                /* the console's own wiring (console.conf) */
        if (conf_yes("stick_swap_xy")) dir ^= 1;
        if (conf_yes(dir ? "stick_invert_y" : "stick_invert_x")) value = p->lo[ax] + p->hi[ax] - value;
    }
    uint32_t mask = dir ? (BIT(P_UP) | BIT(P_DOWN)) : (BIT(P_LEFT) | BIT(P_RIGHT));
    p->stick[s] = (p->stick[s] & ~mask) | stick_dirs(p, ax, dir, p->stick[s], value);
}

/* the hat (most controllers' D-pad): -1, 0 or 1 on each axis */
static uint32_t hat_dirs(int axis, int value)
{
    if (value < 0) return BIT(axis ? P_UP : P_LEFT);
    if (value > 0) return BIT(axis ? P_DOWN : P_RIGHT);
    return 0;
}

/* One event from a controller (type EV_KEY or EV_ABS; others are ignored). */
static void pad_event(Pad *p, int type, int code, int value)
{
    uint32_t across = BIT(P_LEFT) | BIT(P_RIGHT), updown = BIT(P_UP) | BIT(P_DOWN);
    if (type == EV_KEY) {
        for (int i = 0; i < BUTTON_MAP_N; i++) {
            if (button_map[i].code != code) continue;
            if (value) p->pressed |= BIT(button_map[i].button);   /* (2 = held: still down) */
            else p->pressed &= ~BIT(button_map[i].button);
        }
    } else if (type == EV_ABS) {
        if (code == ABS_HAT0X) p->hat = (p->hat & ~across) | hat_dirs(0, value);
        else if (code == ABS_HAT0Y) p->hat = (p->hat & ~updown) | hat_dirs(1, value);
        else if (code == ABS_X) stick_moved(p, 0, value);
        else if (code == ABS_Y) stick_moved(p, 1, value);
        else if (code == ABS_RX && p->builtin) stick_moved(p, 2, value);   /* (a controller's right stick: ignored) */
        else if (code == ABS_RY && p->builtin) stick_moved(p, 3, value);
    }
}

/* Ask the kernel what is held on this controller right now (when it is
 * opened, and when the kernel lost some events: SYN_DROPPED). */
static void read_state(Pad *p)
{
    unsigned char down[KEY_MAX / 8 + 1] = { 0 };
    struct input_absinfo a;
    p->pressed = p->hat = p->stick[0] = p->stick[1] = 0;
    if (ioctl(p->fd, EVIOCGKEY(sizeof down), down) >= 0)
        for (int i = 0; i < BUTTON_MAP_N; i++)
            if (has_bit(down, sizeof down, button_map[i].code)) p->pressed |= BIT(button_map[i].button);
    if (ioctl(p->fd, EVIOCGABS(ABS_HAT0X), &a) == 0) pad_event(p, EV_ABS, ABS_HAT0X, a.value);
    if (ioctl(p->fd, EVIOCGABS(ABS_HAT0Y), &a) == 0) pad_event(p, EV_ABS, ABS_HAT0Y, a.value);
    if (ioctl(p->fd, EVIOCGABS(ABS_X), &a) == 0) { p->lo[0] = a.minimum; p->hi[0] = a.maximum; pad_event(p, EV_ABS, ABS_X, a.value); }
    if (ioctl(p->fd, EVIOCGABS(ABS_Y), &a) == 0) { p->lo[1] = a.minimum; p->hi[1] = a.maximum; pad_event(p, EV_ABS, ABS_Y, a.value); }
    if (!p->builtin) return;
    if (ioctl(p->fd, EVIOCGABS(ABS_RX), &a) == 0) { p->lo[2] = a.minimum; p->hi[2] = a.maximum; pad_event(p, EV_ABS, ABS_RX, a.value); }
    if (ioctl(p->fd, EVIOCGABS(ABS_RY), &a) == 0) { p->lo[3] = a.minimum; p->hi[3] = a.maximum; pad_event(p, EV_ABS, ABS_RY, a.value); }
}

/* the status file: one connected controller's name a line (Settings > Controls
 * shows them). Written to a new file first, then swapped in. */
static void write_status(void)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.new", gamepad_status_file);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    for (int i = 0; i < pad_count; i++)
        if (!pads[i].builtin) fprintf(f, "%s\n", pads[i].name);   /* (the console's own sticks are no "controller") */
    fclose(f);
    rename(tmp, gamepad_status_file);
}

static Pad *add_pad(int fd, int number, const char *name)
{
    Pad *p = &pads[pad_count++];
    memset(p, 0, sizeof *p);
    p->fd = fd;
    p->number = number;
    snprintf(p->name, sizeof p->name, "%s", name && name[0] ? name : "Game controller");
    for (char *c = p->name; *c; c++) if ((unsigned char)*c < ' ') *c = ' ';   /* (a Bluetooth name could hold anything) */
    return p;
}

/* That controller was unplugged (or switched off): forget it. The last one
 * moves into its place. Its buttons count as let go. */
static void forget(int i)
{
    if (pads[i].fd >= 0) close(pads[i].fd);
    pads[i] = pads[--pad_count];
    write_status();
}

int gamepad_is_controller(const char *name, const unsigned char *keys, size_t keys_size)
{
    /* never the console's own buttons (gpio-keys, adc-keys: the RK3326 consoles'
     * built-in ones, which may send gamepad codes), nor NZEUS's own virtual devices */
    static const char *const ours[] = { "r36s-keys", "serializer-keys", "r36s-power-button", "gpio-keys", "adc-keys" };
    if (name) {
        for (size_t i = 0; i < sizeof ours / sizeof ours[0]; i++) if (!strcmp(name, ours[i])) return 0;
        if (!strncmp(name, "nzeus-", 6)) return 0;
    }
    /* a joystick or gamepad button: BTN_TRIGGER (0x120) .. BTN_THUMBR (0x13e).
     * (A keyboard, a mouse or a touch screen has none.) */
    for (int code = BTN_JOYSTICK; code <= BTN_THUMBR; code++)
        if (has_bit(keys, keys_size, code)) return 1;
    return 0;
}

static int already_open(int number)
{
    for (int i = 0; i < pad_count; i++) if (pads[i].number == number) return 1;
    return 0;
}

/* Open every controller that isn't open yet (the kernel makes its eventN
 * file the moment it is plugged in or connects over Bluetooth). */
static void look_for_pads(void)
{
    int found = 0;
    for (int n = 0; n < EVENT_FILES && pad_count < GAMEPAD_MAX; n++) {
        char path[300], name[64] = "";
        unsigned char keys[KEY_MAX / 8 + 1] = { 0 };
        if (already_open(n)) continue;
        snprintf(path, sizeof path, "%s/event%d", gamepad_input_dir, n);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        int builtin = builtin_stick(name);
        if (!builtin && (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0 || !gamepad_is_controller(name, keys, sizeof keys))) {
            close(fd);
            continue;
        }
        Pad *p = add_pad(fd, n, name);
        p->builtin = builtin;
        read_state(p);
        found = 1;
    }
    looked_at_ms = now_ms();
    if (found) write_status();
}

/* Read what controller i reported. 0 = it is gone (unplugged). */
static int read_pad(int i)
{
    Pad *p = &pads[i];
    struct input_event ev;
    ssize_t got;
    int dropped = 0;
    while ((got = read(p->fd, &ev, sizeof ev)) == (ssize_t)sizeof ev) {
        if (ev.type == EV_SYN && ev.code == SYN_DROPPED) dropped = 1;
        else pad_event(p, ev.type, ev.code, ev.value);
    }
    if (dropped) read_state(p);
    /* "nothing yet" is EAGAIN; the end of the file or any other error = gone */
    return !(got == 0 || (got < 0 && errno != EAGAIN && errno != EINTR));
}

void gamepad_init(GamepadOut out)
{
    out_fn = out;
    pad_count = 0;
    sent = 0;
    write_status();                                  /* (none yet: an old file from a crash is replaced) */
    look_for_pads();
    send_changes();                                  /* (a button already held when it was found) */
}

void gamepad_close(void)
{
    while (pad_count) forget(pad_count - 1);
    send_changes();                                  /* everything let go */
    unlink(gamepad_status_file);
}

int gamepad_poll(int wait_ms)
{
    struct pollfd pf[GAMEPAD_MAX];
    int n = 0;
    long long left = LOOK_AGAIN_MS - (now_ms() - looked_at_ms);
    if (wait_ms > left) wait_ms = left > 0 ? (int)left : 0;
    for (int i = 0; i < pad_count; i++) {
        if (pads[i].fd < 0) continue;
        pf[n].fd = pads[i].fd;
        pf[n].events = POLLIN;
        pf[n].revents = 0;
        n++;
    }
    if (wait_ms > 0) poll(pf, n, wait_ms);           /* (no controllers: just a short sleep) */
    for (int i = 0; i < pad_count; i++)
        if (pads[i].fd >= 0 && !read_pad(i)) forget(i--);
    if (now_ms() - looked_at_ms >= LOOK_AGAIN_MS) look_for_pads();
    send_changes();
    return pad_count;
}

void gamepad_set_accept_b(int b)
{
    accept_b = b != 0;
    send_changes();                                  /* (a held face button now means the other one) */
}

void gamepad_follow_settings(void)
{
    static struct stat last;
    static int seen;
    struct stat st;
    if (stat(SETTINGS_FILE, &st) != 0) memset(&st, 0, sizeof st);
    /* (the Settings app writes a new file and swaps it in: a new inode each time) */
    if (seen && st.st_ino == last.st_ino && st.st_mtime == last.st_mtime && st.st_size == last.st_size) return;
    last = st;
    seen = 1;
    settings_reload();
    gamepad_set_accept_b(settings_accept_is_b());
}

int gamepad_connected(char *buf, size_t n)
{
    char line[80];
    int count = 0;
    if (!n) return 0;
    buf[0] = '\0';
    FILE *f = fopen(gamepad_status_file, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        size_t len = strlen(buf);
        snprintf(buf + len, n - len, "%s%s", count ? ", " : "", line);
        count++;
    }
    fclose(f);
    return count;
}

#ifdef NZ_TESTING
int gamepad_test_attach(const char *name, int fd, int stick_min, int stick_max)
{
    if (pad_count >= GAMEPAD_MAX) return -1;
    if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    Pad *p = add_pad(fd, -1, name);
    p->builtin = builtin_stick(name);                 /* (console.conf stick_devices, like look_for_pads) */
    p->lo[0] = p->lo[1] = p->lo[2] = p->lo[3] = stick_min;
    p->hi[0] = p->hi[1] = p->hi[2] = p->hi[3] = stick_max;
    write_status();
    return pad_count - 1;
}

void gamepad_test_event(int pad, int type, int code, int value)
{
    if (pad < 0 || pad >= pad_count) return;
    pad_event(&pads[pad], type, code, value);
    send_changes();
}

void gamepad_test_detach(int pad)
{
    if (pad < 0 || pad >= pad_count) return;
    forget(pad);
    send_changes();
}
#endif
