/* nzui.c - pop-ups shared by the NZEUS apps: menu, text prompt, yes/no;
 * and the shared text clipboard (copy / paste).
 * They live on LVGL's top layer, above every screen, behind a dark backdrop
 * that also stops clicks from reaching what is underneath. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "artext.h"
#include "i18n.h"
#include "iconpack.h"
#include "nzui.h"
#include "apps.h"
#include "home.h"
#include "theme.h"
#include "settings.h"
#include "icons.h"
#include "hw.h"
#include "ui.h"

#define MAX_ITEMS  32
#define SCREEN_H   480

enum { NONE, MENU, PROMPT, CONFIRM, POWER_MENU };
static int kind = NONE;
static lv_obj_t *backdrop, *box, *rows[MAX_ITEMS], *ta, *kb;
static lv_obj_t *menu_list;              /* a long menu's rows, in a part that scrolls (NULL = none) */
static int row_count, selected;
static void *cb_ctx;
static nz_menu_cb menu_cb;
static nz_prompt_cb prompt_cb;
static nz_confirm_cb confirm_cb;
/* A power menu can sit above an existing dialog without losing its callback. */
static struct {
    int active, kind, row_count, selected;
    lv_obj_t *backdrop, *box, *rows[MAX_ITEMS], *ta, *kb, *menu_list;
    void *cb_ctx;
    nz_menu_cb menu_cb;
    nz_prompt_cb prompt_cb;
    nz_confirm_cb confirm_cb;
} saved_dialog;

/* the power menu's tiles, in a grid of 2 columns: which action each tile does */
enum { ACT_SHUTDOWN, ACT_REBOOT, ACT_SLEEP, ACT_TURBO };
static int tile_action[4];
static lv_obj_t *power_hint;              /* the power menu's hint row (rebuilt when Turbo is selected or left) */
static int power_hint_turbo = -1;         /* what that row shows now: 1 = with "X Info", 0 = without */
static lv_obj_t *info_backdrop, *info_body;   /* Turbo's info window on top of the power menu (NULL = closed) */

int nzui_active(void) { return kind != NONE; }
int nzui_selected(void) { return selected; }

/* ---------- the shared clipboard ---------- */
static char *clip;                       /* malloc'd copy, NULL = empty */

void nz_clip_set(const char *text)
{
    free(clip);
    clip = NULL;
    if (!text || !text[0]) return;
    size_t n = strlen(text);
    if (n > NZ_CLIP_MAX) n = NZ_CLIP_MAX;
    clip = malloc(n + 1);
    if (!clip) return;
    memcpy(clip, text, n);
    clip[n] = 0;
}

const char *nz_clip_get(void) { return clip ? clip : ""; }

/* Labels bound to a template with {accept}/{back}, redrawn when the setting
 * changes. A label whose text was set some other way since (state or error
 * text) drops out at the next refresh, so a stale hint never comes back. */
typedef struct ButtonLabel {
    struct ButtonLabel *next;
    lv_obj_t *obj;
    char *text;                                   /* the template */
    char *shown;                                  /* what it was drawn as */
} ButtonLabel;
static ButtonLabel *button_labels;

static void render_button_label(ButtonLabel *b)
{
    /* Each token becomes one button letter; ordinary A/B text is untouched. */
    char *text = malloc(strlen(b->text) + 1);
    if (!text) return;
    const char *src = b->text;
    char *out = text;
    while (*src) {
        if (!strncmp(src, "{accept}", 8)) {
            *out++ = settings_accept_is_b() ? 'B' : 'A'; src += 8;
        } else if (!strncmp(src, "{back}", 6)) {
            *out++ = settings_accept_is_b() ? 'A' : 'B'; src += 6;
        } else *out++ = *src++;
    }
    *out = 0;
    i18n_label(b->obj, text);                     /* (Arabic: joined, right to left) */
    free(b->shown);
    b->shown = strdup(lv_label_get_text(b->obj)); /* what is on the label now */
    free(text);
}

