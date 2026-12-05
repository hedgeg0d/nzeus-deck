/* console_conf.c - per-console settings (see console_conf.h).
 *
 * The file is plain "key = value" lines; '#' starts a comment. Values are kept
 * here (static storage), so the hw_* pointers that point at them stay valid for
 * the whole run. A line that is not understood is reported and skipped: a
 * broken file can only fall back to the built-in defaults, never crash. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "console_conf.h"
#include "hw.h"

#define MAX_SETTINGS 64                  /* (each console.conf has about 30 today) */
static struct { char key[32]; char value[160]; } settings[MAX_SETTINGS];
static int count;

/* trim spaces at both ends, in place */
static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

const char *console_conf_get(const char *key, const char *fallback)
{
    for (int i = 0; i < count; i++)
        if (!strcmp(settings[i].key, key)) return settings[i].value;
    return fallback;
}

void console_conf_clear(void)
{
    count = 0;
}

int console_conf_list_has(const char *list, const char *name)
{
    size_t n = strlen(name);
    const char *p = list;
    if (!n) return 0;
    while (*p) {
        while (*p == ' ' || *p == ',') p++;                  /* skip separators */
        const char *end = strchr(p, ',');
        if (!end) end = p + strlen(p);
        const char *last = end;
        while (last > p && last[-1] == ' ') last--;         /* (spaces before the comma) */
        if ((size_t)(last - p) == n && !strncmp(p, name, n)) return 1;
        p = end;
    }
    return 0;
}

/* The hardware paths a console can change. "none" = this console has no
 * such file: an empty path, which every hw_ function treats as "not there". */
static const struct { const char *key; const char **target; } paths[] = {
    { "backlight_file",  &hw_backlight_file },
    { "capacity_file",   &hw_capacity_file },
    { "charger_file",    &hw_charger_file },
    { "levels_file",     &hw_levels_file },
    { "power_driver",    &hw_power_driver },
    { "restart_property", &hw_restart_prop },
    { "ctl_dev",         &hw_ctl_dev },
    { "pcm_dev",         &hw_pcm_dev },
    { "headphones_file", &hw_headphones_file },
    { "turbo_tool",      &hw_turbo_tool },
};

int console_conf_load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256];
    int lineno = 0;
    count = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        size_t len = strlen(line);
        if (len == sizeof line - 1 && line[len - 1] != '\n') {   /* longer than the buffer */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') {}         /* drop the rest of that line */
            fprintf(stderr, "console.conf line %d: too long (skipped)\n", lineno);
            continue;
        }
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *s = trim(line);
        if (!*s) continue;                                   /* empty or comment only */
        char *eq = strchr(s, '=');
        if (!eq) {
            fprintf(stderr, "console.conf line %d: no '=' (skipped)\n", lineno);
            continue;
        }
        *eq = 0;
        char *key = trim(s), *value = trim(eq + 1);
        if (!*key || strlen(key) >= sizeof settings[0].key || strlen(value) >= sizeof settings[0].value) {
            fprintf(stderr, "console.conf line %d: key or value too long (skipped)\n", lineno);
            continue;
        }
        int slot = -1;                                       /* the same key again replaces it */
        for (int i = 0; i < count; i++)
            if (!strcmp(settings[i].key, key)) slot = i;
        if (slot < 0) {
            if (count == MAX_SETTINGS) {
                fprintf(stderr, "console.conf line %d: too many settings (skipped)\n", lineno);
                continue;
            }
            slot = count++;
        }
        snprintf(settings[slot].key, sizeof settings[slot].key, "%s", key);
        snprintf(settings[slot].value, sizeof settings[slot].value, "%s", value);
    }
    fclose(f);

    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        const char *v = console_conf_get(paths[i].key, NULL);
        if (v) *paths[i].target = strcmp(v, "none") ? v : "";
    }
    return count;
}
