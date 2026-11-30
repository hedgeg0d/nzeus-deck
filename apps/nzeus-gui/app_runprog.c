/* app_runprog.c - the program screen: a program from the App Store (or a
 * Home tile) full screen, on a pseudo-terminal, as on a PC's terminal.
 *
 * Handheld mode: the program gets the whole 640 x 480 screen, 80 x 24
 * letters (vtwidget.c), with no title bar. A short note over it says
 * "START: menu, close the program" for 3 s; the same kind of note later says
 * "Program ended (press {back})". (Desktop mode: the program is in a window.)
 *
 * Fit to screen (on from the start for games; START menu for any program):
 * many small games use only a corner of the 80 x 24 letters (2048: 28 x 16).
 * After the program has drawn for a moment, the part it uses is shown
 * bigger, in the middle of the screen, letters still sharp (vtw_set_zoom).
 * The part only grows (a later message further down makes the picture a
 * step smaller again), so the picture never jumps bigger while playing.
 *
 * Buttons (the same as the Deck's other full-screen terminal, so they feel the same):
 *   A Enter   B Esc   Y Ctrl+C   D-pad arrow keys   X on-screen keyboard
 *   L1 / R1   Page Up / Page Down
 *   START     menu: Send Ctrl+C, Close the program, Fit to screen / Normal size,
 *             Keyboard help
 * A program from the store's tested list can change A, B, X, Y, L1 and R1
 * (keys like "A=space Y=q"). A USB keyboard works fully.
 * Close the program: SIGTERM (please end), then SIGKILL (end now) if it is
 * still there after 3 s. When it has ended, B goes back to where it was opened. */
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include "lvgl.h"
#include "app_runprog.h"
#include "apps.h"
#include "home.h"
#include "icons.h"
#include "nzeus_tick.h"
#include "nzui.h"
#include "theme.h"
#include "ui.h"
#include "usbkbd.h"
#include "vtwidget.h"

#define MIN_COLS    80      /* a program always gets at least 80 x 20 letters */
#define MIN_ROWS    20
#define CMD_MAX     64
#define KILL_AFTER  3000    /* Close the program: ms from SIGTERM to SIGKILL */
#define GRACE_MS    250     /* the screen closed from outside: ms from SIGTERM to SIGKILL */
#define HINT_MS     3000    /* how long the "START: menu" note stays */
#define FIT_WAIT    700     /* Fit to screen: ms the program draws its first picture before it is measured */
#define FIT_EVERY   250     /* ... then measured again this often (ms) */

/* Where Debian puts games (not in the Deck's own PATH). NZ_GAMES_DIRS
 * changes this list (the PC tests use their own folder). */
#define GAMES_DIRS  "/usr/local/games:/usr/games"

/* What a button sends: a key for vtw_key (KB_* from usbkbd.h; KB_CHAR with
 * the letter in ch), with modifier bits, and its name for Keyboard help.
 * KEYBOARD = the on-screen keyboard instead of a key. */
#define KEYBOARD (-1)
typedef struct { int key, ch, mods; const char *name; } Send;

/* the buttons a program may change */
enum { BT_A, BT_B, BT_X, BT_Y, BT_L1, BT_R1, BT_COUNT };
static const char *const button_names[BT_COUNT] = { "A", "B", "X", "Y", "L1", "R1" };
static const Send defaults[BT_COUNT] = {
    { KB_ENTER, 0, 0, "Enter" }, { KB_ESC, 0, 0, "Esc" }, { KEYBOARD, 0, 0, "Type" },
    { KB_CHAR, 'c', VTW_MOD_CTRL, "Ctrl+C" }, { KB_PGUP, 0, 0, "Page up" }, { KB_PGDN, 0, 0, "Page down" },
};

static struct {
    lv_obj_t *note, *vt;
    Send map[BT_COUNT];             /* what each button sends for this program */
    char letter[BT_COUNT][2];       /* the name of a letter key ("q"), for Keyboard help */
    char command[CMD_MAX];
    char status[96];                /* the note's text ("" = no note shown) */
    uint32_t note_until;            /* when the note goes away (ms; 0 = it stays) */
    int cols, rows;
    int ended;                      /* the program has ended: only B (back) is left */
    int stopping;                   /* Close the program: SIGTERM sent ... */
    uint32_t stop_at;               /* ... at this time (ms) */
    int killed;                     /* SIGKILL sent too */
    int fit;                        /* Fit to screen is on */
    int box_cols, box_rows;         /* ... the part of the screen the program has used so far */
    int screen_w, screen_h;         /* the room for the program (pixels) */
    uint32_t started, fit_at;       /* when it started, when it was last measured (ms) */
} R;

