/* hw.c - the hardware rules that are not one device: the brightness curve,
 * the battery line, restart / power off, and the clock keeper (see hw.h).
 * The devices themselves (backlight, battery, sound...) are in hw_modern.c. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "console_conf.h"
#include "hw.h"
#include "settings.h"

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* 0..100 % -> the backlight driver's level 23..255 (a curve: equal steps look equal) */
int hw_backlight_value(int percent)
{
    int p = clamp(percent, 0, 100);
    return p < 43 ? p + 23 : p * p / 43 + 23;
}

/* battery reading (one byte, the power driver's "battery=" level) -> %: a
 * straight line from HW_BATT_EMPTY (0 %) to HW_BATT_FULL (100 %). (The
 * factory menu's formula said ~35 % when this console died at 128.) */
int hw_battery_from_adc(int b)
{
    if (b < 0) return -1;
    if (b <= HW_BATT_EMPTY) return 0;
    if (b >= HW_BATT_FULL) return 100;
    return (b - HW_BATT_EMPTY) * 100 / (HW_BATT_FULL - HW_BATT_EMPTY);
}

const char *hw_sleep_state_file = "/sys/power/state";
const char *hw_wake_irqs_file = "/proc/interrupts";
const char *hw_restart_prop = "/sys/bus/platform/devices/188184d0.power/of_node/nzeus,restart-watchdog";

int hw_can_reboot(void)
{
    return access(hw_restart_prop, F_OK) == 0;
}

/* Only offer sleep when the console can enter s2idle and wake with Power. */
int hw_can_sleep(void)
{
    char line[256], state[32];
    int wake = 0, freeze = 0;
    if (access(hw_power_driver, F_OK) != 0 || access(hw_sleep_state_file, W_OK) != 0) return 0;
    FILE *f = fopen(hw_wake_irqs_file, "r");
    if (!f) return 0;
    while (!wake && fgets(line, sizeof line, f)) wake = strstr(line, "r36s-power-wake") != NULL;
    fclose(f);
    if (!wake) return 0;
    f = fopen(hw_sleep_state_file, "r");
    if (!f) return 0;
    while (!freeze && fscanf(f, "%31s", state) == 1) freeze = !strcmp(state, "freeze");
    fclose(f);
    return freeze;
}

/* ---- Turbo mode ---- */
const char *hw_turbo_tool = "/usr/local/sbin/nzeus-turbo";
const char *hw_turbo_mode_file = "/run/nzeus/mode.conf";
const char *hw_turbo_reverted_file = "/run/nzeus/reverted";

/* Restart is possible only with the watchdog restart and the Debian system (see hw_reboot). */
static int can_reboot(void);
#ifndef NZ_TESTING
const char *hw_restart_prop = "/sys/bus/platform/devices/188184d0.power/of_node/nzeus,restart-watchdog";
static int can_reboot(void) { return access(hw_restart_prop, F_OK) == 0 && access("/etc/debian_version", F_OK) == 0; }
#else
static int can_reboot(void) { return 1; }               /* the PC tests pretend, and count the switches */
int hw_test_turbo_switches;                              /* how often a switch + restart was done */
#endif

int hw_turbo_supported(void)
{
    return !strcmp(console_conf_get("turbo", "no"), "yes") && *hw_turbo_tool &&
           access(hw_turbo_tool, X_OK) == 0 && can_reboot();
}

/* one "key = value" of /run/nzeus/mode.conf: 1 and VALUE filled when found */
static int mode_conf_get(const char *key, char *value, size_t size)
{
    FILE *f = fopen(hw_turbo_mode_file, "r");
    char line[128], k[32], v[64];
    int found = 0;
    if (!f && *hw_turbo_tool && access(hw_turbo_tool, X_OK) == 0) {
        /* no mode.conf (the tool's boot step did not run, or /run was cleared): ask the tool to
         * write it, at most every 10 s */
        static time_t asked_at;
        time_t now = hw_now();
        if (!asked_at || now - asked_at >= 10 || now < asked_at) {
            char cmd[256];
            asked_at = now ? now : 1;
            snprintf(cmd, sizeof cmd, "'%s' status >/dev/null 2>&1", hw_turbo_tool);
            if (system(cmd) == 0) f = fopen(hw_turbo_mode_file, "r");
        }
    }
    if (!f) return 0;
    while (!found && fgets(line, sizeof line, f))
        if (line[0] != '#' && sscanf(line, " %31[a-z_] = %63s", k, v) == 2 && !strcmp(k, key)) {
            snprintf(value, size, "%s", v);
            found = 1;
        }
    fclose(f);
    return found;
}

int hw_turbo_active(void)
{
    char v[64];
    return mode_conf_get("mode", v, sizeof v) && !strcmp(v, "turbo");
}

int hw_turbo_avp(void)
{
    char cmd[256], line[64];
    int result = -1;
    if (!hw_turbo_active() || !*hw_turbo_tool) return -1;
    snprintf(cmd, sizeof cmd, "'%s' status 2>/dev/null", hw_turbo_tool);
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    while (fgets(line, sizeof line, p)) {
        if (!strncmp(line, "avp=ready", 9)) result = 1;
        else if (!strncmp(line, "avp=stuck", 9)) result = 0;
    }
    pclose(p);
    return result;
}

int hw_turbo_reverted(void)
{
    if (access(hw_turbo_reverted_file, F_OK) != 0) return 0;
    unlink(hw_turbo_reverted_file);
    return 1;
}

