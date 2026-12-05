/* home.c - the NZEUS Linux home screen (handheld mode).
 *
 * Layout on the 640x480 screen:
 *   top:    status bar  - "NZEUS", Wi-Fi, battery, clock
 *   middle: 4 x 3 grid of tiles; the selected one has an accent frame
 *           (Wi-Fi is in Settings; its tile is now "Tools": the extra tools)
 *   then:   the page dots (the lit one = the page shown)
 *   bottom: hint bar    - which buttons do what
 *
 * Pages: page 1 = the 12 apps (always the same). Page 2 = the App Store tile,
 * then the programs installed from the store (home.txt, read by appstore.c),
 * 11 of them; pages 3, 4 ... = 12 programs each. Pages appear and go away by
 * themselves as programs are installed and removed.
 * The D-pad moves the selection (past the right edge: the next page, past
 * the left edge: the page before), L1 / R1 = a page back / on, A opens.
 * Colours and fonts come from the theme (theme.h), icons from icons.c.
 * The names and hints are in the language in use (i18n.h): Settings >
 * Appearance > Language redraws them at once. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "home.h"
#include "i18n.h"
#include "appstore.h"
#include "app_runprog.h"
#include "nzapps.h"
#include "icons.h"
#include "iconpack.h"
#include "nzui.h"
#include "theme.h"
#include "ui.h"
#include "settings.h"
#include "console_conf.h"
#include "hw.h"
#include "topbar.h"

#define BAR_H   30
#define HINT_H  28
#define COLS    4
#define ROWS    3
#define GAP     10
#define DOT     7       /* a page dot's size (px) */
#define DOTS_H  18      /* the band under the grid for the page dots (the dot + 5-6 px above and below) */

static const char *const names[APP_ALL_COUNT] = {
    "Terminal", "Files", "Editor", "Python", "Car", "Web",
    "Electronics", "Arduino", "Claude", "Media", "Wi-Fi", "Settings",
    "Task Manager", "Calculator", "Notes", "Clock", "Images", "WhatsApp",
    "Probe", "Dev toolbox", "Health", "Bluetooth scanner", "Update NZEUS Deck", "App Store",
};

/* What the 12 tiles of page 1 open, in screen order. Wi-Fi is not here: it
 * lives in Settings > Wi-Fi. The Tools list has no tile: the Y button opens it
 * on every screen.
 * TILE_RETRO = Retro Games (hedgeg0d's emulators app, from the App Store). The
 * tile is always there: before Retro Games is installed it opens its page in
 * the App Store (one A installs it), after that it opens the app. */
#define TILE_RETRO (-2)
#define RETRO_NAME "Retro Games"
#define RETRO_APP  "nzeus-emulators"     /* its name in the App Store's list */
#define TILE_COUNT 12
static const int grid[TILE_COUNT] = {
    APP_TERMINAL, APP_FILES, APP_EDITOR, APP_PYTHON,
    APP_CAR, APP_WEB, APP_ELECTRONICS, APP_ARDUINO,
    APP_CLAUDE, APP_MEDIA, TILE_RETRO, APP_SETTINGS,
};
#define PAGE2_PROGS 11  /* page 2 = the App Store tile + 11 programs */

static lv_obj_t *home_scr;          /* the screen Home is on */
static lv_obj_t *tiles[TILE_COUNT]; /* the tiles of the page shown (NULL = no tile there) */
static lv_obj_t *dots;              /* the row of page dots */
static lv_obj_t *hint_bar;          /* the bar at the bottom (button hints) */
/* The status bar: Home's own (bars[0]) and the copy Settings > Top bar draws while it is open (bars[1], so
 * the changes can be seen as they are made). V is the one being drawn; the names below are its parts. */
typedef struct {
    lv_obj_t *name;        /* "NZEUS Deck" */
    lv_obj_t *clock;       /* the clock (and the date before it) */
    lv_obj_t *net;         /* the Wi-Fi sign */
    lv_obj_t *usb;         /* the USB sign: a PC is connected */
    lv_obj_t *icon;        /* the battery picture (frame, nub, bars) */
    lv_obj_t *fill[4];     /* its fill: 4 bars, or (percent mode) only [0] as one proportional bar */
    lv_obj_t *pct;         /* "78%", beside the picture in percent mode */
    lv_obj_t *rocket;      /* Turbo mode's rocket */
    lv_obj_t *badge;       /* e.g. "CLAUDE" while Claude can reach the console (Home's bar only) */
    int preview;           /* the copy in Settings: shows every item as if it were there */
} BarView;
static BarView bars[2], *V = &bars[0];
#define bar_name (V->name)
#define bar_clock (V->clock)
#define bar_net (V->net)
#define bar_usb (V->usb)
#define batt_icon (V->icon)
#define batt_fill (V->fill)
#define batt_pct (V->pct)
#define bar_rocket (V->rocket)
#define bar_badge (V->badge)
static int turbo_state = -1;
/* what the bar shows now: kept so a change in Settings > Top bar can lay it out again at once */
static struct { char clock[16]; int battery, wifi, usb; } shown = { "--:--", -1, 0, 0 };
static int page;                    /* the page shown: 0 = page 1 */
static int selected;                /* index of the selected tile on that page */
static int drawn_pack = -1;         /* the icon pack the tiles were drawn with */
static int drawn_retro = -1;        /* 1 = Retro Games was installed when page 1 was drawn */

/* ---- the program tiles (pages 2, 3 ...) ----
 * home.txt only has the programs' names. A tile also needs the category (for
 * its icon), and the command and button changes to open the program: those
 * are in the store's big list (catalog.tsv, about 1 MB). So the list is read
 * only when home.txt names a program Home hasn't looked up yet (after an
 * install), what the tiles need is copied here, and the list's memory goes
 * back at once. (When the App Store is open it has the list loaded already:
 * then Home just uses it and leaves it as it is.) */
