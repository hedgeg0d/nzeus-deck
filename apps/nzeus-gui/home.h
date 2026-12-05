#ifndef NZEUS_HOME_H
#define NZEUS_HOME_H
#include "lvgl.h"
#include <stddef.h>

/* Private environment query shared by the modern frontend and core. */
#define NZ_ENV_GET_POWER 0x4e5a0001u

/* Buttons, after the console's raw button bits are mapped. */
enum {
    NZ_KEY_UP, NZ_KEY_DOWN, NZ_KEY_LEFT, NZ_KEY_RIGHT,
    NZ_KEY_A, NZ_KEY_B, NZ_KEY_X, NZ_KEY_Y,
    NZ_KEY_L, NZ_KEY_R, NZ_KEY_START, NZ_KEY_SELECT,
    NZ_KEY_COUNT
};

/* The apps on the home screen, in screen order (left to right, top to bottom). */
enum {
    APP_TERMINAL, APP_FILES, APP_EDITOR, APP_PYTHON,
    APP_CAR, APP_WEB, APP_ELECTRONICS, APP_ARDUINO,
    APP_CLAUDE, APP_MEDIA, APP_WIFI, APP_SETTINGS,
    APP_COUNT,
    /* the extra tools (desktop start menu; not on the home grid) */
    APP_TASKMGR = APP_COUNT, APP_CALCULATOR, APP_NOTES, APP_CLOCK, APP_IMAGES, APP_WHATSAPP,
    APP_PROBE, APP_DEVTOOLS, APP_HEALTH, APP_BTSCAN, APP_UPDATE, APP_APPSTORE,
    APP_ALL_COUNT,
    /* the program screen (app_runprog.c): the App Store and Home tiles open it with
     * a program, so it is in no menu or list (it comes after APP_ALL_COUNT) */
    APP_RUNPROG = APP_ALL_COUNT
};

/* Called when an app is opened. Return 1 if the app was started, 0 if it
 * isn't available yet (NZEUS then says "coming soon"). */
typedef int (*home_open_fn)(int app);

void home_create(void);                         /* build the home screen on the current screen */
void home_key(int key);                         /* one button press (handheld mode) */
void home_buttons(unsigned held);               /* the buttons held now, 1 bit per NZ_KEY_ (every frame) */
void home_set_status(const char *clock, int battery_percent, int wifi_on);
void home_set_charging(int on);
void home_battery_text(char *out, size_t n, int battery_percent, int is_charging);   /* (also the desktop) */
int home_battery_bars(void);                  /* 1 = the battery is shown as bars only (Settings > Appearance > Battery) */
int home_battery_level(int battery_percent);  /* the battery sign: 0 (empty) to 4 (full) */
const char *home_status_text(void);             /* the status bar's text (for tests) */
/* Turbo mode's rocket on the status bar: -1 = hidden (Normal mode), 1 = green (the second CPU
 * is ready), 0 = red (it does not answer: restart the console). */
void home_set_turbo(int state);
lv_color_t home_turbo_color(int state);          /* the rocket's colour for a state (shared with the desktop's tray) */
int home_turbo_state(void);                      /* (tests) */
lv_obj_t *home_turbo_obj(void);                  /* (tests) */
void home_set_badge(const char *text);           /* NULL hides it */
const char *home_badge_text(void);               /* its text, "" when hidden (tests) */
const char *home_app_name(int app);
int  home_selected(void);
int  home_app_icon(int app);                     /* ICON_* for an app (icons.h) */
void home_refresh(void);                         /* the App Store changed its Home tiles (home.txt) */
/* Home pages: page 1 = the 12 apps, page 2 = the App Store tile + programs, ... */
int  home_page(void);                            /* the page shown, 1 = the first (tests) */
int  home_page_count(void);                      /* how many pages there are (tests) */
const char *home_category_key(int category);    /* an App Store category's picture ("cat-games"), iconpack.h */
const char *home_app_pack_key(int app);          /* the app's picture in the icon packs (iconpack.h), NULL = none */
const void *home_tile_icon_src(int i);
int home_tile_badge(int i);                      /* 1 = tile i shows "not installed yet" (tests) */           /* tile i's icon picture (tests) */
const char *home_tile_name(int i);               /* tile i's name on the page shown, NULL = none (tests) */
struct _lv_obj_t *home_hint_row(void);           /* the hint bar's row of buttons + words (tests) */
struct _lv_obj_t *home_tile_obj(int i);          /* tile i of the page shown: its icon, then its name (tests) */
void home_dots(int *count, int *lit);            /* the page dots: how many, which one is lit (tests) */

void home_set_usb(int connected);             /* a PC is connected to the USB port (the bar's USB sign) */
void home_topbar_refresh(void);
lv_obj_t *home_bar_preview(lv_obj_t *parent);  /* Settings > Top bar: a copy of the bar that follows the settings */
void home_bar_preview_forget(void);           /* ... before its objects are deleted */               /* Settings > Top bar changed: lay the bar out again */
int home_topbar_x(int item);                  /* (tests) an item's left edge on the bar (TB_*), -1 = not shown */
int home_topbar_right(int item);              /* (tests) an item's right edge, -1 = not shown */
int home_preview_title_x(void);               /* (tests) Settings > Top bar's copy of the bar: the name's left edge */
int home_preview_x(int item);                 /* (tests) ... an item's left edge */
int home_preview_right(int item);             /* (tests) ... an item's right edge */
const char *home_preview_clock(void);         /* (tests) ... its clock text */
int home_title_x(void);                       /* (tests) the name's left edge, -1 = hidden */
int home_title_width(void);                   /* (tests) */
int home_net_dimmed(void);                    /* (tests) the Wi-Fi sign is dimmed (not connected, "always") */
int home_battery_icon_shown(void);            /* (tests) the Home bar's battery picture */
int home_battery_icon_bars(void);             /* (tests) how many of its 4 bars are lit */
const char *home_battery_number(void);        /* (tests) the number next to it ("48%", "" in bars mode) */

#endif