int hw_turbo_switch(int on)
{
    char cmd[256];
    if (!hw_turbo_supported()) return -1;
    snprintf(cmd, sizeof cmd, "'%s' set %s >/dev/null 2>&1", hw_turbo_tool, on ? "turbo" : "normal");
    if (system(cmd) != 0) return -1;                      /* the tool left the old kernel in place */
#ifdef NZ_TESTING
    hw_test_turbo_switches++;
    return 0;
#else
    return hw_reboot();
#endif
}

#ifdef NZ_TESTING                   /* PC tests: never touch the PC's own power or clock */
void hw_sync(void) {}
int hw_reboot(void) { return -1; }
int hw_sleep(void) { return -1; }
int hw_test_power_offs;             /* how often a power-off was asked for (tests check it) */
int hw_power_off(void) { hw_test_power_offs++; return -1; }

/* The pretend clock: it starts at fake_base and ticks with the PC clock. */
static time_t fake_base, fake_set_at;
void hw_test_set_now(time_t t) { fake_base = t; fake_set_at = time(NULL); }
time_t hw_now(void) { return fake_base ? fake_base + (time(NULL) - fake_set_at) : time(NULL); }
static int set_system_time(time_t t) { hw_test_set_now(t); return 0; }   /* only the pretend clock moves */
#else
void hw_sync(void) { sync(); }
int hw_sleep(void)
{
    if (!hw_can_sleep()) return -1;
    FILE *f = fopen(hw_sleep_state_file, "w");
    if (!f) return -1;
    int ok = fputs("freeze", f) >= 0 && fflush(f) == 0;
    if (fclose(f) != 0) ok = 0;
    return ok ? 0 : -1;
}
/* Debian stops services and unmounts data before requesting a restart. The
 * HiChip default requires its watchdog. The RK3326 profile uses PSCI. */
static int going_down;      /* switching off: no more clock saves */
int hw_reboot(void)
{
    if (!hw_can_reboot() || access("/etc/debian_version", F_OK) != 0) return -1;
    hw_clock_save();
    going_down = 1;
    if (system("/sbin/reboot") == 0) return 0;
    going_down = 0;
    return -1;
}
int hw_power_off(void)
{
    hw_clock_save();
    going_down = 1;
    /* the SD Debian: its own shutdown (saves the clock, stops services, unmounts
     * /data), then the kernel switches off through the power driver (pin L01) */
    if (access("/etc/debian_version", F_OK) == 0 && access(hw_power_driver, F_OK) == 0 &&
        system("/sbin/poweroff") == 0) return 0;
    if (hw_modern_power_off() == 0) return 0;       /* (does not come back when it works) */
    going_down = 0;                                 /* it did not happen: NZEUS goes on */
    return -1;
}

time_t hw_now(void) { return time(NULL); }
static int set_system_time(time_t t)
{
    struct timeval tv = { t, 0 };
    return settimeofday(&tv, NULL);                 /* NZEUS runs as root on the console */
}
#endif

/* ---------- the clock keeper (see hw.h) ---------- */
#define CLOCK_FILE NZ_DIR "/" HW_CLOCK_FILE_NAME

#ifdef NZ_TESTING
static int going_down;      /* (the PC tests never switch off) */
#endif

int hw_clock_save(void)
{
    if (going_down) return 0;                       /* saved a moment ago; a write now could be cut off */
    time_t now = hw_now();
    if (now < HW_CLOCK_MIN) return -1;              /* not set yet (1970): keep the saved time */
    char tmp[] = CLOCK_FILE ".tmp", words[40];
    strftime(words, sizeof words, "%Y-%m-%d %H:%M:%S UTC", gmtime(&now));
    mkdir(NZ_DIR, 0755);
    FILE *f = fopen(tmp, "w");                      /* a .tmp file first, then rename it: */
    if (!f) return -1;                              /* a power cut never leaves half a file */
    fprintf(f, "%lld\n%s\n", (long long)now, words);
    fflush(f);
    fsync(fileno(f));
    if (fclose(f) != 0) { unlink(tmp); return -1; }
    return rename(tmp, CLOCK_FILE) == 0 ? 0 : -1;
}

/* the time saved in clock.txt, or 0 */
static time_t saved_time(void)
{
    long long t = 0;
    FILE *f = fopen(CLOCK_FILE, "r");
    if (!f) return 0;
    if (fscanf(f, "%lld", &t) != 1) t = 0;
    fclose(f);
    return (t >= HW_CLOCK_MIN && t < HW_CLOCK_MAX) ? (time_t)t : 0;
}

int hw_clock_restore(void)
{
    time_t saved = saved_time();
    if (!saved) return 0;                           /* nothing saved yet */
    if (hw_now() >= saved) return 0;                /* the clock is already right (or newer) */
    return set_system_time(saved) == 0;
}

int hw_set_time(time_t t)
{
    if (t < HW_CLOCK_MIN || t >= HW_CLOCK_MAX) return -1;
    if (set_system_time(t) != 0) return -1;
    hw_clock_save();                                /* saved at once: survives switching off */
    return 0;
}

void hw_clock_keep(uint32_t now_ms)
{
    static uint32_t last;
    static int started;
    if (!started) { started = 1; last = now_ms; return; }
    if ((int32_t)(now_ms - last) >= 60000) {        /* once a minute */
        last = now_ms;
        hw_clock_save();
    }
}

void hw_apply_timezone(int hours)
{
    /* POSIX writes the offset the other way round: UTC+3 is "<+03>-3" */
    char tz[32];
    hours = clamp(hours, -12, 14);
    snprintf(tz, sizeof tz, "<%+03d>%d", hours, -hours);
    setenv("TZ", tz, 1);
    tzset();
}