typedef struct {
    char name[96];       /* the program's name (also the tile's text) */
    char command[96];    /* what the program screen runs */
    char keys[128];      /* its button changes, "" = none */
    int category;        /* AS_CAT_... (picks the icon) */
    int looked_up;       /* 1 = looked up in the list (found or not) */
    int tile;            /* 1 = gets a tile: a program in the list, not a library */
    int nzapp;           /* 1 = an NZEUS app (nzapps.c opens it, not the program screen) */
    char label[64];      /* an NZEUS app's title from its description ("Games"); "" = the name */
} Prog;

static Prog *progs;      /* every name in home.txt, in order */
static int prog_n;       /* how many */
static int tile_n;       /* how many of them get a tile */

/* each app's picture in the icon packs (iconpack.h); NULL = none (the line icon) */
static const char *const pack_keys[APP_ALL_COUNT] = {
    "terminal", "files", "editor", "python", "car", "web",
    "electronics", "arduino", "claude", "media", "wifi", "settings",
    "taskmanager", "calculator", "notes", "clock", "images", "whatsapp",
    "probe", "devtools", "health", "bluetooth", "update", "appstore",
};
const char *home_app_pack_key(int app)
{
    return app >= 0 && app < APP_ALL_COUNT ? pack_keys[app] : NULL;
}

/* a store category's picture: "cat-games", ... (also the App Store's) */
const char *home_category_key(int category)
{
    static const char *const k[AS_CAT_COUNT] = {
        "cat-installed", "cat-tested", "cat-nzeus", "cat-games", "cat-tools", "cat-internet",
        "cat-programming", "cat-python", "cat-electronics", "cat-science", "cat-sound" };
    return category >= 0 && category < AS_CAT_COUNT ? k[category] : "cat-tools";
}

const char *home_app_name(int app)
{
    if (app == APP_RUNPROG) return "Program";               /* (the program screen: in no list) */
    return (app >= 0 && app < APP_ALL_COUNT) ? names[app] : "?";
}

int home_selected(void) { return selected; }
int home_page(void) { return page + 1; }

/* the tile that opens `app` on page 1 (-1: no tile) */
static int tile_of(int app)
{
    for (int i = 0; i < TILE_COUNT; i++) if (grid[i] == app) return i;
    return -1;
}

int home_app_icon(int app)
{
    static const int extra[] = { ICON_TASKMGR, ICON_CALCULATOR, ICON_NOTES, ICON_CLOCK, ICON_IMAGE, ICON_CHAT, ICON_GAUGE, ICON_FILE_CODE, ICON_SYSTEM, ICON_KEYBOARD, ICON_POWER, ICON_STORE };
    if (app >= 0 && app < APP_COUNT) return app;          /* the 12 apps: same order as the icons */
    if (app >= APP_COUNT && app < APP_ALL_COUNT) return extra[app - APP_COUNT];
    return ICON_FILE;
}

/* the icon for a program from the store: one per category */
static int category_icon(int category)
{
    switch (category) {
    case AS_CAT_GAMES:       return ICON_GAME;
    case AS_CAT_INTERNET:    return ICON_WEB;
    case AS_CAT_PROGRAMMING: return ICON_FILE_CODE;
    case AS_CAT_PYTHON:      return ICON_PYTHON;
    case AS_CAT_ELECTRONICS: return ICON_ELECTRONICS;
    case AS_CAT_SCIENCE:     return ICON_GAUGE;
    case AS_CAT_SOUND:       return ICON_MUSIC;
    default:                 return ICON_SYSTEM;           /* Tools (and anything else) */
    }
}

/* ---------------------------------------------------------------- the pages */

int home_page_count(void)
{
    int more = tile_n - PAGE2_PROGS;                       /* programs after page 2 */
    return 2 + (more > 0 ? (more + TILE_COUNT - 1) / TILE_COUNT : 0);
}

/* how many tiles page pg has */
static int tiles_on(int pg)
{
    if (pg == 0) return TILE_COUNT;
    if (pg == 1) return 1 + (tile_n < PAGE2_PROGS ? tile_n : PAGE2_PROGS);
    int left = tile_n - PAGE2_PROGS - (pg - 2) * TILE_COUNT;
    return left < 0 ? 0 : left > TILE_COUNT ? TILE_COUNT : left;
}

/* the k-th program with a tile (0 = the first); NULL = none */
static const Prog *tile_prog(int k)
{
    for (int i = 0; i < prog_n; i++)
        if (progs[i].tile && k-- == 0) return &progs[i];
    return NULL;
}

/* the program on page pg, tile i; NULL = none (page 1, or the App Store tile) */
static const Prog *prog_at(int pg, int i)
{
    if (pg == 0 || (pg == 1 && i == 0)) return NULL;
    return tile_prog(pg == 1 ? i - 1 : PAGE2_PROGS + (pg - 2) * TILE_COUNT + i);
}

/* page 1, tile i: its name and its icon */
static const char *grid_name(int i) { return grid[i] == TILE_RETRO ? RETRO_NAME : names[grid[i]]; }
static int grid_icon(int i) { return grid[i] == TILE_RETRO ? ICON_GAME : home_app_icon(grid[i]); }
static const char *grid_key(int i) { return grid[i] == TILE_RETRO ? "retro-games" : home_app_pack_key(grid[i]); }

/* tile i's icon picture on the page shown (tests): the image's source, NULL = none */
const void *home_tile_icon_src(int i)
{
    if (i < 0 || i >= TILE_COUNT || !tiles[i]) return NULL;
    return lv_img_get_src(lv_obj_get_child(tiles[i], 0));
}

/* (page 1's names and the App Store tile in the language in use; a program's name stays as it is) */
const char *home_tile_name(int i)
{
    if (i < 0 || i >= tiles_on(page)) return NULL;
    if (page == 0) return tr(grid_name(i));
    if (page == 1 && i == 0) return tr(names[APP_APPSTORE]);
    const Prog *p = prog_at(page, i);
    return p ? p->name : NULL;
}

static void tile_clicked(lv_event_t *e);

/* one tile at place i of the grid: an icon with a name under it. The icon is the
 * pack's picture for key (then bigger: 72 px), or else the line icon icon_id. With
 * the Glossy pack the tile has no box of its own (the pictures are boxes already):
 * only the selected one is drawn. */