static void button_label_free(ButtonLabel *b)
{
    ButtonLabel **link = &button_labels;
    while (*link && *link != b) link = &(*link)->next;
    if (*link) *link = b->next;
    free(b->text);
    free(b->shown);
    free(b);
}

static void button_label_deleted(lv_event_t *e) { button_label_free(lv_event_get_user_data(e)); }

void nz_button_text(lv_obj_t *label, const char *text)
{
    ButtonLabel *b;
    for (b = button_labels; b; b = b->next) if (b->obj == label) break;
    char *copy = strdup(text);
    if (!copy) return;
    if (!b) {
        b = calloc(1, sizeof *b);
        if (!b) { free(copy); return; }
        b->obj = label;
        b->next = button_labels;
        button_labels = b;
        lv_obj_add_event_cb(label, button_label_deleted, LV_EVENT_DELETE, b);
    }
    free(b->text);
    b->text = copy;
    render_button_label(b);
}

void nz_button_text_fmt(lv_obj_t *label, const char *fmt, ...)
{
    va_list ap, count;
    va_start(ap, fmt); va_copy(count, ap);
    int n = vsnprintf(NULL, 0, fmt, count);
    va_end(count);
    if (n >= 0) {
        char *text = malloc((size_t)n + 1);
        if (text) {
            vsnprintf(text, (size_t)n + 1, fmt, ap);
            nz_button_text(label, text);
            free(text);
        }
    }
    va_end(ap);
}

lv_obj_t *nz_text_label(lv_obj_t *parent, const char *text, int style)
{
    lv_obj_t *label = th_label(parent, "", style);
    nz_button_text(label, text);
    return label;
}

void nz_button_label(lv_obj_t *label, const char *logical_text)
{
    /* Only keycaps use legacy A/B notation. Inline prose uses explicit tokens. */
    char *text = malloc(strlen(logical_text) * 8 + 1), *out = text;
    if (!text) return;
    for (size_t i = 0; logical_text[i]; i++) {
        char c = logical_text[i];
        if ((c == 'A' || c == 'B') &&
            (!i || !isalnum((unsigned char)logical_text[i - 1])) &&
            !isalnum((unsigned char)logical_text[i + 1])) {
            const char *token = c == 'A' ? "{accept}" : "{back}";
            size_t n = strlen(token); memcpy(out, token, n); out += n;
        } else *out++ = c;
    }
    *out = 0;
    nz_button_text(label, text);
    free(text);
}

void nz_hints_refresh(void)
{
    ButtonLabel *b = button_labels, *next;
    for (; b; b = next) {
        next = b->next;
        if (b->shown && strcmp(lv_label_get_text(b->obj), b->shown)) {
            lv_obj_remove_event_cb_with_user_data(b->obj, button_label_deleted, b);
            button_label_free(b);
        } else render_button_label(b);
    }
}

/* ---------- button hints: [A] Open  [B] Back ---------- */
lv_obj_t *nz_hints(lv_obj_t *parent, const char *const pairs[], int count)
{
    /* the words in the language in use (i18n.h); with Arabic words the row
     * reads from the right: the first button is the rightmost one */
    int rtl = 0;
    for (int i = 0; i < count; i++) rtl |= artext_has_arabic(tr(pairs[2 * i + 1]));
    lv_obj_t *row = th_box(parent, -1);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, rtl ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    for (int i = 0; i < count; i++) {
        lv_obj_t *button = th_label(row, "", TS_KEYCAP);
        nz_button_label(button, pairs[2 * i]);
        lv_obj_t *what = th_label(row, "", TS_SMALL);              /* what it does */
        i18n_label(what, tr(pairs[2 * i + 1]));
        if (i < count - 1) {                                         /* a gap before the next pair */
            if (rtl) lv_obj_set_style_pad_left(what, 12, 0);
            else lv_obj_set_style_pad_right(what, 12, 0);
        }
    }
    return row;
}