/* what app_runprog_open asked for (create() reads it) */
static char next_command[CMD_MAX], next_keys[128];
static int next_fit;
static char title[CMD_MAX];         /* the window title (desktop mode): the program's name */

/* ---------- button changes ("A=space Y=q") ---------- */

/* a key's name -> what to send: space, enter, esc, tab, ctrl-c, or one
 * letter a..z (big or small letters). Returns 0 for a name it doesn't know. */
static int key_by_name(const char *name, Send *s, char letter[2])
{
    static const struct { const char *name; Send send; } named[] = {
        { "space", { KB_CHAR, ' ', 0, "Space" } }, { "enter", { KB_ENTER, 0, 0, "Enter" } },
        { "esc", { KB_ESC, 0, 0, "Esc" } }, { "tab", { KB_TAB, 0, 0, "Tab" } },
        { "ctrl-c", { KB_CHAR, 'c', VTW_MOD_CTRL, "Ctrl+C" } },
    };
    for (size_t i = 0; i < sizeof named / sizeof named[0]; i++)
        if (!strcasecmp(name, named[i].name)) { *s = named[i].send; return 1; }
    if (isalpha((unsigned char)name[0]) && !name[1]) {
        letter[0] = (char)tolower((unsigned char)name[0]);
        letter[1] = 0;
        s->key = KB_CHAR;
        s->ch = letter[0];
        s->mods = 0;
        s->name = letter;
        return 1;
    }
    return 0;
}

/* Apply "A=space Y=q": each word is BUTTON=KEY. Words it doesn't
 * understand are skipped (the other buttons keep their usual keys). */