static lv_obj_t *make_tile(int i, int icon_id, const char *key, const char *fallback_key, const char *text)
{
    int top = BAR_H + GAP, bottom = 480 - HINT_H - DOTS_H;
    int tw = (640 - GAP * (COLS + 1)) / COLS;
    int th = (bottom - top - GAP * (ROWS - 1)) / ROWS;
    int col = i % COLS, row = i / COLS;
    if (i18n_rtl()) col = COLS - 1 - col;  /* Arabic: mirrored, the first tile at the top right */
    const lv_img_dsc_t *pic = iconpack_get2(key, fallback_key, 72);
    lv_obj_t *t = th_box(home_scr, TS_TILE);
    th_add_to(t, TS_TILE_SEL, LV_STATE_CHECKED);
    if (pic && iconpack_current() == ICONPACK_GLOSSY) {
        lv_obj_set_style_bg_opa(t, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_opa(t, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, LV_STATE_CHECKED);
        lv_obj_set_style_border_opa(t, LV_OPA_COVER, LV_STATE_CHECKED);
    }
    lv_obj_set_pos(t, GAP + col * (tw + GAP), top + row * (th + GAP));
    lv_obj_set_size(t, tw, th);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(t, tile_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_t *icon = lv_img_create(t);
    iconpack_show(icon, pic, icon_id, 48);
    lv_obj_align(icon, LV_ALIGN_CENTER, 0, pic ? -12 : -14);
    lv_obj_t *nm = th_label(t, "", TS_TEXT);
    if (page > 0) {                       /* a program's name can be long: one line, "..." at the end */
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_set_size(nm, tw - 8, lv_font_get_line_height(lv_obj_get_style_text_font(nm, 0)));
        lv_obj_set_style_text_align(nm, LV_TEXT_ALIGN_CENTER, 0);
    }
    i18n_label(nm, text);                 /* (an Arabic name: joined, right to left) */
    lv_obj_align(nm, LV_ALIGN_CENTER, 0, pic ? 40 : 30);
    /* Retro Games not installed yet: a small download sign on its icon, so A
     * opening the App Store (to install it) is no surprise */
    if (page == 0 && grid[i] == TILE_RETRO && !nzapps_games_app(NULL)) {
        lv_obj_t *b = th_box(t, TS_BTN_ACCENT);
        lv_obj_set_size(b, 26, 26);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, lv_obj_get_style_bg_color(t, 0), 0);   /* (a ring in the tile's colour) */
        lv_obj_t *s = lv_label_create(b);
        lv_label_set_text(s, LV_SYMBOL_DOWNLOAD);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_12, 0);
        lv_obj_center(s);
        lv_obj_align_to(b, icon, LV_ALIGN_TOP_RIGHT, 9, -7);
    }
    return t;
}

/* 1 = tile i on the page shown has the "not installed yet" sign (tests) */
int home_tile_badge(int i)
{
    return i >= 0 && i < TILE_COUNT && tiles[i] && lv_obj_get_child_cnt(tiles[i]) > 2;
}

/* the dots: one per page in the accent colour; the page shown is lit, the
 * others are faint (the same colour, mostly see-through: right in every theme) */
static void show_dots(void)
{
    lv_obj_clean(dots);
    /* Arabic: mirrored like the tiles, page 1's dot on the right */
    lv_obj_set_flex_flow(dots, i18n_rtl() ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
    for (int p = 0; p < home_page_count(); p++) {
        lv_obj_t *d = th_box(dots, TS_BTN_ACCENT);
        lv_obj_set_size(d, DOT, DOT);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, LV_STATE_CHECKED);
        if (p == page) lv_obj_add_state(d, LV_STATE_CHECKED);
    }
}

void home_dots(int *count, int *lit)
{
    *count = dots ? (int)lv_obj_get_child_cnt(dots) : 0;
    *lit = -1;
    for (int i = 0; i < *count; i++)
        if (lv_obj_has_state(lv_obj_get_child(dots, i), LV_STATE_CHECKED)) *lit = i;
}

/* Show page pg with tile sel selected (or its last tile, if sel is past it). */
static void show_page(int pg, int sel)
{
    for (int i = 0; i < TILE_COUNT; i++)                   /* the old page's tiles go */
        if (tiles[i]) { lv_obj_del(tiles[i]); tiles[i] = NULL; }
    page = pg;
    int n = tiles_on(pg);
    for (int i = 0; i < n; i++) {
        if (pg == 0)
            tiles[i] = make_tile(i, grid_icon(i), grid_key(i), NULL, tr(grid_name(i)));
        else if (pg == 1 && i == 0)
            tiles[i] = make_tile(i, ICON_STORE, "appstore", NULL, tr(names[APP_APPSTORE]));
        else {
            const Prog *p = prog_at(pg, i);
            char key[112];
            snprintf(key, sizeof key, "prog-%s", p ? p->name : "");
            tiles[i] = make_tile(i, p ? category_icon(p->category) : ICON_FILE, p ? key : NULL,
                                 p ? home_category_key(p->category) : NULL, !p ? "?" : p->label[0] ? p->label : p->name);
        }
    }
    selected = sel < 0 ? 0 : sel >= n ? n - 1 : sel;
    lv_obj_add_state(tiles[selected], LV_STATE_CHECKED);
    drawn_pack = iconpack_current();
    if (pg == 0) drawn_retro = nzapps_games_app(NULL);
    show_dots();
}

/* Move the selection frame to tile i (on the page shown). */
static void select_tile(int i)
{
    if (tiles[selected]) lv_obj_clear_state(tiles[selected], LV_STATE_CHECKED);
    selected = i;
    lv_obj_add_state(tiles[selected], LV_STATE_CHECKED);
}

/* ------------------------------------------------------- reading home.txt */

/* the program called `name` in what was read last time; NULL = new */
static const Prog *find_prog(const char *name)
{
    for (int i = 0; i < prog_n; i++) if (!strcmp(progs[i].name, name)) return &progs[i];
    return NULL;
}

