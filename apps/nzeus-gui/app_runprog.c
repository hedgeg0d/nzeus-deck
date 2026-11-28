/* app_runprog.c - the program screen: a program from the App Store (or a
 * Home tile) full screen, on a pseudo-terminal, as on a PC's terminal.
 *
 *   title bar         the program's name
 *   hints bar         START Menu, close   A Enter   B Esc ...  (or a message)
 *   the program       its own screen: 80 x 21 letters (vtwidget.c)
 *
 * Buttons (the same as the Deck's other full-screen terminal, so they feel the same):
 *   A Enter   B Esc   Y Ctrl+C   D-pad arrow keys   X on-screen keyboard
 *   L1 / R1   Page Up / Page Down
 *   START     menu: Send Ctrl+C, Close the program, Keyboard help
 * A program from the store's tested list can change A, B, X, Y, L1 and R1
 * (keys like "A=space Y=q"). A USB keyboard works fully.
 * Close the program: SIGTERM (please end), then SIGKILL (end now) if it is
 * still there after 3 s. When it has ended the hints make way for
 * "Program ended (press B)", and B goes back to where it was opened. */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "lvgl.h"
#include "app_runprog.h"
#include "apps.h"
#include "home.h"
#include "icons.h"
#include "nzeus_tick.h"
#include "nzui.h"
#include "theme.h"
#include "usbkbd.h"
#include "vtwidget.h"

#define BAR_H       26      /* the hints bar, in pixels */
#define MIN_COLS    80      /* a program always gets at least 80 x 20 letters */
#define MIN_ROWS    20
#define CMD_MAX     64
#define KILL_AFTER  3000    /* ms from SIGTERM to SIGKILL */

/* What a button sends: a key for vtw_key (KB_* from usbkbd.h; KB_CHAR with
 * the letter in ch), with modifier bits, and its name for the hints.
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
    lv_obj_t *bar, *hints, *message, *vt;
    Send map[BT_COUNT];             /* what each button sends for this program */
    char letter[BT_COUNT][2];       /* the name of a letter key ("q"), for the hints */
    char command[CMD_MAX];
    char status[96];                /* the message instead of the hints ("" = hints) */
    int cols, rows;
    int ended;                      /* the program has ended: only B (back) is left */
    int stopping;                   /* Close the program: SIGTERM sent ... */
    uint32_t stop_at;               /* ... at this time (ms) */
    int killed;                     /* SIGKILL sent too */
} R;

/* what app_runprog_open asked for (create() reads it) */
static char next_command[CMD_MAX], next_keys[128];
static char title[CMD_MAX];         /* the title bar: the program's name */

/* ---------- button changes ("A=space Y=q") ---------- */

/* a key's name -> what to send: space, enter, esc, tab, ctrl-c, or one
 * letter a..z. Returns 0 for a name it doesn't know. */
static int key_by_name(const char *name, Send *s, char letter[2])
{
    static const struct { const char *name; Send send; } named[] = {
        { "space", { KB_CHAR, ' ', 0, "Space" } }, { "enter", { KB_ENTER, 0, 0, "Enter" } },
        { "esc", { KB_ESC, 0, 0, "Esc" } }, { "tab", { KB_TAB, 0, 0, "Tab" } },
        { "ctrl-c", { KB_CHAR, 'c', VTW_MOD_CTRL, "Ctrl+C" } },
    };
    for (size_t i = 0; i < sizeof named / sizeof named[0]; i++)
        if (!strcmp(name, named[i].name)) { *s = named[i].send; return 1; }
    if (name[0] >= 'a' && name[0] <= 'z' && !name[1]) {
        letter[0] = name[0];
        letter[1] = 0;
        s->key = KB_CHAR;
        s->ch = name[0];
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
            if (!strcmp(w, button_names[b])) { key_by_name(eq + 1, &R.map[b], R.letter[b]); break; }
    }
}

/* ---------- the hints bar ---------- */

/* the hints for this program's buttons, or a message in their place */
static void show_hints(void)
{
    if (R.hints) { lv_obj_del(R.hints); R.hints = NULL; }
    const char *pairs[16];
    int n = 0;
    pairs[n++] = "START"; pairs[n++] = "Menu, close";
    static const int order[] = { BT_A, BT_B, BT_Y, BT_X };
    for (int i = 0; i < 4; i++) { pairs[n++] = button_names[order[i]]; pairs[n++] = R.map[order[i]].name; }
    if (R.map[BT_L1].key == KB_PGUP && R.map[BT_R1].key == KB_PGDN) {
        pairs[n++] = "L1/R1"; pairs[n++] = "Page";             /* (the usual: one hint for both) */
    } else {
        pairs[n++] = "L1"; pairs[n++] = R.map[BT_L1].name;
        pairs[n++] = "R1"; pairs[n++] = R.map[BT_R1].name;
    }
    R.hints = nz_hints(R.bar, pairs, n / 2);
    lv_obj_center(R.hints);
}

