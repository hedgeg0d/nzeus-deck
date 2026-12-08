/* test_console_conf.c - PC test of console_conf.c (per-console device names),
 * with fake files in /tmp/nzconftest. Built by `scripts/build_nzeus_modern.sh test`
 * with the PC's gcc and -DNZ_TESTING. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "console_conf.h"
#include "hw.h"

#define DIR "/tmp/nzconftest"
static int failures;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}

int main(void)
{
    if (system("rm -rf " DIR " && mkdir -p " DIR "/bat " DIR "/chg") != 0) return 1;
    const char *hichip_capacity = hw_capacity_file;          /* the built-in (HiChip) defaults */
    const char *hichip_ctl = hw_ctl_dev;
    const char *hichip_power = hw_power_driver;

    /* 1) no file: nothing changes (the HiChip console) */
    check(console_conf_load(DIR "/missing.conf") == -1, "no console.conf: load says -1");
    check(hw_capacity_file == hichip_capacity && hw_ctl_dev == hichip_ctl && hw_power_driver == hichip_power,
          "no console.conf: every hw_ path keeps its built-in default");
    check(!strcmp(console_conf_get("fb_name", "hc16xx-gma-argb"), "hc16xx-gma-argb"),
          "no console.conf: fb_name falls back to the HiChip name");
    check(strstr(hw_restart_prop, "nzeus,restart-watchdog") != NULL,
          "no console.conf: Reboot keeps the HiChip watchdog check");

    /* 2) an RK3326-style file, with comments, spaces and a bad line */
    put(DIR "/rk.conf",
        "# RK3326 R36S\n"
        "fb_name = rockchipdrmfb\n"
        "  fb_format=xrgb8888   # trailing comment\n"
        "button_devices = gpio-keys, adc-keys ,rk805 pwrkey\n"
        "this line has no equals sign\n"
        "capacity_file = " DIR "/bat/capacity\n"
        "charger_file = " DIR "/chg/online\n"
        "restart_property = " DIR "/rockchip-psci\n"
        "levels_file = none\n"
        "\n");
    int n = console_conf_load(DIR "/rk.conf");
    check(n == 7, "RK file: 7 settings read, the line without '=' skipped");
    check(!strcmp(console_conf_get("fb_name", "x"), "rockchipdrmfb"), "fb_name read (spaces trimmed)");
    check(!strcmp(console_conf_get("fb_format", "x"), "xrgb8888"), "fb_format read (trailing comment dropped)");
    check(!strcmp(hw_capacity_file, DIR "/bat/capacity") && !strcmp(hw_charger_file, DIR "/chg/online"),
          "capacity_file / charger_file point hw_modern.c at the new files");
    check(!strcmp(hw_levels_file, ""), "levels_file = none -> empty path (not on this console)");
    check(hw_ctl_dev == hichip_ctl, "a key the file does not set (ctl_dev) keeps its default");
    check(!hw_can_reboot(), "RK reboot is refused until the console's restart property exists");
    put(DIR "/rockchip-psci", "arm,psci-1.0");
    check(hw_can_reboot(), "RK reboot accepts the configured firmware property without a HiChip watchdog");

    /* 3) hw_modern.c really reads through the new paths */
    put(DIR "/bat/capacity", "73\n");
    put(DIR "/chg/online", "1\n");
    check(hw_battery_percent() == 73, "battery % read from the console.conf capacity_file");
    check(hw_battery_charging() == 1, "charger read from the console.conf charger_file");
    check(hw_battery_raw() == -1, "levels_file none: no raw HiChip reading (no crash)");

    /* 4) the button-device list */
    const char *list = console_conf_get("button_devices", "");
    check(console_conf_list_has(list, "gpio-keys") && console_conf_list_has(list, "adc-keys") &&
          console_conf_list_has(list, "rk805 pwrkey"), "all three button devices found (spaces around commas ignored)");
    check(!console_conf_list_has(list, "gpio") && !console_conf_list_has(list, "keys") &&
          !console_conf_list_has(list, ""), "no partial or empty matches");
    check(!console_conf_list_has(list, "r36s-keys"), "the HiChip device is not in the RK list");
    check(console_conf_list_has("r36s-keys,serializer-keys,r36s-power-button", "serializer-keys"),
          "the HiChip default list still matches its own devices");

    /* 5) the same key twice: the last one wins; clear() forgets */
    put(DIR "/twice.conf", "fb_name = a\nfb_name = b\n");
    check(console_conf_load(DIR "/twice.conf") == 1 && !strcmp(console_conf_get("fb_name", "x"), "b"),
          "a key given twice: one setting, the last value wins");
    console_conf_clear();
    check(!strcmp(console_conf_get("fb_name", "fallback"), "fallback"), "clear(): settings forgotten");

    /* 6) a value too long for its slot is skipped, not cut */
    char big[400];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = 0;
    FILE *f = fopen(DIR "/long.conf", "w");
    if (f) { fprintf(f, "fb_name = %s\nfb_format = argb8888\n", big); fclose(f); }
    check(console_conf_load(DIR "/long.conf") == 1 && !strcmp(console_conf_get("fb_name", "safe"), "safe"),
          "an over-long value is skipped (falls back), the next line still read");

    printf("%s\n", failures ? "CONSOLE_CONF TEST FAILED" : "CONSOLE_CONF TEST PASSED");
    return failures ? 1 : 0;
}
