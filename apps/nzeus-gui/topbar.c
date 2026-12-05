/* topbar.c - the top bar's settings (see topbar.h): saved choices, the order of the items,
 * the clock and date text. No drawing here: home.c lays the bar out from these. */
#include <stdio.h>
#include <string.h>
#include "settings.h"
#include "topbar.h"

static const char *const item_ids[TB_ITEMS] = { "clock", "network", "usb", "battery", "turbo" };

/* the order before the settings existed (clock, Wi-Fi, battery, rocket), the USB sign left of the rocket */
static const int default_order[TB_ITEMS] = { TB_CLOCK, TB_NETWORK, TB_BATTERY, TB_TURBO, TB_USB };

const char *topbar_item_id(int item) { return item >= 0 && item < TB_ITEMS ? item_ids[item] : ""; }

void topbar_order(int out[TB_ITEMS])
{
    char text[96], *p, *save = NULL;
    int used[TB_ITEMS] = { 0 }, n = 0;

    snprintf(text, sizeof text, "%s", settings_get("topbar_order", ""));
    for (p = strtok_r(text, ",", &save); p; p = strtok_r(NULL, ",", &save))
        for (int i = 0; i < TB_ITEMS; i++)
            if (!used[i] && !strcmp(p, item_ids[i])) { used[i] = 1; out[n++] = i; break; }
    for (int i = 0; i < TB_ITEMS; i++)                  /* what the file did not name: default places */
        if (!used[default_order[i]]) { used[default_order[i]] = 1; out[n++] = default_order[i]; }
}

void topbar_set_order(const int in[TB_ITEMS])
{
    char text[96] = "";
    for (int i = 0; i < TB_ITEMS; i++)
        snprintf(text + strlen(text), sizeof text - strlen(text), "%s%s", i ? "," : "", item_ids[in[i]]);
    settings_set("topbar_order", text);
}

int topbar_move(int item, int dir, const int list[], int n)
{
    int order[TB_ITEMS], at = -1, with = -1, in = -1;

    topbar_order(order);
    for (int i = 0; i < n; i++) if (list[i] == item) in = i;
    if (in < 0) return 0;
    in += dir;                                          /* the neighbour among the listed ones */
    if (in < 0 || in >= n) return 0;
    for (int i = 0; i < TB_ITEMS; i++) {
        if (order[i] == item) at = i;
        if (order[i] == list[in]) with = i;
    }
    if (at < 0 || with < 0) return 0;
    order[at] = list[in];
    order[with] = item;
    topbar_set_order(order);
    return 1;
}

static int choice(const char *key, const char *const names[], int n, int fallback)
{
    const char *v = settings_get(key, "");
    for (int i = 0; i < n; i++) if (!strcmp(v, names[i])) return i;
    return fallback;
}

static const char *const title_names[] = { "left", "center", "right", "off" };
static const char *const turbo_names[] = { "color", "static", "off" };
static const char *const net_names[] = { "connected", "always", "off" };
static const char *const date_names[] = { "off", "short", "long" };

int topbar_title(void) { return choice("topbar_title", title_names, 4, TB_TITLE_LEFT); }
void topbar_set_title(int v) { settings_set("topbar_title", title_names[v < 0 || v > 3 ? 0 : v]); }
int topbar_turbo(void) { return choice("topbar_turbo", turbo_names, 3, TB_TURBO_COLOR); }
void topbar_set_turbo(int v) { settings_set("topbar_turbo", turbo_names[v < 0 || v > 2 ? 0 : v]); }
int topbar_network(void) { return choice("topbar_network", net_names, 3, TB_NET_CONNECTED); }
void topbar_set_network(int v) { settings_set("topbar_network", net_names[v < 0 || v > 2 ? 0 : v]); }
int topbar_usb(void) { return strcmp(settings_get("topbar_usb", "on"), "off") != 0; }
void topbar_set_usb(int on) { settings_set("topbar_usb", on ? "on" : "off"); }
int topbar_clock_12h(void) { return !strcmp(settings_get("topbar_clock", "24h"), "12h"); }
void topbar_set_clock_12h(int on) { settings_set("topbar_clock", on ? "12h" : "24h"); }
int topbar_date(void) { return choice("topbar_date", date_names, 3, TB_DATE_OFF); }
void topbar_set_date(int v) { settings_set("topbar_date", date_names[v < 0 || v > 2 ? 0 : v]); }

void topbar_format_time(char *out, size_t n, time_t t)
{
    struct tm tm;
    localtime_r(&t, &tm);
    if (topbar_clock_12h())
        snprintf(out, n, "%d:%02d %s", tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min, tm.tm_hour < 12 ? "AM" : "PM");
    else
        snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

void topbar_format_date(char *out, size_t n, time_t t)
{
    static const char *const days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    struct tm tm;
    int d = topbar_date();
    localtime_r(&t, &tm);
    if (d == TB_DATE_SHORT) snprintf(out, n, "%02d.%02d", tm.tm_mday, tm.tm_mon + 1);
    else if (d == TB_DATE_LONG) snprintf(out, n, "%s %d %s", days[tm.tm_wday], tm.tm_mday, months[tm.tm_mon]);
    else out[0] = 0;
}