static void show_message(const char *text)
{
    snprintf(R.status, sizeof R.status, "%s", text);
    lv_label_set_text(R.message, R.status);
    lv_obj_clear_flag(R.message, LV_OBJ_FLAG_HIDDEN);
    if (R.hints) lv_obj_add_flag(R.hints, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- the program ---------- */

/* Close the program: ask it to end (SIGTERM); tick() ends it for good
 * (SIGKILL) if it is still there after KILL_AFTER ms. */
static void stop_program(void)
{
    if (!R.vt || R.ended || R.stopping) return;
    vtw_kill(R.vt, SIGTERM);
    R.stopping = 1;
    R.stop_at = nzeus_tick_ms();
    show_message("Closing the program...");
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
             "A = %s     B = %s     Y = %s\n"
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
    case 2: show_help(); break;
    default: break;
    }
}

static void open_menu(void)
{
    static const char *const items[] = { "Send Ctrl+C", "Close the program", "Keyboard help" };
    nz_menu(R.command, items, 3, menu_chosen, NULL);
}

/* ---------- the app ---------- */

static void create(NzApp *a, lv_obj_t *root)
{
    (void)a;
    memset(&R, 0, sizeof R);
    memcpy(R.map, defaults, sizeof R.map);
    apply_keys(next_keys);
    snprintf(R.command, sizeof R.command, "%s", next_command);
    next_command[0] = 0;                              /* (used once) */
    th_add(root, TS_TERM);

    R.bar = th_box(root, TS_BAR);
    lv_obj_set_size(R.bar, LV_PCT(100), BAR_H);
    lv_obj_clear_flag(R.bar, LV_OBJ_FLAG_SCROLLABLE);
    show_hints();
    R.message = th_label(R.bar, "", TS_TITLE);
    lv_obj_center(R.message);
    lv_obj_add_flag(R.message, LV_OBJ_FLAG_HIDDEN);

    /* the biggest screen in whole letters that fits under the hints bar
     * (full screen: 640 x 424 pixels = 80 x 21); never under 80 x 20, as
     * most programs need that much (in a small window the rest is cut off) */
    lv_obj_update_layout(root);
    R.cols = lv_obj_get_content_width(root) / VTW_CELL_W;
    R.rows = (lv_obj_get_content_height(root) - BAR_H) / VTW_CELL_H;
    if (R.cols < MIN_COLS) R.cols = MIN_COLS;
    if (R.rows < MIN_ROWS) R.rows = MIN_ROWS;

    if (!R.command[0]) { show_message("No program to show (press B)"); return; }
    R.vt = vtw_create(root, R.cols, R.rows);
    if (!R.vt) { show_message("Not enough memory for the program (press B)"); return; }
    lv_obj_align(R.vt, LV_ALIGN_TOP_MID, 0, BAR_H);
    vtw_set_colors(R.vt, theme()->term_fg, theme()->term_bg);
    char *argv[] = { R.command, NULL };               /* one program name: no shell needed */
    if (vtw_spawn(R.vt, argv, 1) != 0) {              /* 1 = on a pseudo-terminal */
        char msg[CMD_MAX + 40];
        snprintf(msg, sizeof msg, "Could not start %s (press B)", R.command);
        show_message(msg);
        R.ended = 1;
    }
}

/* every frame: the program's output to the screen, its end */
static void tick(NzApp *a)
{
    (void)a;
    if (!R.vt) return;
    vtw_poll(R.vt);                                   /* (after the end: the last of its output) */
    if (R.ended) return;
    if (vtw_child_running(R.vt)) {
        if (R.stopping && !R.killed && nzeus_tick_ms() - R.stop_at >= KILL_AFTER) {
            vtw_kill(R.vt, SIGKILL);                  /* it didn't end when asked: end it now */
            R.killed = 1;
        }
        return;
    }
    R.ended = 1;
    if (vtw_child_exit_code(R.vt) == 127 && !R.stopping) {   /* 127: the program was not found */
        char msg[CMD_MAX + 40];
        snprintf(msg, sizeof msg, "Could not start %s (press B)", R.command);
        show_message(msg);
    } else {
        show_message("Program ended (press B)");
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
        /* closed while the program still runs: ask it to end (SIGTERM) and
         * give it up to 3 s; deleting the terminal then ends it for good
         * (SIGKILL) and collects it, so no zombie process is left behind */
        if (vtw_child_running(R.vt)) {
            vtw_kill(R.vt, SIGTERM);
            for (int i = 0; i < KILL_AFTER / 10 && vtw_child_running(R.vt); i++) {
                usleep(10000);
                vtw_poll(R.vt);
            }
        }
        lv_obj_del(R.vt);
    }
    memset(&R, 0, sizeof R);
}

NzApp app_runprog = {
    .id = APP_RUNPROG, .title = "Program", .icon = ICON_TERMINAL,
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
    if (!command_ok(command)) return 0;
    if (app_runprog.root) apps_close(&app_runprog);  /* one program at a time: the one shown ends first */
    snprintf(next_command, sizeof next_command, "%s", command);
    snprintf(next_keys, sizeof next_keys, "%s", keys ? keys : "");
    snprintf(title, sizeof title, "%s", command);
    app_runprog.title = title;
    return apps_open(APP_RUNPROG);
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
