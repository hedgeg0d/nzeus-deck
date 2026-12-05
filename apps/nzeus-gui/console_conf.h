#ifndef NZEUS_CONSOLE_CONF_H
#define NZEUS_CONSOLE_CONF_H

/* Per-console settings: which screen, buttons, battery and sound devices this
 * console's kernel gives NZEUS. One small text file per console port, e.g.
 * ports/r36s-rk3326/rootfs/debian/overlay/etc/nzeus/console.conf:
 *
 *     # comment
 *     fb_name = rockchipdrmfb
 *     button_devices = gpio-keys, adc-keys, rk805 pwrkey
 *
 * No file (the HiChip console) = every built-in default stays as it is.
 * Known keys:
 *   fb_name          the framebuffer's name (/sys/class/graphics/fb0/name)
 *   fb_format        argb8888 (default: alpha byte at bit 24) or xrgb8888 (no alpha)
 *   button_devices   the console's own input devices, comma separated
 *   backlight_file, capacity_file, charger_file, levels_file, power_driver,
 *   ctl_dev, pcm_dev, headphones_file, turbo_tool
 *                    the hw_modern.c paths (see hw.h); "none" = not on this console
 *   restart_property the kernel's board-specific restart capability (see hw.c)
 *   turbo            yes = the console has a Turbo mode (hw_turbo_*, docs/CONSOLE-CONF.md)
 */

#define CONSOLE_CONF_FILE "/etc/nzeus/console.conf"

/* Read PATH and apply the hw_* paths it sets. Returns how many settings were
 * read, or -1 when there is no such file (then nothing changes). */
int console_conf_load(const char *path);

/* A setting's value, or FALLBACK when the file did not set it. */
const char *console_conf_get(const char *key, const char *fallback);

/* Forget every setting (the PC tests). The hw_* paths are not reset. */
void console_conf_clear(void);

/* 1 when NAME is one of the comma-separated names in LIST (spaces around the
 * commas are ignored; an empty NAME never matches). */
int console_conf_list_has(const char *list, const char *name);

#endif