/* Look up the n programs in p that weren't looked up yet in the store's list. */
static void look_up(Prog *p, int n)
{
    int borrowed = as_count() > 0;             /* the App Store has the list open: use it, leave it */
    if (!borrowed && as_load() < 0) return;    /* no list (or a damaged one): no tiles for them yet */
    for (int i = 0; i < n; i++) {
        if (p[i].looked_up) continue;
        p[i].looked_up = 1;
        const AsEntry *e = as_get(as_find(p[i].name));
        /* no tile for a name the list doesn't know (or no longer has), a library,
         * a part of a Deck app (MPlayer), or a command too long to keep */
        if (!e || e->old || e->is_lib || e->deck_part || strlen(e->command) >= sizeof p[i].command) continue;
        if (!strcmp(e->name, RETRO_APP)) continue;   /* Retro Games: its tile is on page 1 */
        snprintf(p[i].command, sizeof p[i].command, "%s", e->command);
        snprintf(p[i].keys, sizeof p[i].keys, "%s", e->keys);
        p[i].category = e->category;
        p[i].nzapp = e->nzapp;
        NzAppInfo info;
        if (e->nzapp && nzapps_read(e->name, &info) == 0 && info.title[0])   /* (the Games tile says "Games") */
            snprintf(p[i].label, sizeof p[i].label, "%s", info.title);
        p[i].tile = 1;
    }
    if (!borrowed) as_free();                  /* the list's memory goes back */
}

/* Read home.txt again (appstore.c drops programs no longer installed).
 * Returns 1 if the tiles changed. */
static int read_tiles(void)
{
    int n = as_home_load();
    Prog *fresh = calloc(n > 0 ? n : 1, sizeof *fresh);
    if (!fresh) return 0;                      /* no memory: keep what is shown */
    int missing = 0;
    for (int i = 0; i < n; i++) {
        const char *name = as_home_name(i);
        const Prog *old = find_prog(name);
        if (old) fresh[i] = *old;              /* seen before: its details are here already */
        else snprintf(fresh[i].name, sizeof fresh[i].name, "%s", name);
        if (!fresh[i].looked_up) missing = 1;
    }
    if (missing) look_up(fresh, n);
    /* the same as before? then nothing changes */
    int same = n == prog_n;
    for (int i = 0; same && i < n; i++)
        same = !strcmp(fresh[i].name, progs[i].name) && fresh[i].tile == progs[i].tile &&
               fresh[i].looked_up == progs[i].looked_up;
    if (same) { free(fresh); return 0; }
    free(progs);
    progs = fresh;
    prog_n = n;
    tile_n = 0;
    for (int i = 0; i < n; i++) tile_n += progs[i].tile;
    return 1;
}

/* draw the page shown again after the tiles changed (a page that has gone
 * takes Home to the last page) */
static void redraw(void)
{
    int last = home_page_count() - 1;
    if (page == 0) show_dots();                /* page 1 never changes: only the dots */
    else show_page(page > last ? last : page, selected);
}

/* The App Store installed, removed, hid or showed a program: read home.txt
 * again and redraw if the tiles changed. */
void home_refresh(void)
{
    if (home_scr && read_tiles()) redraw();    /* (the same tiles: nothing to redraw) */
}

/* Home is on screen again (back from an app, or from desktop mode). A program
 * page is drawn again even if its tiles are the same: the theme may have
 * changed meanwhile (Settings), and a program's name is cut to one line of
 * the theme's font. */
static void home_shown(lv_event_t *e)
{
    (void)e;
    if (!home_scr) return;
    int changed = read_tiles();
    if (drawn_pack != iconpack_current() ||                /* another icon pack: page 1 too */
        (page == 0 && drawn_retro != nzapps_games_app(NULL))) {   /* (Retro Games installed / removed) */
        int last = home_page_count() - 1;
        show_page(page > last ? last : page, selected);
    } else if (changed || page > 0) redraw();
}

/* ------------------------------------------------------------- status bar */

static int charging;                /* the charger is plugged in */
void home_set_charging(int on) { charging = on; }

/* How the battery is shown: 1 = bars only (the battery sign, like the stock system),
 * 0 = bars + percent. Settings > Appearance > Battery: "auto" (the default), "percent"
 * or "bars"; auto follows console.conf battery_display ("bars" on a console without a
 * fuel gauge, whose percent jumps around), else percent. */
int home_battery_bars(void)
{
    const char *s = settings_get("battery_display", "auto");
    if (!strcmp(s, "percent")) return 0;
    if (!strcmp(s, "bars")) return 1;
    return !strcmp(console_conf_get("battery_display", "percent"), "bars");
}

/* The battery sign's level: 4 = full, 3, 2, 1, 0 = empty. */
int home_battery_level(int battery_percent)
{
    return battery_percent > 80 ? 4 : battery_percent > 55 ? 3 : battery_percent > 30 ? 2 : battery_percent > 10 ? 1 : 0;
}

/* "<battery sign> 48%" (+ a lightning sign while charging), or the sign alone when the
 * battery is shown as bars; "" when unknown. The desktop's tray uses it as it is. */
void home_battery_text(char *out, size_t n, int battery_percent, int is_charging)
{
    /* battery symbol: empty / 1 quarter / half / 3 quarters / full */
    static const char *const signs[] = { LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2,
                                         LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL };
    if (battery_percent < 0) { out[0] = 0; return; }
    const char *bat = signs[home_battery_level(battery_percent)];
    if (home_battery_bars()) snprintf(out, n, "%s%s", is_charging ? LV_SYMBOL_CHARGE " " : "", bat);
    else snprintf(out, n, "%s%s %d%%", is_charging ? LV_SYMBOL_CHARGE " " : "", bat, battery_percent);
}

/* The Home bar draws the battery as a picture (set_battery_icon) and keeps only the number as
 * text: "48%" (+ a lightning sign while charging), "" in bars mode or when unknown. */
static void battery_number_text(char *out, size_t n, int battery_percent, int is_charging)
{
    if (battery_percent < 0 || home_battery_bars()) { out[0] = 0; return; }
    snprintf(out, n, "%s%d%%", is_charging ? LV_SYMBOL_CHARGE " " : "", battery_percent);
}