static void apply_keys(const char *keys)
{
    char buf[128], *save = NULL;
    snprintf(buf, sizeof buf, "%s", keys);
    for (char *w = strtok_r(buf, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        char *eq = strchr(w, '=');
        if (!eq) continue;
        *eq = 0;
        for (int b = 0; b < BT_COUNT; b++)
            if (!strcasecmp(w, button_names[b])) { key_by_name(eq + 1, &R.map[b], R.letter[b]); break; }
    }
}

/* ---------- the note over the program ---------- */

/* show a short note; ms = how long (0 = until something replaces it) */
static void show_note(const char *text, int ms)
{
    nz_button_text(R.note, text);                    /* ({back}: the button Settings > Controls chose) */
    snprintf(R.status, sizeof R.status, "%s", lv_label_get_text(R.note));
    lv_obj_clear_flag(R.note, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(R.note);
    R.note_until = ms ? nzeus_tick_ms() + (uint32_t)ms : 0;
}

static void hide_note(void)
{
    R.status[0] = 0;
    lv_obj_add_flag(R.note, LV_OBJ_FLAG_HIDDEN);
    R.note_until = 0;
}

/* ---------- Fit to screen ---------- */

/* Show the used part (R.box_*) as big as it fits, in the middle; or, with
 * Fit to screen off or a program that uses (nearly) everything, the whole
 * screen at normal size. Returns 1 if it is shown bigger. */
static int apply_zoom(void)
{
    int zx = 1, zy2 = 2, was_zx, was_zy2, was_c, was_r, now_c, now_r;
    if (R.fit) vtw_fit_zoom(R.box_cols, R.box_rows, R.screen_w, R.screen_h, &zx, &zy2);
    vtw_get_zoom(R.vt, &was_zx, &was_zy2, &was_c, &was_r);
    vtw_set_zoom(R.vt, zx, zy2, R.box_cols, R.box_rows);
    vtw_get_zoom(R.vt, NULL, NULL, &now_c, &now_r);
    if (zx != was_zx || zy2 != was_zy2 || now_c != was_c || now_r != was_r) {   /* (only when it changed) */
        if (zx == 1 && zy2 == 2) lv_obj_align(R.vt, LV_ALIGN_TOP_MID, 0, 0);
        else lv_obj_center(R.vt);
    }
    return zx != 1 || zy2 != 2;
}

/* every frame (tick): measure the used part now and then, grow the box */
static void fit_check(void)
{
    uint32_t now = nzeus_tick_ms();
    if (!R.fit || !R.vt || R.ended) return;
    if (now - R.started < FIT_WAIT || now - R.fit_at < FIT_EVERY) return;
    R.fit_at = now;
    int c, r;
    vtw_used_area(R.vt, &c, &r);
    if (c > R.box_cols) R.box_cols = c;           /* the box only grows: the picture never jumps bigger */
    if (r > R.box_rows) R.box_rows = r;
    if (R.box_cols && R.box_rows) apply_zoom();
}

/* START > Fit to screen / Normal size */
static void toggle_fit(void)
{
    R.fit = !R.fit;
    if (!R.fit) { apply_zoom(); show_note("Normal size", 1500); return; }
    vtw_used_area(R.vt, &R.box_cols, &R.box_rows);   /* measured afresh, now */
    R.started = R.fit_at = nzeus_tick_ms() - FIT_WAIT;
    if (R.box_cols && R.box_rows && apply_zoom()) show_note("Fit to screen", 1500);
    else show_note("Fit to screen: the program already fills the screen", 2500);
}

/* ---------- the program ---------- */

/* Look for the program in a list of folders ("/usr/bin:/bin"), read in
 * place (a PATH can be very long). Returns 1 with its full path in out. */
static int find_in(const char *dirs, const char *name, char *out, size_t n)
{
    for (const char *p = dirs; p && *p; ) {
        const char *end = strchr(p, ':');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > 0 && len + strlen(name) + 2 <= n) {     /* (an empty or too long folder: skipped) */
            struct stat st;
            snprintf(out, n, "%.*s/%s", (int)len, p, name);
            if (stat(out, &st) == 0 && S_ISREG(st.st_mode) && access(out, X_OK) == 0) return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}

/* Where is the program? Each folder of PATH, then the games folders.
 * Returns 1 with its full path in out, 0 if it is nowhere. */
static int find_program(const char *name, char *out, size_t n)
{
    const char *path = getenv("PATH"), *games = getenv("NZ_GAMES_DIRS");
    return find_in(path ? path : "/usr/bin:/bin", name, out, n) || find_in(games ? games : GAMES_DIRS, name, out, n);
}

/* Close the program: ask it to end (SIGTERM); tick() ends it for good
 * (SIGKILL) if it is still there after KILL_AFTER ms. */
static void stop_program(void)
{
    if (!R.vt || R.ended || R.stopping) return;
    vtw_kill(R.vt, SIGTERM);
    R.stopping = 1;
    R.stop_at = nzeus_tick_ms();
    show_note("Closing the program...", 0);
}

/* X: a line typed on the on-screen keyboard goes to the program as keys */
static void typed(const char *text, void *ctx)
{
    (void)ctx;
    if (!text || !R.vt || R.ended) return;
    for (const char *c = text; *c; c++) vtw_key(R.vt, KB_CHAR, (unsigned char)*c, 0);
}

static void press(int b)
{
    const Send *s = &R.map[b];
    if (s->key == KEYBOARD) nz_prompt("Type to the program", "", typed, NULL);
    else vtw_key(R.vt, s->key, s->ch, s->mods);
}

/* START > Keyboard help: what each button does for this program */
static void show_help(void)
{
    static char text[400];
    const char *x = R.map[BT_X].key == KEYBOARD ? "type (on-screen keyboard)" : R.map[BT_X].name;
    snprintf(text, sizeof text,
             "Buttons for this program\n"
             "{accept} = %s     {back} = %s     Y = %s\n"
             "X = %s\n"
             "L1 = %s     R1 = %s\n"
             "D-pad = arrow keys\n"
             "START = this menu\n"
             "A USB keyboard works too.",
             R.map[BT_A].name, R.map[BT_B].name, R.map[BT_Y].name, x,
             R.map[BT_L1].name, R.map[BT_R1].name);
    static const char *const ok[] = { "OK" };
    nz_menu(text, ok, 1, NULL, NULL);
}

static void menu_chosen(int c, void *ctx)
{
    (void)ctx;
    if (!R.vt || R.ended) return;                    /* (it ended while the menu was open) */
    switch (c) {
    case 0: vtw_key(R.vt, KB_CHAR, 'c', VTW_MOD_CTRL); break;
    case 1: stop_program(); break;
    case 2: toggle_fit(); break;
    case 3: show_help(); break;
    default: break;
    }
}

static void open_menu(void)
{
    static const char *items[] = { "Send Ctrl+C", "Close the program", "", "Keyboard help" };
    items[2] = R.fit ? "Normal size" : "Fit to screen";
    nz_menu(R.command, items, 4, menu_chosen, NULL);
}

/* ---------- the app ---------- */

static void create(NzApp *a, lv_obj_t *root)
{
    (void)a;
    memset(&R, 0, sizeof R);
    memcpy(R.map, defaults, sizeof R.map);
    apply_keys(next_keys);
    snprintf(R.command, sizeof R.command, "%s", next_command);
    R.fit = next_fit;
    next_command[0] = next_keys[0] = 0;               /* (used once) */
    next_fit = 0;
    th_add(root, TS_TERM);

    /* the note: small text on the accent colour, at the bottom, over the program */
    R.note = th_label(root, "", TS_SMALL);
    th_add(R.note, TS_BTN_ACCENT);
    lv_obj_set_style_pad_hor(R.note, 10, 0);
    lv_obj_set_style_pad_ver(R.note, 4, 0);
    lv_obj_align(R.note, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_add_flag(R.note, LV_OBJ_FLAG_HIDDEN);

    /* the biggest screen in whole letters that fits (handheld: 640 x 480
     * pixels = 80 x 24); never under 80 x 20, as most programs need that
     * much (in a small window the rest is cut off) */
    lv_obj_update_layout(root);
    R.screen_w = lv_obj_get_content_width(root);
    R.screen_h = lv_obj_get_content_height(root);
    R.cols = R.screen_w / VTW_CELL_W;
    R.rows = R.screen_h / VTW_CELL_H;
    if (R.cols < MIN_COLS) R.cols = MIN_COLS;
    if (R.rows < MIN_ROWS) R.rows = MIN_ROWS;

    if (!R.command[0]) { show_note("No program to show (press {back})", 0); return; }
    char path[1200];
    if (!find_program(R.command, path, sizeof path)) {
        char msg[CMD_MAX + 40];
        snprintf(msg, sizeof msg, "Could not start %s (press {back})", R.command);
        show_note(msg, 0);
        return;
    }
    R.vt = vtw_create(root, R.cols, R.rows);
    if (!R.vt) { show_note("Not enough memory for the program (press {back})", 0); return; }
    lv_obj_align(R.vt, LV_ALIGN_TOP_MID, 0, 0);
    vtw_set_colors(R.vt, theme()->term_fg, theme()->term_bg);
    char *argv[] = { path, NULL };                    /* one program, by its full path: no shell needed */
    int pty = getenv("NZ_FORCE_PIPES") ? 0 : 1;       /* (tests: the pipe way, a system without PTYs) */
    if (vtw_spawn(R.vt, argv, pty) != 0) {
        char msg[CMD_MAX + 40];
        snprintf(msg, sizeof msg, "Could not start %s (press {back})", R.command);
        show_note(msg, 0);
        R.ended = 1;
        return;
    }
    if (!vtw_uses_pty(R.vt))                          /* no pseudo-terminal: it runs, but line by line */
        show_note("This Deck can't show full-screen programs (no pseudo-terminal)", 6000);
    else
        show_note("START: menu, close the program", HINT_MS);
    R.started = R.fit_at = nzeus_tick_ms();
}

/* every frame: the program's output to the screen, its end, the note */
static void tick(NzApp *a)
{
    (void)a;
    if (R.note_until && (int32_t)(nzeus_tick_ms() - R.note_until) >= 0) hide_note();
    if (!R.vt) return;
    vtw_poll(R.vt);                                   /* (after the end: the last of its output) */
    if (R.ended) return;
    fit_check();
    if (vtw_child_running(R.vt)) {
        if (R.stopping && !R.killed && nzeus_tick_ms() - R.stop_at >= KILL_AFTER) {
            vtw_kill(R.vt, SIGKILL);                  /* it didn't end when asked: end it now */
            R.killed = 1;
        }
        return;
    }
    R.ended = 1;
    if (vtw_child_exit_code(R.vt) == 127 && !R.stopping) {   /* 127: it could not be started */
        char msg[CMD_MAX + 40];
        snprintf(msg, sizeof msg, "Could not start %s (press {back})", R.command);
        show_note(msg, 0);
    } else {
        show_note("Program ended (press {back})", 0);
    }
}

static int key(NzApp *a, int k)
{
    (void)a;
    if (!R.vt || R.ended) return k != NZ_KEY_B;      /* B: back (ui.c closes the app); the rest: nothing */
    switch (k) {
    case NZ_KEY_A:     press(BT_A); return 1;
    case NZ_KEY_B:     press(BT_B); return 1;
    case NZ_KEY_X:     press(BT_X); return 1;
    case NZ_KEY_Y:     press(BT_Y); return 1;
    case NZ_KEY_L:     press(BT_L1); return 1;
    case NZ_KEY_R:     press(BT_R1); return 1;
    case NZ_KEY_UP:    vtw_key(R.vt, KB_UP, 0, 0); return 1;
    case NZ_KEY_DOWN:  vtw_key(R.vt, KB_DOWN, 0, 0); return 1;
    case NZ_KEY_LEFT:  vtw_key(R.vt, KB_LEFT, 0, 0); return 1;
    case NZ_KEY_RIGHT: vtw_key(R.vt, KB_RIGHT, 0, 0); return 1;
    case NZ_KEY_START: open_menu(); return 1;
    default:           return 1;
    }
}

/* a USB keyboard: everything goes to the program */
static void kbd(NzApp *a, const KbEvent *ev)
{
    (void)a;
    if (!R.vt || R.ended) return;
    if (ev->key == KB_CTRL_C) vtw_key(R.vt, KB_CHAR, 'c', VTW_MOD_CTRL);
    else if (ev->key == KB_CTRL_D) vtw_key(R.vt, KB_CHAR, 'd', VTW_MOD_CTRL);
    else if (ev->key == KB_CTRL_S) vtw_key(R.vt, KB_CHAR, 's', VTW_MOD_CTRL);
    else if (ev->key == KB_CTRL_OTHER) vtw_key(R.vt, KB_CHAR, ev->ch, VTW_MOD_CTRL);
    else if (ev->key >= KB_F1) vtw_key(R.vt, VTW_KEY_F(ev->key - KB_F1 + 1), 0, 0);
    else vtw_key(R.vt, ev->key, ev->ch, 0);
}

static void destroy(NzApp *a)
{
    (void)a;
    if (R.vt) {
        /* closed while the program still runs (a window's X, another program
         * opened...): ask it to end (SIGTERM) and give it a moment - unless it
         * was already asked. Deleting the terminal then ends it for good
         * (SIGKILL) and collects it, so no zombie process is left behind. */
        if (vtw_child_running(R.vt) && !R.stopping) {
            vtw_kill(R.vt, SIGTERM);
            for (int i = 0; i < GRACE_MS / 10 && vtw_child_running(R.vt); i++) {
                usleep(10000);
                vtw_poll(R.vt);
            }
        }
        lv_obj_del(R.vt);
    }
    memset(&R, 0, sizeof R);
}

NzApp app_runprog = {
    .id = APP_RUNPROG, .title = "Program", .icon = ICON_TERMINAL, .fullscreen = 1,
    .create = create, .key = key, .kbd = kbd, .tick = tick, .destroy = destroy,
};

/* a plain program name only: letters, digits and . _ + - (no spaces, no
 * paths), as in the store's list */
static int command_ok(const char *c)
{
    size_t n = c ? strlen(c) : 0;
    if (n == 0 || n >= CMD_MAX) return 0;
    for (size_t i = 0; i < n; i++) {
        char ch = c[i];
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                 ch == '.' || ch == '_' || ch == '+' || ch == '-';
        if (!ok) return 0;
    }
    return 1;
}

int app_runprog_open(const char *command, const char *keys)
{
    return app_runprog_open_fit(command, keys, 0);
}

int app_runprog_open_fit(const char *command, const char *keys, int fit)
{
    if (!command_ok(command)) { ui_toast("This program can't be opened"); return 0; }
    if (app_runprog.root) apps_close(&app_runprog);  /* one program at a time: the one shown ends first */
    snprintf(next_command, sizeof next_command, "%s", command);
    snprintf(next_keys, sizeof next_keys, "%s", keys ? keys : "");
    next_fit = fit ? 1 : 0;
    snprintf(title, sizeof title, "%s", command);
    app_runprog.title = title;
    int opened = apps_open(APP_RUNPROG) && app_runprog.root;   /* (desktop: no room for a window) */
    next_command[0] = next_keys[0] = 0;               /* (used, or not wanted any more) */
    next_fit = 0;
    return opened;
}

/* for tests */
int app_runprog_running(void) { return R.vt && vtw_child_running(R.vt); }
const char *app_runprog_row(int r)
{
    static char row[512];
    if (!R.vt || r < 0 || r >= R.rows) return "";
    return vtw_row_text(R.vt, r, row, sizeof row);
}
const char *app_runprog_status(void) { return R.status; }
void app_runprog_grid(int *cols, int *rows) { *cols = R.cols; *rows = R.rows; }
lv_obj_t *app_runprog_terminal(void) { return R.vt; }
int app_runprog_fit(void) { return R.fit; }