/* the dark backdrop and the box in the middle */
static void open_box(const char *title, int width)
{
    backdrop = th_box(lv_layer_top(), -1);
    lv_obj_set_size(backdrop, 640, 480);
    lv_obj_set_style_bg_color(backdrop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(backdrop, LV_OPA_50, 0);
    lv_obj_add_flag(backdrop, LV_OBJ_FLAG_CLICKABLE);       /* swallow clicks behind it */
    lv_obj_clear_flag(backdrop, LV_OBJ_FLAG_SCROLLABLE);

    box = th_box(backdrop, TS_PANEL);
    lv_obj_set_width(box, width);
    lv_obj_set_height(box, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(box, 12, 0);
    lv_obj_set_style_pad_row(box, 4, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(box);
    lv_obj_t *t = th_label(box, "", TS_TITLE);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(t, LV_PCT(100));
    lv_obj_set_style_pad_bottom(t, 6, 0);
    nz_button_text(t, title);                    /* (after its width: Arabic is cut into lines itself) */
}

/* Replacing a dialog must delete both layers; cancelling the power menu
 * instead restores the dialog it covered. Never call the discarded callback. */
static void discard_saved_dialog(void)
{
    if (saved_dialog.active) lv_obj_del_async(saved_dialog.backdrop);
    memset(&saved_dialog, 0, sizeof saved_dialog);
}

static void close_box(void)
{
    /* async: we are often inside an event of one of the pop-up's own buttons */
    if (backdrop) lv_obj_del_async(backdrop);
    backdrop = box = ta = kb = menu_list = NULL;
    power_hint = NULL;
    power_hint_turbo = -1;
    row_count = 0;
    kind = NONE;
    if (saved_dialog.active) {
        kind = saved_dialog.kind;
        row_count = saved_dialog.row_count; selected = saved_dialog.selected;
        backdrop = saved_dialog.backdrop; box = saved_dialog.box;
        ta = saved_dialog.ta; kb = saved_dialog.kb; menu_list = saved_dialog.menu_list;
        memcpy(rows, saved_dialog.rows, sizeof rows);
        cb_ctx = saved_dialog.cb_ctx; menu_cb = saved_dialog.menu_cb;
        prompt_cb = saved_dialog.prompt_cb; confirm_cb = saved_dialog.confirm_cb;
        saved_dialog.active = 0;
        lv_obj_clear_flag(backdrop, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---------- menu ---------- */
static void show_selection(void)
{
    for (int i = 0; i < row_count; i++) {
        if (i == selected) lv_obj_add_state(rows[i], LV_STATE_CHECKED);
        else lv_obj_clear_state(rows[i], LV_STATE_CHECKED);
    }
    /* a long menu: keep the chosen row in view */
    if (menu_list && selected < row_count) {
        lv_obj_update_layout(menu_list);
        lv_obj_scroll_to_view(rows[selected], LV_ANIM_OFF);
    }
}

static void finish_menu(int choice)
{
    nz_menu_cb cb = menu_cb;
    void *ctx = cb_ctx;
    close_box();                         /* close first: the callback may open another pop-up */
    if (cb) cb(choice, ctx);
}

static void row_clicked(lv_event_t *e) { finish_menu((int)(intptr_t)lv_event_get_user_data(e)); }

void nz_menu(const char *title, const char *const items[], int count, nz_menu_cb cb, void *ctx)
{
    discard_saved_dialog();
    if (kind != NONE) close_box();
    kind = MENU;
    menu_cb = cb;
    cb_ctx = ctx;
    open_box(title, 280);
    row_count = count > MAX_ITEMS ? MAX_ITEMS : count;
    int row_h = row_count > 12 ? 27 : 30;               /* (a long list: a little closer) */
    lv_obj_t *parent = box;
    if (row_count > 12) {
        /* a long list (the Car's 17 model years): its rows go in a part that
         * scrolls, so the box never runs off the 480-pixel screen. Its height:
         * the screen, less 8 pixels above and below the box, the box's own
         * padding (12 + 12), the gap under the title (4) and the title. */
        lv_obj_update_layout(box);
        int title_h = lv_obj_get_height(lv_obj_get_child(box, 0));
        menu_list = th_box(box, -1);
        lv_obj_set_size(menu_list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_max_height(menu_list, SCREEN_H - 16 - 24 - 4 - title_h, 0);
        lv_obj_set_flex_flow(menu_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(menu_list, 4, 0);
        lv_obj_add_flag(menu_list, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(menu_list, LV_DIR_VER);
        parent = menu_list;
    }
    for (int i = 0; i < row_count; i++) {
        rows[i] = th_box(parent, TS_TEXT);
        th_add_to(rows[i], TS_ROW_SEL, LV_STATE_CHECKED);
        lv_obj_set_size(rows[i], LV_PCT(100), row_h);
        lv_obj_add_flag(rows[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *l = lv_label_create(rows[i]);          /* (inherits the row's text colour) */
        i18n_label(l, items[i]);
        if (artext_has_arabic(items[i])) lv_obj_align(l, LV_ALIGN_RIGHT_MID, -10, 0);   /* Arabic reads from the right */
        else lv_obj_align(l, LV_ALIGN_LEFT_MID, 10, 0);
        lv_obj_add_event_cb(rows[i], row_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    selected = 0;
    show_selection();
}

void nz_menu_pics(const char *title, const char *const items[], const char *const keys[], int count,
                  nz_menu_cb cb, void *ctx)
{
    nz_menu(title, items, count, cb, ctx);
    if (iconpack_current() == ICONPACK_CLASSIC) return;
    for (int i = 0; i < row_count; i++) {
        lv_obj_t *label = lv_obj_get_child(rows[i], 0);
        const lv_img_dsc_t *pic = keys && keys[i] ? iconpack_get(keys[i], 24) : NULL;
        int rtl = artext_has_arabic(items[i]);            /* an Arabic row: the picture on the right */
        if (pic) {
            lv_obj_t *img = lv_img_create(rows[i]);
            lv_img_set_src(img, pic);
            if (rtl) lv_obj_align(img, LV_ALIGN_RIGHT_MID, -6, 0);
            else lv_obj_align(img, LV_ALIGN_LEFT_MID, 6, 0);
        }
        /* (every row: the names stay in line) */
        if (rtl) lv_obj_align(label, LV_ALIGN_RIGHT_MID, -(6 + 24 + 10), 0);
        else lv_obj_align(label, LV_ALIGN_LEFT_MID, 6 + 24 + 10, 0);
    }
}

int nz_menu_row_has_pic(int i)
{
    return kind == MENU && i >= 0 && i < row_count && lv_obj_get_child_cnt(rows[i]) > 1;
}

/* tests: the open pop-up's title label, and row i's name label (a menu or the power menu) */
lv_obj_t *nz_popup_title(void) { return box ? lv_obj_get_child(box, 0) : NULL; }
lv_obj_t *nz_menu_row_label(int i)
{
    if ((kind != MENU && kind != POWER_MENU) || i < 0 || i >= row_count) return NULL;
    for (uint32_t k = 0; k < lv_obj_get_child_cnt(rows[i]); k++)      /* (the power tiles: after the icon) */
        if (lv_obj_check_type(lv_obj_get_child(rows[i], k), &lv_label_class)) return lv_obj_get_child(rows[i], k);
    return NULL;
}

/* ---------- power menu ---------- */
static int power_blocked(void)
{
    if (!app_appstore_busy() && !app_update_busy()) return 0;
    ui_toast("Please wait until the install or removal is done");
    return 1;
}

static void power_choice(int choice, void *ctx)
{
    (void)ctx;
    /* A job may have started from a timer after this menu was opened. */
    if (choice >= 0 && power_blocked()) return;
    int action = choice >= 0 && choice < 4 ? tile_action[choice] : -1;
    if (action == ACT_SHUTDOWN && hw_power_off() != 0) ui_toast("Shutdown is not possible here");
    else if (action == ACT_REBOOT && hw_reboot() != 0) ui_toast("Reboot is not possible here");
    else if (action == ACT_SLEEP && hw_sleep() != 0) ui_toast("Sleep is not available here");
    else if (action == ACT_TURBO && hw_turbo_switch(!hw_turbo_active()) != 0)
        ui_toast("Could not switch the mode, nothing was changed");
}

/* Supported consoles offer Sleep by default; a board can opt out in settings.ini. */
static int sleep_offered(void)
{
    return !strcmp(settings_get("power_sleep", "on"), "on") && hw_can_sleep();
}

/* The hint row under the tiles: "X Info" is offered on the Turbo tile only. */
static void power_hints(void)
{
    static const char *const base[] = { "A", "Select", "B", "Cancel" };
    static const char *const turbo[] = { "A", "Select", "X", "Info", "B", "Cancel" };
    int on_turbo = row_count > 0 && tile_action[selected] == ACT_TURBO;
    if (!box || on_turbo == power_hint_turbo) return;
    if (power_hint) lv_obj_del(power_hint);
    power_hint = nz_hints(box, on_turbo ? turbo : base, on_turbo ? 3 : 2);
    power_hint_turbo = on_turbo;
    lv_obj_set_width(power_hint, LV_PCT(100));
    lv_obj_set_flex_align(power_hint, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
}

/* What Turbo mode is, for the user who is about to pick it (X on the Turbo tile). Scrolls with Up/Down, B closes. */
static void turbo_info_open(void)
{
    static const char *const hints[] = { "B", "Close" };
    const char *const text[] = {
        tr("Turbo mode runs the console faster: the processor works at 1188 MHz instead of 900 MHz, and the second processor (AVP) helps to draw the picture in emulators that support it."),
        tr("What it is for: games that are too slow in Normal mode, for example PlayStation games, run smoother, often at full speed."),
        tr("Floating-point math is done in software in this mode, so some programs can be slower than in Normal mode."),
        tr("Warning: the chip runs faster than it was tested. The console can freeze or restart. The battery drains faster and the console gets warmer."),
        tr("If the console fails to start 3 times in a row in Turbo mode, it goes back to Normal mode by itself."),
    };
    info_backdrop = th_box(lv_layer_top(), -1);
    lv_obj_set_size(info_backdrop, 640, 480);
    lv_obj_set_style_bg_color(info_backdrop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(info_backdrop, LV_OPA_50, 0);
    lv_obj_add_flag(info_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(info_backdrop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *panel = th_box(info_backdrop, TS_PANEL);
    lv_obj_set_width(panel, 580);
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(panel, 12, 0);
    lv_obj_set_style_pad_row(panel, 6, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(panel);
    lv_obj_t *title = th_label(panel, "", TS_TITLE);
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(title, LV_PCT(100));
    nz_button_text(title, tr("Turbo mode"));
    info_body = th_box(panel, -1);
    lv_obj_set_width(info_body, LV_PCT(100));
    lv_obj_set_height(info_body, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(info_body, 300, 0);           /* (longer text scrolls) */
    lv_obj_set_flex_flow(info_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(info_body, 8, 0);
    lv_obj_add_flag(info_body, LV_OBJ_FLAG_SCROLLABLE);
    for (size_t i = 0; i < sizeof text / sizeof text[0]; i++) {
        lv_obj_t *paragraph = th_label(info_body, "", TS_TEXT);
        lv_label_set_long_mode(paragraph, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(paragraph, LV_PCT(100));
        nz_button_text(paragraph, text[i]);
    }
    lv_obj_t *hint = nz_hints(panel, hints, 1);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_obj_set_flex_align(hint, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
}

/* tests */
int nz_power_menu_turbo_hint(void) { return power_hint_turbo == 1; }      /* the hint row shows "X Info" */
int nz_turbo_info_open(void) { return info_backdrop != NULL; }
lv_obj_t *nz_turbo_info_body(void) { return info_body; }

static void turbo_info_close(void)
{
    if (info_backdrop) lv_obj_del_async(info_backdrop);
    info_backdrop = info_body = NULL;
}

/* Power menu: a grid of 2 columns, filled in this order, left to right (Arabic: right to left):
 *     Shutdown | Reboot
 *     Sleep    | Reboot to Turbo / Reboot to Normal
 * Sleep and Turbo are only there when this console offers them (the others move up). */
void nz_power_menu(void)
{
    if (kind == POWER_MENU) return;
    if (power_blocked()) return;
    if (kind != NONE) {
        saved_dialog.active = 1; saved_dialog.kind = kind;
        saved_dialog.row_count = row_count; saved_dialog.selected = selected;
        saved_dialog.backdrop = backdrop; saved_dialog.box = box;
        saved_dialog.ta = ta; saved_dialog.kb = kb; saved_dialog.menu_list = menu_list;
        memcpy(saved_dialog.rows, rows, sizeof rows);
        saved_dialog.cb_ctx = cb_ctx; saved_dialog.menu_cb = menu_cb;
        saved_dialog.prompt_cb = prompt_cb; saved_dialog.confirm_cb = confirm_cb;
        lv_obj_add_flag(backdrop, LV_OBJ_FLAG_HIDDEN);
    }
    menu_list = NULL;
    kind = POWER_MENU;
    menu_cb = power_choice;
    cb_ctx = NULL;
    power_hint = NULL;
    power_hint_turbo = -1;
    open_box(tr("Power"), 330);
    row_count = 0;
    tile_action[row_count++] = ACT_SHUTDOWN;
    tile_action[row_count++] = ACT_REBOOT;
    if (sleep_offered()) tile_action[row_count++] = ACT_SLEEP;
    if (hw_turbo_supported()) tile_action[row_count++] = ACT_TURBO;
    lv_obj_t *grid = th_box(box, -1);
    lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(grid, 10, 0);
    lv_obj_t *line = NULL;
    for (int i = 0; i < row_count; i++) {
        if (i % 2 == 0) {                        /* a new line of tiles (Arabic: mirrored, first from the right) */
            line = th_box(grid, -1);
            lv_obj_set_size(line, LV_PCT(100), 120);
            lv_obj_set_flex_flow(line, i18n_rtl() ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(line, 10, 0);
        }
        int action = tile_action[i];
        const char *name = action == ACT_SHUTDOWN ? "Shutdown" : action == ACT_REBOOT ? "Reboot" :
                           action == ACT_SLEEP ? "Sleep" :
                           hw_turbo_active() ? "Reboot to Normal" : "Reboot to Turbo";
        NzIcon icon = action == ACT_SHUTDOWN ? ICON_POWER : action == ACT_REBOOT ? ICON_RESTART :
                      action == ACT_SLEEP ? ICON_SLEEP : ICON_ROCKET;
        rows[i] = th_box(line, TS_TILE);
        th_add_to(rows[i], TS_TILE_SEL, LV_STATE_CHECKED);
        lv_obj_set_size(rows[i], 140, 120);
        lv_obj_add_flag(rows[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(rows[i], row_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *img = lv_img_create(rows[i]);
        lv_img_set_src(img, icon_get(icon, 48));
        th_add(img, TS_ICON);
        lv_obj_align(img, LV_ALIGN_CENTER, 0, -14);
        lv_obj_t *label = th_label(rows[i], "", TS_TEXT);
        lv_obj_set_width(label, 128);                       /* (a long name, like "Reboot to Turbo", wraps) */
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        i18n_label(label, tr(name));
        lv_obj_align(label, LV_ALIGN_CENTER, 0, 30);
    }
    selected = 0;                               /* Shutdown */
    show_selection();
    power_hints();
}

/* ---------- text prompt ---------- */
static void finish_prompt(int ok)
{
    char text[2048] = "";                       /* (long enough for a WhatsApp message) */
    if (ok && ta) snprintf(text, sizeof text, "%s", lv_textarea_get_text(ta));
    nz_prompt_cb cb = prompt_cb;
    void *ctx = cb_ctx;
    close_box();
    if (cb) cb(ok ? text : NULL, ctx);
}

static void prompt_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) finish_prompt(1);          /* keyboard OK / Enter */
    else if (code == LV_EVENT_CANCEL) finish_prompt(0);    /* keyboard's close key */
}

void nz_prompt(const char *title, const char *initial, nz_prompt_cb cb, void *ctx)
{
    discard_saved_dialog();
    if (kind != NONE) close_box();
    kind = PROMPT;
    prompt_cb = cb;
    cb_ctx = ctx;
    open_box(title, 600);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 16);
    ta = lv_textarea_create(box);
    lv_textarea_set_one_line(ta, true);
    lv_obj_set_width(ta, LV_PCT(100));
    lv_textarea_set_text(ta, initial ? initial : "");
    lv_obj_add_state(ta, LV_STATE_FOCUSED);                /* show the text cursor */
    lv_obj_add_event_cb(ta, prompt_event, LV_EVENT_READY, NULL);
    kb = lv_keyboard_create(box);
    lv_obj_set_size(kb, LV_PCT(100), 190);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, prompt_event, LV_EVENT_CANCEL, NULL);
    lv_group_add_obj(apps_keypad_group(), kb);
    lv_group_focus_obj(kb);
    static const char *const hints[] = { "D-pad+A", "Type", "X", "Delete", "START", "Done", "B", "Cancel" };
    nz_hints(box, hints, 4);
    /* Arabic: the hints on the right (the title, the text and the keyboard
     * fill the box's width, so only the hints row moves) */
    if (i18n_rtl()) lv_obj_set_style_flex_cross_place(box, LV_FLEX_ALIGN_END, 0);
}

/* ---------- yes / no ---------- */
static void finish_confirm(int yes)
{
    nz_confirm_cb cb = confirm_cb;
    void *ctx = cb_ctx;
    close_box();
    if (cb) cb(yes, ctx);
}

static void yes_clicked(lv_event_t *e) { (void)e; finish_confirm(1); }
static void no_clicked(lv_event_t *e) { (void)e; finish_confirm(0); }

void nz_confirm(const char *question, nz_confirm_cb cb, void *ctx)
{
    discard_saved_dialog();
    if (kind != NONE) close_box();
    kind = CONFIRM;
    confirm_cb = cb;
    cb_ctx = ctx;
    open_box(question, 360);
    lv_obj_t *row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 40);
    /* the buttons: [No] [Yes] at the right; Arabic, mirrored: [Yes] [No] at the left */
    if (i18n_rtl()) {
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_REVERSE);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    } else {
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_t *no = lv_btn_create(row);
    lv_obj_t *nl = lv_label_create(no);
    char words[64];
    snprintf(words, sizeof words, "B  %s", tr("No"));
    nz_button_label(nl, words);
    lv_obj_t *yes = lv_btn_create(row);
    th_add(yes, TS_BTN_DANGER);
    lv_obj_t *yl = lv_label_create(yes);
    snprintf(words, sizeof words, "A  %s", tr("Yes"));
    nz_button_label(yl, words);
    lv_obj_add_event_cb(no, no_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(yes, yes_clicked, LV_EVENT_CLICKED, NULL);
}

/* ---------- buttons and keys ---------- */
int nzui_key(int key)
{
    switch (kind) {
    case POWER_MENU:
        if (info_backdrop) {                     /* Turbo's info window is open on top */
            if (key == NZ_KEY_B) turbo_info_close();
            else if (key == NZ_KEY_UP) lv_obj_scroll_by(info_body, 0, 60, LV_ANIM_OFF);
            else if (key == NZ_KEY_DOWN) lv_obj_scroll_by(info_body, 0, -60, LV_ANIM_OFF);
            return 1;
        }
        if (i18n_rtl() && (key == NZ_KEY_LEFT || key == NZ_KEY_RIGHT))     /* Arabic: the tiles are mirrored */
            key = key == NZ_KEY_LEFT ? NZ_KEY_RIGHT : NZ_KEY_LEFT;
        /* the tiles are in 2 columns: left/right within a line, up/down between lines */
        if (key == NZ_KEY_LEFT && selected % 2 == 1) selected--;
        else if (key == NZ_KEY_RIGHT && selected % 2 == 0 && selected + 1 < row_count) selected++;
        else if (key == NZ_KEY_UP && selected >= 2) selected -= 2;
        else if (key == NZ_KEY_DOWN && selected < 2 && row_count > 2) selected = selected + 2 < row_count ? selected + 2 : row_count - 1;
        else if (key == NZ_KEY_A) { finish_menu(selected); return 1; }
        else if (key == NZ_KEY_B) { finish_menu(-1); return 1; }
        else if (key == NZ_KEY_X && tile_action[selected] == ACT_TURBO) { turbo_info_open(); return 1; }
        show_selection();
        power_hints();
        return 1;
    case MENU:
        if (key == NZ_KEY_UP && selected > 0) { selected--; show_selection(); }
        else if (key == NZ_KEY_DOWN && selected < row_count - 1) { selected++; show_selection(); }
        else if (key == NZ_KEY_A) finish_menu(selected);
        else if (key == NZ_KEY_B) finish_menu(-1);
        return 1;
    case PROMPT:
        switch (key) {                   /* the D-pad drives the on-screen keyboard */
        case NZ_KEY_UP:    apps_keypad_send(LV_KEY_UP); break;
        case NZ_KEY_DOWN:  apps_keypad_send(LV_KEY_DOWN); break;
        case NZ_KEY_LEFT:  apps_keypad_send(LV_KEY_LEFT); break;
        case NZ_KEY_RIGHT: apps_keypad_send(LV_KEY_RIGHT); break;
        case NZ_KEY_A:     apps_keypad_send(LV_KEY_ENTER); break;
        case NZ_KEY_X:     lv_textarea_del_char(ta); break;
        case NZ_KEY_START: finish_prompt(1); break;
        case NZ_KEY_B:     finish_prompt(0); break;
        default: break;
        }
        return 1;
    case CONFIRM:
        if (key == NZ_KEY_A) finish_confirm(1);
        else if (key == NZ_KEY_B) finish_confirm(0);
        return 1;
    default:
        return 0;
    }
}

void nzui_kbd(const KbEvent *ev)
{
    if (kind == PROMPT) {
        if (ev->key == KB_CHAR) lv_textarea_add_char(ta, (uint32_t)(unsigned char)ev->ch);
        else if (ev->key == KB_BACKSPACE) lv_textarea_del_char(ta);
        else if (ev->key == KB_LEFT) lv_textarea_cursor_left(ta);
        else if (ev->key == KB_RIGHT) lv_textarea_cursor_right(ta);
        else if (ev->key == KB_ENTER) finish_prompt(1);
        else if (ev->key == KB_ESC) finish_prompt(0);
    } else if (kind == POWER_MENU) {
        if (ev->key == KB_LEFT) nzui_key(NZ_KEY_LEFT);
        else if (ev->key == KB_RIGHT) nzui_key(NZ_KEY_RIGHT);
        else if (ev->key == KB_UP) nzui_key(NZ_KEY_UP);
        else if (ev->key == KB_DOWN) nzui_key(NZ_KEY_DOWN);
        else if (ev->key == KB_CHAR && (ev->ch == 'x' || ev->ch == 'X')) nzui_key(NZ_KEY_X);
        else if (ev->key == KB_ENTER) nzui_key(NZ_KEY_A);
        else if (ev->key == KB_ESC) nzui_key(NZ_KEY_B);
    } else if (kind == MENU) {
        if (ev->key == KB_UP) nzui_key(NZ_KEY_UP);
        else if (ev->key == KB_DOWN) nzui_key(NZ_KEY_DOWN);
        else if (ev->key == KB_ENTER) nzui_key(NZ_KEY_A);
        else if (ev->key == KB_ESC) nzui_key(NZ_KEY_B);
    } else if (kind == CONFIRM) {
        if (ev->key == KB_ENTER || (ev->key == KB_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) finish_confirm(1);
        else if (ev->key == KB_ESC || (ev->key == KB_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) finish_confirm(0);
    }
}