#define BATT_W 26
#define BATT_H 14

static lv_obj_t *plain_box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static void make_battery_icon(lv_obj_t *bar)
{
    batt_icon = plain_box(bar, BATT_W + 3, BATT_H);
    lv_obj_t *body = plain_box(batt_icon, BATT_W, BATT_H);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_radius(body, 3, 0);
    lv_obj_t *nub = plain_box(batt_icon, 3, BATT_H - 8);
    lv_obj_set_pos(nub, BATT_W, 4);
    lv_obj_set_style_bg_opa(nub, LV_OPA_COVER, 0);
    for (int i = 0; i < 4; i++) {
        batt_fill[i] = plain_box(batt_icon, 4, BATT_H - 8);
        lv_obj_set_pos(batt_fill[i], 4 + i * 5, 4);
        lv_obj_set_style_bg_opa(batt_fill[i], LV_OPA_COVER, 0);
    }
    batt_pct = th_label(bar, "", TS_TEXT);
    lv_obj_add_flag(batt_icon, LV_OBJ_FLAG_HIDDEN);
}

/* frame, nub and fill in one colour: the text colour; green while charging, red when nearly empty */
static void set_battery_icon(int battery_percent, int is_charging)
{
    if (!batt_icon) return;
    if (battery_percent < 0) { lv_obj_add_flag(batt_icon, LV_OBJ_FLAG_HIDDEN); return; }
    lv_color_t c = is_charging ? th_color(0x3ddc84) : battery_percent <= 15 ? th_color(0xff5252)
                                                      : lv_obj_get_style_text_color(bar_clock, LV_PART_MAIN);
    lv_obj_set_style_border_color(lv_obj_get_child(batt_icon, 0), c, 0);
    lv_obj_set_style_bg_color(lv_obj_get_child(batt_icon, 1), c, 0);
    int bars = home_battery_bars(), n = home_battery_level(battery_percent);
    for (int i = 0; i < 4; i++) {
        lv_obj_set_style_bg_color(batt_fill[i], c, 0);
        if (bars) { lv_obj_set_width(batt_fill[i], 4); lv_obj_set_x(batt_fill[i], 4 + i * 5); }
        if (bars ? i < n : i == 0) lv_obj_clear_flag(batt_fill[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(batt_fill[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (!bars) {                                       /* percent mode: one bar, as long as the charge */
        int w = (BATT_W - 8) * battery_percent / 100;
        lv_obj_set_width(batt_fill[0], w < 1 && battery_percent > 0 ? 1 : w);
        lv_obj_set_x(batt_fill[0], 4);
        if (w < 1 && battery_percent == 0) lv_obj_add_flag(batt_fill[0], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(batt_icon, LV_OBJ_FLAG_HIDDEN);
}

/* ---- the bar's layout (Settings > Top bar) ----
 * The items sit in a row at the end of the bar, in the order topbar_order() gives: the first
 * one at the very end. The name "NZEUS Deck" is at the start, in the middle, at the end (then
 * the items sit beside it) or hidden. Arabic mirrors everything. Every item has one or two
 * objects (the battery: the picture and the number). */
#define BAR_EDGE 14             /* from the end of the bar to the first item (and the name) */
#define BAR_GAP 14              /* between two items */
#define BAR_PART_GAP 6          /* inside the battery: the picture and its number */

static int item_visible(int item)
{
    if (V->preview)         /* Settings > Top bar: every item that is switched on, as if it were there */
        switch (item) {
        case TB_CLOCK: return 1;
        case TB_NETWORK: return topbar_network() != TB_NET_OFF;
        case TB_USB: return topbar_usb();
        case TB_BATTERY: return 1;
        case TB_TURBO: return topbar_turbo() != TB_TURBO_OFF && hw_turbo_supported();
        }
    switch (item) {
    case TB_CLOCK: return 1;
    case TB_NETWORK: return topbar_network() == TB_NET_ALWAYS || (topbar_network() == TB_NET_CONNECTED && shown.wifi);
    case TB_USB: return topbar_usb() && shown.usb;
    case TB_BATTERY: return shown.battery >= 0;
    case TB_TURBO: return turbo_state >= 0 && topbar_turbo() != TB_TURBO_OFF;
    }
    return 0;
}

/* the objects of an item, the one nearest the end of the bar first */
static int item_objs(int item, lv_obj_t *out[2])
{
    switch (item) {
    case TB_CLOCK: out[0] = bar_clock; return 1;
    case TB_NETWORK: out[0] = bar_net; return 1;
    case TB_USB: out[0] = bar_usb; return 1;
    case TB_TURBO: out[0] = bar_rocket; return 1;
    case TB_BATTERY:
        out[0] = batt_pct; out[1] = batt_icon;
        return batt_pct && lv_label_get_text(batt_pct)[0] ? 2 : 1;      /* (bars mode: the picture alone) */
    }
    return 0;
}

/* The rocket picture has transparent edges (the drawn part is 13 of its 20 pixels, 4 on the left and 3 on the
 * right); the text and the other signs fill their boxes. */
static void bearings(lv_obj_t *o, int *left, int *right)
{
    *left = *right = 0;
    if (o == bar_rocket) { *left = 4; *right = 3; }
}

static void place_end(lv_obj_t *o, int off, int rtl)
{
    lv_obj_align(o, rtl ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, rtl ? off : -off, 0);
}

static void layout_bar(void)
{
    if (!bar_clock || !bar_name) return;
    int rtl = i18n_rtl(), title = topbar_title(), order[TB_ITEMS], off = BAR_EDGE;
    int name_at_end = (title == TB_TITLE_RIGHT) != (rtl != 0);       /* the name on the physical right? */

    lv_obj_update_layout(bar_name);
    if (title == TB_TITLE_OFF) lv_obj_add_flag(bar_name, LV_OBJ_FLAG_HIDDEN);
    else {
        lv_obj_clear_flag(bar_name, LV_OBJ_FLAG_HIDDEN);
        if (title == TB_TITLE_CENTER) lv_obj_align(bar_name, LV_ALIGN_CENTER, 0, 0);
        else lv_obj_align(bar_name, name_at_end ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, name_at_end ? -BAR_EDGE : BAR_EDGE, 0);
    }
    /* "CLAUDE" next to the name (towards the middle of the bar) */
    if (!bar_badge) ;
    else if (title == TB_TITLE_OFF) lv_obj_align(bar_badge, name_at_end ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, name_at_end ? -BAR_EDGE : BAR_EDGE, 0);
    else lv_obj_align_to(bar_badge, bar_name, name_at_end ? LV_ALIGN_OUT_LEFT_MID : LV_ALIGN_OUT_RIGHT_MID, name_at_end ? -BAR_GAP : BAR_GAP, 0);
    /* the items start beside the name when it is at the same end of the bar (RTL: the end is the left) */
    int items_at_end_physical_right = !rtl;
    if (title != TB_TITLE_OFF && title != TB_TITLE_CENTER && name_at_end == items_at_end_physical_right)
        off += lv_obj_get_width(bar_name) + BAR_GAP * 2;
    topbar_order(order);
    for (int i = 0; i < TB_ITEMS; i++) {
        lv_obj_t *o[2];
        int n = item_objs(order[i], o);
        if (!item_visible(order[i])) {
            for (int k = 0; k < n; k++) lv_obj_add_flag(o[k], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        for (int k = 0; k < n; k++) {
            int bl, br;                             /* the empty edges of the picture: the gaps count from what is seen */
            lv_obj_clear_flag(o[k], LV_OBJ_FLAG_HIDDEN);
            lv_obj_update_layout(o[k]);
            bearings(o[k], &bl, &br);
            place_end(o[k], off - (rtl ? bl : br), rtl);
            off += lv_obj_get_width(o[k]) - bl - br + (k + 1 < n ? BAR_PART_GAP : BAR_GAP);
        }
    }
    if (batt_pct && lv_label_get_text(batt_pct)[0] == 0) lv_obj_add_flag(batt_pct, LV_OBJ_FLAG_HIDDEN);
    if (batt_icon && shown.battery < 0) lv_obj_add_flag(batt_icon, LV_OBJ_FLAG_HIDDEN);
}

/* green = ready, red = needs a restart (the same on every theme: a status, not decoration);
 * "static" in Settings > Top bar: the theme's text colour whatever the state */
lv_color_t home_turbo_color(int state)
{
    if (topbar_turbo() == TB_TURBO_STATIC) return th_color(theme()->text);
    return th_color(state > 0 ? 0x3ddc84 : 0xff5252);
}

/* the rocket's state: the real one; in the Settings copy, green when this console is not in Turbo now */
static int rocket_state(void) { return V->preview && turbo_state < 0 ? 1 : turbo_state; }

static void apply_turbo(void)
{
    if (!bar_rocket) return;
    lv_obj_set_style_img_recolor(bar_rocket, home_turbo_color(rocket_state()), 0);
    lv_obj_set_style_img_recolor_opa(bar_rocket, LV_OPA_COVER, 0);
}

int home_turbo_state(void) { return turbo_state; }
lv_obj_t *home_turbo_obj(void) { return bars[0].rocket; }

/* Everything one bar shows, from the saved settings and what was last reported */
static void apply_one(void)
{
    char text[48], date[24], batt[32];
    int level = V->preview && shown.battery < 0 ? 100 : shown.battery;
    if (!bar_clock) return;
    topbar_format_date(date, sizeof date, hw_now());
    snprintf(text, sizeof text, "%s%s%s", date, date[0] ? "  " : "", shown.clock);
    lv_label_set_text(bar_clock, text);
    lv_label_set_text(bar_net, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_opa(bar_net, shown.wifi || V->preview ? LV_OPA_COVER : LV_OPA_40, 0);   /* ("always": dim when not connected) */
    lv_label_set_text(bar_usb, LV_SYMBOL_USB);
    battery_number_text(batt, sizeof batt, level, charging);
    if (batt_pct) lv_label_set_text(batt_pct, batt);
    set_battery_icon(level, charging);
    apply_turbo();
    layout_bar();
}

/* Home's bar, and the one in Settings while it is open */
static void apply_bar(void)
{
    for (int k = 0; k < 2; k++) {
        V = &bars[k];
        apply_one();
    }
    V = &bars[0];
}

void home_set_turbo(int state)
{
    turbo_state = state;
    apply_bar();
}

void home_set_status(const char *clock, int battery_percent, int wifi_on)
{
    snprintf(shown.clock, sizeof shown.clock, "%s", clock);
    shown.battery = battery_percent;
    shown.wifi = wifi_on;
    apply_bar();
}
void home_set_usb(int connected) { if (connected != shown.usb) { shown.usb = connected; apply_bar(); } }
void home_topbar_refresh(void) { apply_bar(); }
/* (tests) where an item is on the bar: its left edge in pixels, -1 when it is not shown */
int home_topbar_x(int item)
{
    lv_obj_t *o[2];
    int n = item_objs(item, o), left = -1;
    if (!bar_clock || !item_visible(item)) return -1;
    lv_obj_update_layout(bar_clock);
    for (int k = 0; k < n; k++) {
        int x = lv_obj_get_x(o[k]);
        if (left < 0 || x < left) left = x;
    }
    return left;
}
int home_topbar_right(int item)                  /* (tests) an item's right edge, -1 = not shown */
{
    lv_obj_t *o[2];
    int n = item_objs(item, o), right = -1;
    if (!bar_clock || !item_visible(item)) return -1;
    lv_obj_update_layout(bar_clock);
    for (int k = 0; k < n; k++) {
        int r = lv_obj_get_x(o[k]) + lv_obj_get_width(o[k]);
        if (r > right) right = r;
    }
    return right;
}
/* (tests) the copy of the bar in Settings > Top bar: its name's left edge (-1 = no copy / hidden), an item's left edge */
int home_preview_title_x(void)
{
    int x = -1;
    if (!bars[1].name || lv_obj_has_flag(bars[1].name, LV_OBJ_FLAG_HIDDEN)) return -1;
    lv_obj_update_layout(bars[1].name);
    x = lv_obj_get_x(bars[1].name);
    return x;
}
int home_preview_x(int item)
{
    int x;
    if (!bars[1].clock) return -1;
    V = &bars[1];
    x = home_topbar_x(item);
    V = &bars[0];
    return x;
}
int home_preview_right(int item)
{
    int r;
    if (!bars[1].clock) return -1;
    V = &bars[1];
    r = home_topbar_right(item);
    V = &bars[0];
    return r;
}
const char *home_preview_clock(void) { return bars[1].clock ? lv_label_get_text(bars[1].clock) : ""; }
int home_title_x(void)
{
    if (!bar_name || lv_obj_has_flag(bar_name, LV_OBJ_FLAG_HIDDEN)) return -1;
    lv_obj_update_layout(bar_name);
    return lv_obj_get_x(bar_name);
}
int home_title_width(void) { return bar_name ? lv_obj_get_width(bar_name) : 0; }
int home_net_dimmed(void) { return bar_net && lv_obj_get_style_text_opa(bar_net, 0) < LV_OPA_COVER; }
/* (tests) the battery picture: shown?, how many of its bars are lit, and the number next to it */
int home_battery_icon_shown(void) { return batt_icon && !lv_obj_has_flag(batt_icon, LV_OBJ_FLAG_HIDDEN); }
int home_battery_icon_bars(void)
{
    int n = 0;
    for (int i = 0; i < 4; i++) if (batt_fill[i] && !lv_obj_has_flag(batt_fill[i], LV_OBJ_FLAG_HIDDEN)) n++;
    return n;
}
const char *home_battery_number(void) { return batt_pct ? lv_label_get_text(batt_pct) : ""; }
const char *home_status_text(void) { return bar_clock ? lv_label_get_text(bar_clock) : ""; }

void home_set_badge(const char *text)
{
    if (!bar_badge) return;
    if (text) { lv_label_set_text(bar_badge, text); lv_obj_clear_flag(bar_badge, LV_OBJ_FLAG_HIDDEN); }
    else lv_obj_add_flag(bar_badge, LV_OBJ_FLAG_HIDDEN);
}

const char *home_badge_text(void)                    /* the badge's text, "" when hidden (tests) */
{
    return bar_badge && !lv_obj_has_flag(bar_badge, LV_OBJ_FLAG_HIDDEN) ? lv_label_get_text(bar_badge) : "";
}

/* the hint bar's row: which buttons do what (in the language in use) */
static void show_hints(void)
{
    static const char *const hints[] = { "D-pad", "Move", "A", "Open", "Y", "Tools", "START", "Settings", "SELECT", "Desktop" };
    lv_obj_clean(hint_bar);
    lv_obj_t *h = nz_hints(hint_bar, hints, 5);
    lv_obj_center(h);
}
lv_obj_t *home_hint_row(void) { return hint_bar ? lv_obj_get_child(hint_bar, 0) : NULL; }   /* (tests) */
lv_obj_t *home_tile_obj(int i) { return i >= 0 && i < TILE_COUNT ? tiles[i] : NULL; }      /* (tests) */

/* the parts of a bar made in BAR (Home's own, or the copy in Settings) */
static void build_bar(BarView *v, lv_obj_t *bar, int preview)
{
    memset(v, 0, sizeof *v);
    V = v;
    v->preview = preview;
    bar_name = th_label(bar, "NZEUS Deck", TS_TITLE);
    bar_clock = th_label(bar, "", TS_TEXT);
    bar_net = th_label(bar, "", TS_TEXT);
    bar_usb = th_label(bar, "", TS_TEXT);
    make_battery_icon(bar);
    bar_rocket = lv_img_create(bar);                          /* (Turbo mode; shown by home_set_turbo) */
    lv_img_set_src(bar_rocket, icon_get(ICON_ROCKET, 20));
    lv_obj_add_flag(bar_rocket, LV_OBJ_FLAG_HIDDEN);
    if (!preview) {
        bar_badge = th_label(bar, "", TS_KEYCAP);
        th_add(bar_badge, TS_BTN_ACCENT);
        lv_obj_add_flag(bar_badge, LV_OBJ_FLAG_HIDDEN);
    }
    V = &bars[0];
}

/* Settings > Top bar: a copy of the bar inside PARENT that follows the settings as they are changed.
 * home_bar_preview_forget() before the objects are deleted. */
lv_obj_t *home_bar_preview(lv_obj_t *parent)
{
    lv_obj_t *bar = th_box(parent, TS_BAR);
    lv_obj_set_size(bar, LV_PCT(100), BAR_H);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    build_bar(&bars[1], bar, 1);
    lv_obj_update_layout(bar);
    apply_bar();
    return bar;
}
void home_bar_preview_forget(void) { memset(&bars[1], 0, sizeof bars[1]); }

/* the status bar's three parts: "NZEUS Deck" on the left, Wi-Fi, battery and
 * clock on the right. Arabic: mirrored (the name on the right) */
static void place_status_bar(void)
{
    layout_bar();
}

/* The language changed (or, in Arabic, the theme): the tiles' names and the hints
 * again, and the tiles and the status bar on their sides (mirrored in Arabic) */
static void words_changed(void)
{
    if (!home_scr) return;
    place_status_bar();
    show_page(page, selected);
    show_hints();
}

/* ------------------------------------------------------------ opening tiles */

static void open_tools(void);

/* the Retro Games tile: the app once it is installed, else its App Store page */
static void open_retro(void)
{
    NzAppInfo info;
    if (nzapps_games_app(&info)) nzapps_open(info.name);
    else app_appstore_open_program(RETRO_APP);
}

/* open what tile i of the page shown stands for */
static void open_tile(int i)
{
    if (page == 0) {
        if (grid[i] == TILE_RETRO) open_retro();
        else ui_open_app(grid[i]);
        return;
    }
    if (page == 1 && i == 0) { ui_open_app(APP_APPSTORE); return; }
    const Prog *p = prog_at(page, i);
    if (!p) return;
    /* (copies: opening may close another program, and Home may read home.txt again meanwhile) */
    char command[sizeof p->command], keys[sizeof p->keys];
    snprintf(command, sizeof command, "%s", p->command);
    snprintf(keys, sizeof keys, "%s", p->keys);
    if (p->nzapp) nzapps_open(command);                                  /* its games list, then full screen */
    else app_runprog_open_fit(command, keys, p->category == AS_CAT_GAMES);   /* games fit the screen */
}

static void tile_clicked(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    select_tile(i);
    open_tile(i);
}

void home_create(void)
{
    lv_obj_t *scr = lv_scr_act();
    home_scr = scr;
    th_add(scr, TS_SCREEN);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* status bar */
    lv_obj_t *bar = th_box(scr, TS_BAR);
    lv_obj_set_size(bar, 640, BAR_H);
    build_bar(&bars[0], bar, 0);
    apply_bar();                              /* (the screen may be built again: show what we know) */
    place_status_bar();                       /* (Arabic: mirrored) */
    home_set_turbo(turbo_state);              /* (the screen was built again: show the state we have) */

    /* the page dots, in the gap between the grid and the hint bar */
    dots = lv_obj_create(scr);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, LV_SIZE_CONTENT, DOT);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(dots, 8, 0);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -(HINT_H + (DOTS_H - DOT) / 2));   /* (in the middle of its band) */

    /* the tiles: page 1 first; the program tiles from home.txt (a fresh start
     * reads it again, so nothing from before is kept) */
    for (int i = 0; i < TILE_COUNT; i++) tiles[i] = NULL;
    free(progs);
    progs = NULL;
    prog_n = tile_n = 0;
    read_tiles();
    show_page(0, 0);

    /* hint bar */
    hint_bar = th_box(scr, TS_BAR);
    lv_obj_set_size(hint_bar, 640, HINT_H);
    lv_obj_set_pos(hint_bar, 0, 480 - HINT_H);
    show_hints();
    i18n_on_change(words_changed);

    /* each time Home is on screen again, home.txt is read again */
    lv_obj_remove_event_cb(scr, home_shown);
    lv_obj_add_event_cb(scr, home_shown, LV_EVENT_SCREEN_LOADED, NULL);
}

static void tools_chosen(int c, void *ctx)
{
    (void)ctx;
    if (c >= 0 && c < APP_ALL_COUNT - APP_COUNT) ui_open_app(APP_COUNT + c);
    else if (c == APP_ALL_COUNT - APP_COUNT) ui_screenshot();
}

/* the extra tools (the Y button) */
static void open_tools(void)
{
    static const char *const names_en[] = { "Task Manager", "Calculator", "Notes", "Clock", "Images", "WhatsApp", "Probe", "Dev toolbox", "Health", "Bluetooth scanner", "Update NZEUS Deck", "App Store", "Screenshot" };
    static const char *const keys[] = { "taskmanager", "calculator", "notes", "clock", "images", "whatsapp", "probe", "devtools", "health", "bluetooth", "update", "appstore", "screenshot" };
    const char *items[13];
    for (int i = 0; i < 13; i++) items[i] = tr(names_en[i]);    /* (in the language in use) */
    nz_menu_pics(tr("Tools"), items, keys, 13, tools_chosen, NULL);
}

/* The buttons held in the last frame (core.c -> ui_buttons, every frame).
 * A D-pad press while that direction was held already is a repeat (the button
 * kept down): repeats stop at the edge of the page, only a new press turns it. */
static unsigned held_keys;
void home_buttons(unsigned held) { held_keys = held; }

void home_key(int key)
{
    int col = selected % COLS, row = selected / COLS, n = tiles_on(page);
    int pages = home_page_count();
    int repeat = (held_keys >> key) & 1;           /* (only used for LEFT / RIGHT) */
    /* Arabic: the tiles and the pages are mirrored, so the directions swap
     * (LEFT goes to the next tile, the left shoulder L1 to the next page).
     * Not decided yet: to keep the English directions in Arabic too, delete
     * this one block (and the Home D-pad check in tests/fake_frontend.c). */
    if (i18n_rtl()) {
        if (key == NZ_KEY_LEFT) key = NZ_KEY_RIGHT;
        else if (key == NZ_KEY_RIGHT) key = NZ_KEY_LEFT;
        else if (key == NZ_KEY_L) key = NZ_KEY_R;
        else if (key == NZ_KEY_R) key = NZ_KEY_L;
    }
    switch (key) {
    case NZ_KEY_LEFT:
        if (col > 0) select_tile(selected - 1);
        else if (page > 0 && !repeat) show_page(page - 1, row * COLS + COLS - 1);   /* the page before: the row's last tile */
        break;
    case NZ_KEY_RIGHT:
        if (col < COLS - 1) { if (selected + 1 < n) select_tile(selected + 1); }
        else if (page + 1 < pages && !repeat) show_page(page + 1, row * COLS);     /* the next page: the row's first tile */
        break;                                                           /* (an empty row there: its last tile) */
    case NZ_KEY_UP:    if (row > 0) select_tile(selected - COLS); break;
    case NZ_KEY_DOWN:
        if (selected + COLS < n) select_tile(selected + COLS);
        else if ((row + 1) * COLS < n) select_tile(n - 1);              /* a shorter row below: its last tile */
        break;
    case NZ_KEY_L: if (page > 0) show_page(page - 1, selected); break;            /* a page back */
    case NZ_KEY_R: if (page + 1 < pages) show_page(page + 1, selected); break;    /* a page on */
    case NZ_KEY_A: open_tile(selected); break;
    case NZ_KEY_START:                                 /* Settings (its tile on page 1 selected) */
        if (page != 0) show_page(0, tile_of(APP_SETTINGS));
        else select_tile(tile_of(APP_SETTINGS));
        ui_open_app(APP_SETTINGS);
        break;
    case NZ_KEY_Y: open_tools(); break;                /* the extra tools (also the Tools tile) */
    default: break;
    }
}
