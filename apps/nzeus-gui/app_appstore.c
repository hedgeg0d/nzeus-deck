/* app_appstore.c - the App Store (Tools list): Debian programs for the
 * console, installed with the A button.
 *
 * The screen: the categories on the left, the programs of the chosen one on
 * the right (100 rows a page; L1/R1 = the last / next page). D-pad left/right
 * moves between the two lists. X = search (name and summary, every category).
 * A on a program = its details page:
 *   A = Install (or Open, or Open Python for a Python library)
 *   Y = Remove (only programs the store installed)
 *   X = Hide from Home / Show on Home (installed programs)      B = Back
 *
 * The list of programs comes from appstore.c (catalog.tsv). The real work is
 * done by NZ_DIR/bin/nzeus-apps.sh (core/deck-modern), which prints lines:
 *   status        INSTALLED name ..., and BROKEN if an install was cut off
 *                 (it also forgets programs removed some other way);
 *                 LOST name ...: programs a new system took away (install.bat
 *                 run again): the store offers "Install your N programs again?"
 *   forget-lost   DONE (the owner said "Don't ask again")
 *   plan NAME     STEP lists (maybe), DOWNLOAD kb, SPACE kb, EXTRA n
 *   plan-remove NAME  EXTRA n, ALSO name ... (what else a removal takes)
 *   install NAME  STEP lists|download|install, PROGRESS percent (per step), DONE
 *   remove NAME   DONE          repair   DONE
 *   any problem   one line "error <plain reason>" (shown as it is)
 *
 * An install keeps running when the store is closed (stopping apt half-way
 * would leave things broken), so its job lives outside the app, in a session
 * of its own (setsid). Its output goes to NZ_DIR/appstore/job.log and what it
 * is to job.txt ("install ninvaders"): opening the store again, even after a
 * Deck restart, picks it up.
 *
 * The store's own words are in the language in use (i18n.h); the programs'
 * names and summaries come from Debian and stay in English. In Arabic the
 * lists read from the right. */
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "lvgl.h"
#include "app_runprog.h"
#include "artext.h"
#include "i18n.h"
#include "nzapps.h"
#include "iconpack.h"
#include "apps.h"
#include "appstore.h"
#include "bgjob.h"
#include "home.h"
#include "hw.h"
#include "icons.h"
#include "nzlist.h"
#include "nzui.h"
#include "settings.h"
#include "theme.h"
#include "ui.h"

int app_media_open_videos(void);                  /* app_media.c: Media > Videos */

#define APPS_SH     NZ_DIR "/bin/nzeus-apps.sh"
#define STORE_DIR   NZ_DIR "/appstore"
#define JOB_LOG     STORE_DIR "/job.log"     /* the job's output (on the card: kept after a restart) */
#define JOB_INFO    STORE_DIR "/job.txt"     /* which job: "install NAME", "remove NAME" or "repair" */
#define STATUS_LOG  "/tmp/nzeus-apps-status.log"
#define PLAN_LOG    "/tmp/nzeus-apps-plan.log"
#define FORGET_LOG  "/tmp/nzeus-apps-forget.log"
#define LOCK_DIR    "/run/nzeus-apps.lock"   /* the helper's lock (NZ_APPS_LOCK changes it, for tests) */
#define PAGE        100                      /* program rows on screen at a time */
#define LOW_BATTERY 30                       /* below this (and not charging): ask first */
#define CAT_SEARCH  AS_CAT_COUNT             /* the "Search: ..." category */
#define LEFT_W      240                      /* the categories' width (with their pictures) */

enum { ST_LIST, ST_DETAILS, ST_CHECKING, ST_INSTALLING, ST_REMOVING, ST_DONE,
       ST_ERROR, ST_BROKEN, ST_REPAIRING, ST_NO_CATALOG,
       ST_REINSTALL };                       /* "Install your N programs again?" (after install.bat) */
enum { JOB_NONE, JOB_INSTALL, JOB_REMOVE, JOB_REPAIR };
enum { STEP_NONE, STEP_LISTS, STEP_DOWNLOAD, STEP_INSTALL };

/* install / remove / repair: keeps running when the app is closed */
static BgJob job;
/* "Don't ask again" (nzeus-apps.sh forget-lost): quick, and left to finish when the store closes */
static BgJob forget_job;

#define PARTS_MAX 16
#define QUEUE_MAX 64                         /* programs one "Install all" / "Install again" job takes */

static struct {
    int state;
    int on_progs;                        /* 1 = the programs list has the D-pad, 0 = the categories */
    int cats[AS_CAT_COUNT + 1], ncats;   /* the categories on the left, in screen order */
    int cat;                             /* the category shown on the right */
    int *idx, nidx;                      /* its programs (catalog numbers), every page */
    int page;
    int prog;                            /* the program on the details page (catalog number) */
    int detail;                          /* the program whose details page is shown (S.prog: the row chosen on it) */
    char search[48];                     /* the last search ("" = none yet) */
    int broken;                          /* status said BROKEN */
    int status_seen;                     /* 1 = the last status has answered (installs wait for it) */
    int kind;                            /* JOB_*: what is being checked / installed / removed */
    char name[96];                       /* ... and its name */
    int step, pct;                       /* the job's step (STEP_*) and that step's percent (-1 = none yet) */
    char error[200];
    char rowtext[200];                   /* (for tests) */
    BgJob status_job, plan_job;
    lv_timer_t *timer;
    lv_obj_t *head_bar, *head, *page_lbl, *panes, *msg, *title, *body, *bar, *spinner, *hint_bar, *hint;
    NzList *left, *right, *parts;        /* parts: on a details page, the program and its parts */
    int parts_for;                       /* the program the parts rows were made for (-1 = none yet) */
    int all_row;                         /* the "Install all" row (-1 = none), part_row0: the first part's row */
    int part_row0;
    int *queue, queue_total, queue_done; /* installs or updates, in order */
    int updating;                        /* the queue is Update all */
    /* after install.bat: the programs a new system took away (status LOST) */
    int lost[QUEUE_MAX], nlost;          /* catalog numbers, in the helper's order */
    int lost_offered;                    /* 1 = asked once since the store opened */
    int reinstall;                       /* 1 = the queue is "Install again" (it goes on past a failure) */
    int failed;                          /* ... how many of it could not be installed */
    char failed_names[200], failed_why[200];   /* ... which, and the first one's reason */
} S;

static void show(void);
static int all_row_chosen(void);
static int updatable_count(void);
static void reinstall_next(int done);
static void to_list(void);

/* ---------------------------------------------------------------- small helpers */

/* printf into label l (fmt is already in the language in use: passed through tr) */
static void set_words(lv_obj_t *l, const char *fmt, ...)
{
    char text[1400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    i18n_label(l, text);                             /* (Arabic: joined, right to left) */
}

/* "s" after a number in an English plural; Arabic sentences don't use it (i18n.h) */
#define PLURAL(n) tr_s(n)

/* 90 -> "0.1 MB", 2150 -> "2.1 MB", 61000 -> "60 MB" */
static void size_text(long kb, char *out, size_t n)
{
    if (kb <= 0) { snprintf(out, n, "0 MB"); return; }
    if (kb >= 10 * 1024) { snprintf(out, n, "%ld MB", (kb + 512) / 1024); return; }
    long tenths = (kb * 10 + 512) / 1024;          /* rounded to a tenth of a MB */
    if (tenths < 1) tenths = 1;                     /* (never "0.0 MB" for something) */
    snprintf(out, n, "%ld.%ld MB", tenths / 10, tenths % 10);
}

/* only names like "python3-serial" go into a command line (a-z 0-9 + . -) */
static int safe_name(const char *s)
{
    if (!s || !*s || *s == '-' || *s == '.' || strlen(s) > 90) return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '+' || *s == '.' || *s == '-')) return 0;
    return 1;
}

/* the helper's error text, with a capital first letter */
static void set_error(const char *text)
{
    snprintf(S.error, sizeof S.error, "%.199s", text);   /* (a long one is cut to fit) */
    if (S.error[0] >= 'a' && S.error[0] <= 'z') S.error[0] = (char)(S.error[0] - 'a' + 'A');
}

/* a whole small text file (the helper's answer) into a new block; NULL = none */
static char *read_text(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    char *buf = malloc(64 * 1024);
    size_t n = buf ? fread(buf, 1, 64 * 1024 - 1, f) : 0;
    fclose(f);
    if (buf) buf[n] = '\0';
    return buf;
}

/* does the text have this line? (e.g. "BROKEN") */
static int has_line(const char *text, const char *line)
{
    size_t n = strlen(line);
    for (const char *p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL)
        if (!strncmp(p, line, n) && (p[n] == '\n' || p[n] == '\r' || p[n] == '\0')) return 1;
    return 0;
}

/* ---------------------------------------------------------------- the job (outside the app) */

static const char *lock_dir(void)
{
    const char *p = getenv("NZ_APPS_LOCK");
    return p && *p ? p : LOCK_DIR;
}

/* is a helper job running right now? (its lock is there and its program alive) */
static int lock_alive(void)
{
    char path[200], line[32];
    struct stat st;
    if (stat(lock_dir(), &st) != 0) return 0;
    snprintf(path, sizeof path, "%s/pid", lock_dir());
    FILE *f = fopen(path, "r");
    if (!f) return 1;                               /* just made: its number isn't written yet */
    int pid = 0;
    if (fgets(line, sizeof line, f)) pid = atoi(line);
    fclose(f);
    return pid <= 0 || kill(pid, 0) == 0 || errno == EPERM;
}

/* our job, or one from before a Deck restart, or anything else holding the lock */
static int job_running(void)
{
    return bgjob_poll(&job) || lock_alive();
}

int app_appstore_busy(void) { return bgjob_active(&job) || lock_alive(); }

/* job.txt -> S.kind and S.name (JOB_NONE: no job.txt, not a job of the store's) */
static void read_job_info(void)
{
    char line[160] = "";
    S.kind = JOB_NONE;
    S.name[0] = '\0';
    FILE *f = fopen(JOB_INFO, "r");
    if (!f) return;
    if (!fgets(line, sizeof line, f)) line[0] = '\0';
    fclose(f);
    line[strcspn(line, "\r\n")] = '\0';
    if (!strncmp(line, "install ", 8)) { S.kind = JOB_INSTALL; snprintf(S.name, sizeof S.name, "%.95s", line + 8); }
    else if (!strncmp(line, "remove ", 7)) { S.kind = JOB_REMOVE; snprintf(S.name, sizeof S.name, "%.95s", line + 7); }
    else if (!strcmp(line, "repair")) S.kind = JOB_REPAIR;
}

/* the job's output so far: its step and percent, an error; returns 1 after DONE */
static int read_job_log(void)
{
    char line[300];
    int done = 0;
    FILE *f = fopen(JOB_LOG, "r");
    S.step = STEP_NONE;
    S.pct = -1;
    S.error[0] = '\0';
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!strcmp(line, "STEP lists")) { S.step = STEP_LISTS; S.pct = -1; }
        else if (!strcmp(line, "STEP download")) { S.step = STEP_DOWNLOAD; S.pct = -1; }
        else if (!strcmp(line, "STEP install")) { S.step = STEP_INSTALL; S.pct = -1; }
        else if (!strncmp(line, "PROGRESS ", 9)) S.pct = atoi(line + 9);
        else if (!strcmp(line, "DONE")) done = 1;
        else if (!strncmp(line, "error ", 6)) set_error(line + 6);
    }
    fclose(f);
    if (S.pct > 100) S.pct = 100;
    return done;
}

/* the state that shows a running job of this kind */
static int working_state(int kind)
{
    return kind == JOB_REMOVE ? ST_REMOVING : kind == JOB_REPAIR ? ST_REPAIRING : ST_INSTALLING;
}

static int is_working(int state)
{
    return state == ST_INSTALLING || state == ST_REMOVING || state == ST_REPAIRING;
}

/* follow a job that is already running (opened again, or after a restart) */
static void follow_job(void)
{
    read_job_info();
    read_job_log();
    S.state = working_state(S.kind);
}

static void start_job(int kind, const char *program)
{
    static const char *const words[] = { "", "install", "remove", "repair" };
    char cmd[200], name[96];
    snprintf(name, sizeof name, "%s", kind == JOB_REPAIR ? "" : program);   /* (a copy: it may be S.name itself) */
    if (kind != JOB_REPAIR && !safe_name(name)) { set_error("That is not a program name."); S.state = ST_ERROR; show(); return; }   /* (shown with tr) */
    mkdir(STORE_DIR, 0755);
    FILE *f = fopen(JOB_INFO, "w");                  /* (so it is known after a restart too) */
    if (f) { fprintf(f, "%s%s%s\n", words[kind], name[0] ? " " : "", name); fclose(f); }
    S.kind = kind;
    snprintf(S.name, sizeof S.name, "%s", name);
    S.step = STEP_NONE;
    S.pct = -1;
    S.error[0] = '\0';
    /* setsid: a session of its own, so closing the store or restarting the
     * Deck can't stop it half-way. -w: setsid waits for it (without it,
     * setsid would come back at once and the job would look finished). */
    snprintf(cmd, sizeof cmd, "setsid -w sh " APPS_SH " %s %s", words[kind], S.name);
    if (bgjob_start(&job, cmd, JOB_LOG) != 0) {
        remove(JOB_INFO);
        set_error("Could not start the App Store helper (is nzeus-apps.sh on the card?)");
        S.state = ST_ERROR;
    } else S.state = working_state(kind);
    show();
}

static void start_status(void)
{
    bgjob_stop(&S.status_job);                       /* (an older one: its answer is old now) */
    S.status_seen = 0;
    if (bgjob_start(&S.status_job, "sh " APPS_SH " status", STATUS_LOG) != 0)
        S.status_seen = 1;                           /* no answer will come: the list stays as read */
}

/* the job has ended: what came of it */
static void finish_job(void)
{
    int done = read_job_log();
    read_job_info();
    if (S.reinstall && S.kind == JOB_INSTALL && S.queue_total > 0) { reinstall_next(done); return; }
    if (S.kind == JOB_NONE) S.state = ST_LIST;       /* not the store's own job: just look again */
    else if (!done || S.error[0]) {
        if (!S.error[0]) set_error("It stopped without an answer. Details are in nzeus/appstore/last.log.");
        S.state = ST_ERROR;
        S.queue_total = S.queue_done = 0;            /* ("Install all" stops at the first one that fails) */
    } else if (S.kind == JOB_INSTALL) {
        /* (the helper has added its tile to home.txt already; read it again first,
         *  then add it here too, in case an older helper didn't. Not for an NZEUS
         *  app: the helper gives a tile only to the Games app and other apps,
         *  never to a player or a core, which the Games app opens) */
        const AsEntry *done_e = as_get(as_find(S.name));
        as_home_load();
        if (done_e && !done_e->nzapp) as_home_add(S.name);   /* its tile on the Home pages */
        home_refresh();
        if (S.queue_total > 1 && S.queue_done + 1 < S.queue_total) {   /* "Install all": the next one */
            remove(JOB_INFO);
            S.queue_done++;
            start_job(JOB_INSTALL, as_get(S.queue[S.queue_done])->name);
            return;
        }
        S.state = ST_DONE;
    } else if (S.kind == JOB_REMOVE) {
        as_home_load();
        as_home_remove(S.name);
        home_refresh();
        S.state = ST_DONE;
    } else {
        S.state = ST_LIST;
        ui_toast("Repaired");
    }
    remove(JOB_INFO);
    S.prog = as_find(S.name);                        /* (once, for the "Installed" page) */
    start_status();                                  /* what is installed now, and is all well? */
}

/* ---------------------------------------------------------------- the lists */

static const char *cat_name(int c)
{
    static char text[160];
    if (c == CAT_SEARCH) { snprintf(text, sizeof text, tr("Search: %s"), S.search); return text; }
    if (c == AS_CAT_TESTED) return tr("Tested");    /* (the star in as_category_name isn't in the fonts) */
    return tr(as_category_name(c));
}

/* the program rows' texts: "Games - Slide tiles to reach 2048" and "installed" or its size
 * (an NZEUS app: "Games - community app - ...", and "update" when one is ready) */
static void row_texts(const AsEntry *e, char *sub, size_t sn, char *right, size_t rn)
{
    snprintf(sub, sn, "%s - %s%s", tr(as_category_name(e->category)), e->nzapp ? tr("community app - ") : "", e->summary);
    if (e->installed && e->newer) snprintf(right, rn, "%s", tr("update"));
    else if (e->installed) snprintf(right, rn, "%s", tr("installed"));
    else size_text(e->size_kb, right, rn);
}

/* the programs list's selected row is lit only while it has the D-pad */
static void mark_focus(void)
{
    lv_obj_t *t = nzlist_title_obj(S.right, nzlist_selected(S.right));
    if (!t) return;
    lv_obj_t *row = lv_obj_get_parent(lv_obj_get_parent(t));   /* title -> its column -> the row */
    if (S.on_progs) lv_obj_add_state(row, LV_STATE_CHECKED);
    else lv_obj_clear_state(row, LV_STATE_CHECKED);
}

/* the bar above the lists: "Games: 5 programs" and "Page 1 of 3" */
static void show_head(void)
{
    int pages = (S.nidx + PAGE - 1) / PAGE;
    char count[16];
    if (S.nidx >= 1000) snprintf(count, sizeof count, "%d,%03d", S.nidx / 1000, S.nidx % 1000);   /* 7,012 */
    else snprintf(count, sizeof count, "%d", S.nidx);
    set_words(S.head, tr(S.nidx == 1 ? "%s: %s program" : "%s: %s programs"), cat_name(S.cat), count);
    if (pages > 1) set_words(S.page_lbl, tr("Page %d of %d"), S.page + 1, pages);
    else i18n_label(S.page_lbl, "");
}

/* the rows of the current page (sel: the row to select) */
static void fill_page(int sel)
{
    char sub[300], right[48];
    nzlist_clear(S.right);
    int from = S.page * PAGE, to = from + PAGE < S.nidx ? from + PAGE : S.nidx;
    for (int i = from; i < to; i++) {
        const AsEntry *e = as_get(S.idx[i]);
        row_texts(e, sub, sizeof sub, right, sizeof right);
        int r = nzlist_add(S.right, -1, e->name, sub, right);
        char key[112];                              /* its own picture, else its category's (icon packs) */
        snprintf(key, sizeof key, "prog-%s", e->name);
        if (r >= 0) iconpack_show(nzlist_icon_obj(S.right, r), iconpack_get2(key, home_category_key(e->category), 32), -1, 20);
    }
    nzlist_fit(S.right);                            /* (Arabic: long lines cut with "...") */
    if (nzlist_count(S.right)) nzlist_select(S.right, sel);
    if (!nzlist_count(S.right)) S.on_progs = 0;     /* nothing to move to */
    mark_focus();
    show_head();
}

/* the programs of category c (or of the search) into S.idx */
static void find_programs(int c)
{
    S.cat = c;
    S.nidx = c == CAT_SEARCH ? as_search(S.search, S.idx, as_count()) : as_list(c, S.idx, as_count());
}

static void load_category(int c)
{
    find_programs(c);
    S.page = 0;
    fill_page(0);
}

/* the categories on the left (an empty Installed or Tested is left out);
 * keeps the one shown if it is still there; returns the selected one */
static int build_categories(void)
{
    int one, sel = 0;
    S.ncats = 0;
    if (S.search[0]) S.cats[S.ncats++] = CAT_SEARCH;
    for (int c = 0; c < AS_CAT_COUNT; c++) {
        if ((c == AS_CAT_INSTALLED || c == AS_CAT_TESTED || c == AS_CAT_NZEUS) && !as_list(c, &one, 1)) continue;
        S.cats[S.ncats++] = c;
    }
    nzlist_clear(S.left);
    for (int i = 0; i < S.ncats; i++) {
        nzlist_add(S.left, -1, cat_name(S.cats[i]), NULL, NULL);
        if (S.cats[i] < AS_CAT_COUNT)                   /* the category's picture (icon packs; Search has none) */
            iconpack_show(nzlist_icon_obj(S.left, i), iconpack_get(home_category_key(S.cats[i]), 24), -1, 20);
        if (S.cats[i] == S.cat) sel = i;
    }
    nzlist_fit(S.left);
    nzlist_select(S.left, sel);
    return S.cats[sel];
}

/* after a change (status, install, remove): the same place, new texts */
static void refresh_lists(void)
{
    int sel = nzlist_selected(S.right), page = S.page, c = build_categories();
    if (c != S.cat) { load_category(c); return; }
    find_programs(c);
    S.page = page * PAGE < S.nidx ? page : 0;
    fill_page(sel < 0 ? 0 : sel);
}

/* the catalog number of the selected program (-1 = none) */
static int selected_program(void)
{
    int i = S.page * PAGE + nzlist_selected(S.right);
    return nzlist_count(S.right) && i >= 0 && i < S.nidx ? S.idx[i] : -1;
}

/* ---------------------------------------------------------------- the screen */

/* the NZEUS apps that go with E (its parts: the Games app's emulators), as
 * catalog numbers; names the list doesn't have are left out. Returns how many */
static int parts_of(const AsEntry *e, int *out)
{
    char names[300], *save = NULL;
    int n = 0;
    snprintf(names, sizeof names, "%s", e && e->parts ? e->parts : "");
    for (char *w = strtok_r(names, " ", &save); w && n < PARTS_MAX; w = strtok_r(NULL, " ", &save)) {
        int i = as_find(w);
        if (i >= 0 && as_get(i) != e && as_get(i)->nzapp) out[n++] = i;
    }
    return n;
}

static void set_hint(void)
{
    static const char *const h_cats[] = { "D-pad", "Choose", "A", "Programs", "X", "Search", "B", "Back" };
    static const char *const h_installed_upd[] = { "A", "Details", "X", "Search", "Y", "Update all", "L1/R1", "Page", "B", "Back" };
    static const char *const h_progs[] = { "A", "Details", "X", "Search", "Y", "Remove", "L1/R1", "Page", "B", "Back" };
    static const char *const h_get[] = { "A", "Install", "B", "Back" };
    static const char *const h_hide[] = { "A", "Open", "X", "Hide from Home", "Y", "Remove", "B", "Back" };
    static const char *const h_show[] = { "A", "Open", "X", "Show on Home", "Y", "Remove", "B", "Back" };
    static const char *const h_lib[] = { "A", "Open Python", "Y", "Remove", "B", "Back" };
    static const char *const h_part[] = { "A", "Open Media", "Y", "Remove", "B", "Back" };
    static const char *const h_media[] = { "A", "Open Media", "B", "Back" };
    static const char *const h_check[] = { "B", "Stop" };
    static const char *const h_open[] = { "A", "Open", "B", "Back" };
    static const char *const h_python[] = { "A", "Open Python", "B", "Back" };
    static const char *const h_repair[] = { "A", "Repair", "B", "Back" };
    static const char *const h_back[] = { "B", "Back" };
    static const char *const h_old[] = { "Y", "Remove", "B", "Back" };
    static const char *const h_update[] = { "A", "Update", "Y", "Remove", "B", "Back" };
    static const char *const h_all[] = { "A", "Install all", "B", "Back" };
    static const char *const h_again[] = { "A", "Install again", "Y", "Don't ask again", "B", "Not now" };
    const char *const *h = h_back;
    int n = 1;
    const AsEntry *e = as_get(S.prog);
    switch (S.state) {
    case ST_LIST:
        if (S.on_progs && S.cat == AS_CAT_INSTALLED && S.status_seen && !S.broken && updatable_count())
            { h = h_installed_upd; n = 5; }
        else if (S.on_progs) { h = h_progs; n = 5; }
        else { h = h_cats; n = 4; }
        break;
    case ST_DETAILS:                                 /* (for the row chosen: the program or one of its parts) */
        if (all_row_chosen()) { h = h_all; n = 2; }
        else if (!e || !e->installed) { h = h_get; n = 2; }
        else if (e->old) { h = h_old; n = 2; }
        else if (e->newer) { h = h_update; n = 3; }
        else if (e->is_lib) { h = h_lib; n = 3; }
        else if (e->deck_part) { h = h_part; n = 3; }
        else { h = as_home_has(e->name) ? h_hide : h_show; n = 4; }
        break;
    case ST_CHECKING: h = h_check; n = 1; break;
    case ST_INSTALLING: case ST_REMOVING: case ST_REPAIRING: n = 0; break;   /* (no button does anything) */
    case ST_DONE:
        if (S.kind == JOB_INSTALL && e && !S.reinstall && !S.updating) { h = e->is_lib ? h_python : e->deck_part ? h_media : h_open; n = 2; }
        break;
    case ST_BROKEN: h = h_repair; n = 2; break;
    case ST_REINSTALL: h = h_again; n = 3; break;
    default: break;
    }
    if (S.hint) lv_obj_del(S.hint);
    if (n) S.hint = nz_hints(S.hint_bar, h, n);               /* (nz_hints translates the words) */
    else {
        S.hint = th_label(S.hint_bar, "", TS_SMALL);
        i18n_label(S.hint, tr("Please wait until it is done"));
    }
    lv_obj_center(S.hint);
}

/* an app's short name for people: its summary up to ":" ("Retro Games: your own
 * console games ..." -> "Retro Games"), else its name */
static void app_label(const AsEntry *e, char *out, size_t n)
{
    const char *c = e && e->summary ? strchr(e->summary, ':') : NULL;
    if (c && c > e->summary && c - e->summary < 40) snprintf(out, n, "%.*s", (int)(c - e->summary), e->summary);
    else snprintf(out, n, "%s", e ? e->name : "");
}

/* the parts of pg not installed yet (into out); returns how many, their size in *kb */
static int missing_parts(const AsEntry *pg, int *out, long *kb)
{
    int parts[PARTS_MAX], n = parts_of(pg, parts), m = 0;
    if (kb) *kb = 0;
    for (int i = 0; i < n; i++)
        if (!as_get(parts[i])->installed) { out[m++] = parts[i]; if (kb) *kb += as_get(parts[i])->size_kb; }
    return m;
}

/* the word for a page's parts: "emulators" for games, else "parts" */
static const char *parts_word(const AsEntry *pg) { return pg && pg->category == AS_CAT_GAMES ? "emulators" : "parts"; }

static int all_row_chosen(void)
{
    return S.state == ST_DETAILS && S.all_row >= 0 && !lv_obj_has_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_HIDDEN) &&
           nzlist_selected(S.parts) == S.all_row;
}

/* A page with parts: the app itself first, then (once the app is in, with two or
 * more parts still missing) "Install all", then the parts, each saying whether it
 * is installed. The chosen row is what the buttons act on (S.prog; "Install all":
 * the app's own page stays S.prog). A page opened anew starts on the useful row:
 * the app until it is installed, then "Install all" (or the one missing part). */
static void show_parts(const AsEntry *pg)
{
    int parts[PARTS_MAX], n = parts_of(pg, parts), sel = nzlist_selected(S.parts);
    int miss[PARTS_MAX];
    long kb = 0;
    lv_obj_t *o = nzlist_obj(S.parts);
    S.all_row = -1;
    if (!n) { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); S.prog = S.detail >= 0 ? S.detail : S.prog; S.parts_for = -1; return; }
    int m = missing_parts(pg, miss, &kb);
    int fresh = S.parts_for != as_find(pg->name);
    char label[64], sub[200], size[24];
    nzlist_clear(S.parts);
    app_label(pg, label, sizeof label);
    nzlist_add(S.parts, -1, label, tr("The app itself"),
               tr(pg->installed ? (pg->newer ? "update" : "installed") : "not installed"));
    if (pg->installed && m >= 2) {
        size_text(kb, size, sizeof size);
        snprintf(sub, sizeof sub, tr("The %d %s not installed yet, %s"), m, tr(parts_word(pg)), size);
        S.all_row = nzlist_add(S.parts, -1, tr("Install all"), sub, "");
    }
    S.part_row0 = nzlist_count(S.parts);
    for (int i = 0; i < n; i++) {
        const AsEntry *p = as_get(parts[i]);
        nzlist_add(S.parts, -1, p->summary && p->summary[0] ? p->summary : p->name, p->name,
                   tr(p->installed ? (p->newer ? "update" : "installed") : "not installed"));
    }
    int rows = nzlist_count(S.parts);
    nzlist_fit(S.parts);
    if (fresh) {
        sel = 0;
        if (pg->installed && S.all_row >= 0) sel = S.all_row;
        else if (pg->installed && m == 1)
            for (int i = 0; i < n; i++) if (parts[i] == miss[0]) sel = S.part_row0 + i;
    }
    if (sel < 0 || sel >= rows) sel = 0;
    nzlist_select(S.parts, sel);
    S.parts_for = as_find(pg->name);
    S.prog = sel >= S.part_row0 ? parts[sel - S.part_row0] : as_find(pg->name);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/* ---------------------------------------------------------------- install again (after install.bat) */
/* install.bat writes a fresh system image, and the programs apt put into the old
 * one go with it. The helper notices (a new system) and lists them in its status
 * (LOST name); the store then asks once each time it opens:
 * A = Install again (all of them, one after the other), Y = Don't ask again,
 * B = Not now. */

/* the LOST lines into S.lost: only programs this list still has, not
 * installed now, each once */
static void read_lost(const char *text)
{
    S.nlost = 0;
    for (const char *p = text; p && *p;) {
        size_t len = strcspn(p, "\r\n");
        if (len > 5 && len < 100 && !strncmp(p, "LOST ", 5)) {
            char name[100];
            memcpy(name, p + 5, len - 5);
            name[len - 5] = '\0';
            int i = as_find(name), twice = 0;
            for (int k = 0; k < S.nlost; k++) if (S.lost[k] == i) twice = 1;
            const AsEntry *e = as_get(i);
            if (e && !e->old && !e->installed && safe_name(name) && !twice && S.nlost < QUEUE_MAX)
                S.lost[S.nlost++] = i;
        }
        p += len;
        while (*p == '\r' || *p == '\n') p++;
    }
}

/* their names for people: "bastet, htop, Retro Games" (", ..." when too long) */
static void lost_names(char *out, size_t n)
{
    size_t k = 0;
    out[0] = '\0';
    for (int i = 0; i < S.nlost; i++) {
        char label[64];
        const AsEntry *e = as_get(S.lost[i]);
        if (e->nzapp) app_label(e, label, sizeof label);    /* (an NZEUS app: its short name) */
        else snprintf(label, sizeof label, "%s", e->name);
        if (k + strlen(label) + 2 + 6 >= n) { snprintf(out + k, n - k, ", ..."); return; }
        k += (size_t)snprintf(out + k, n - k, "%s%s", i ? ", " : "", label);
    }
}

/* their download size, all together */
static long lost_kb(void)
{
    long kb = 0;
    for (int i = 0; i < S.nlost; i++) kb += as_get(S.lost[i])->size_kb;
    return kb;
}

/* install them one after the other (like "Install all", but it goes on past
 * one that fails: a program Debian no longer has must not stop the others) */
static void reinstall_start(void)
{
    if (!S.nlost) return;
    memcpy(S.queue, S.lost, (size_t)S.nlost * sizeof S.queue[0]);
    S.queue_total = S.nlost;
    S.queue_done = 0;
    S.reinstall = 1;
    S.failed = 0;
    S.failed_names[0] = S.failed_why[0] = '\0';
    S.detail = -1;
    start_job(JOB_INSTALL, as_get(S.queue[0])->name);
}

static void reinstall_battery_answer(int yes, void *ctx)
{
    (void)ctx;
    if (yes && S.timer && S.state == ST_REINSTALL) reinstall_start();
}

/* A on the question (the battery first, as for one program) */
static void ask_reinstall(void)
{
    int pct = hw_battery_percent();
    if (pct >= 0 && pct < LOW_BATTERY && !hw_battery_charging())
        nz_confirm("Battery is low. Plug in the charger before installing.\nInstall anyway?", reinstall_battery_answer, NULL);
    else reinstall_start();
}

/* Y on the question: the helper empties its list (each program can still be
 * installed from the store as usual) */
static void forget_lost(void)
{
    bgjob_poll(&forget_job);                         /* (an earlier one has ended by now) */
    if (bgjob_start(&forget_job, "sh " APPS_SH " forget-lost", FORGET_LOG) != 0) {
        ui_toast("Could not start the App Store helper");
        return;
    }
    S.nlost = 0;
    ui_toast("The App Store won't ask again");
    to_list();
}

/* one program of "Install again" has ended (done: it said DONE). A failure is
 * noted and the next one goes on; after the last one, what came of it */
static void reinstall_next(int done)
{
    const AsEntry *e = as_get(S.queue[S.queue_done]);
    if (!done || S.error[0]) {
        size_t k = strlen(S.failed_names);
        if (k + strlen(S.name) + 3 < sizeof S.failed_names)
            snprintf(S.failed_names + k, sizeof S.failed_names - k, "%s%s", k ? ", " : "", S.name);
        if (!S.failed_why[0])                        /* (the first reason: often the same for all) */
            snprintf(S.failed_why, sizeof S.failed_why, "%s",
                     S.error[0] ? S.error : "It stopped without an answer. Details are in nzeus/appstore/last.log.");
        S.failed++;
    } else {
        as_home_load();                              /* (its tile, as after any install) */
        if (e && !e->nzapp) as_home_add(S.name);
        home_refresh();
    }
    remove(JOB_INFO);
    if (S.queue_done + 1 < S.queue_total) {
        S.queue_done++;
        start_job(JOB_INSTALL, as_get(S.queue[S.queue_done])->name);
        return;
    }
    S.state = ST_DONE;
    S.prog = -1;
    start_status();                                  /* what is installed now (and what is still missing) */
}

/* the details page's text */
static void details_text(const AsEntry *e, char *s, size_t n)
{
    char size[24];
    if (e->old) {
        snprintf(s, n, "%s", tr("This program is no longer in the App Store list: an update took it out, "
                                "so it may not work on this console.\n\nPress Y to remove it."));
        return;
    }
    size_text(e->size_kb, size, sizeof size);
    if (e->nzapp) {                                  /* not from Debian: say whose it is, and its license */
        int k = snprintf(s, n, tr("%s\n\nBy %s, a community developer (not part of Debian or NZEUS Deck)\n"
                                  "License %s   Version %s (tested on the console)   %s"),
                         e->summary, e->author, e->license, e->version, size);
        if (k < 0 || (size_t)k >= n) return;
        if (e->category == AS_CAT_GAMES) {
            NzAppInfo ai;
            if (e->installed && nzapps_read(e->name, &ai) == 0 && ai.system[0])
                k += snprintf(s + k, n - k, tr("\n\nYour games go in:  %s/%s\nBIOS files (if needed):  %s"),
                              nzapps_roms_dir(), ai.system, nzapps_bios_dir());
            else
                k += snprintf(s + k, n - k, tr("\n\nYour games go in:  %s/<system>\nBIOS files (if needed):  %s"),
                              nzapps_roms_dir(), nzapps_bios_dir());
        }
        if (k < 0 || (size_t)k >= n) return;
        int parts[PARTS_MAX], np = parts_of(e, parts), have = 0;
        for (int i = 0; i < np; i++) have += as_get(parts[i])->installed;
        if (np) k += snprintf(s + k, n - k, tr("\n\n%s: %d of %d installed"),
                              tr(e->category == AS_CAT_GAMES ? "Emulators" : "Parts"), have, np);
        if (k < 0 || (size_t)k >= n) return;
        if (e->installed && e->newer)
            snprintf(s + k, n - k, "%s", tr("\n\nA newer version was tested. Press {accept} to update."));
        else if (e->installed)
            snprintf(s + k, n - k, tr("\n\nInstalled. %s"), tr(as_home_has(e->name) ? "On the Home screen." : "Hidden from the Home screen."));
        return;
    }
    int k = snprintf(s, n, tr("%s\n\n%s\n\nSize %s     Version %s     %s"),
                     e->summary,
                     tr(e->tested ? "Tested: tried on a real NZEUS Deck." :
                                    "Should run: a Debian program for this console, not tried on one yet."),
                     size, e->version, tr(as_category_name(e->category)));
    if (k < 0 || (size_t)k >= n) return;
    if (e->is_lib)
        snprintf(s + k, n - k, tr("\n\nUse it in Python:  import %s"), e->command);
    else if (e->deck_part)                           /* (MPlayer: Media's videos; no Home tile) */
        snprintf(s + k, n - k, "\n\n%s", e->installed ?
                 tr("Installed. Media uses it to play your videos: press {accept} to open Media's Videos.") :
                 tr("Media uses it to play your videos full screen (Media > Videos). No graphics chip: "
                    "small videos (up to 640 x 480) play best."));
    else if (e->installed)
        snprintf(s + k, n - k, tr("\n\nInstalled. %s"), tr(as_home_has(e->name) ? "On the Home screen." : "Hidden from the Home screen."));
}

/* the job's step and percent: "Downloading  45%" */
static void progress_text(char *s, size_t n)
{
    static const char *const steps[] = { "Starting", "Getting Debian's list of programs (first time only, about a minute)",
                                         "Downloading", "Installing" };
    if (S.pct >= 0) snprintf(s, n, "%s  %d%%", tr(steps[S.step]), S.pct);
    else snprintf(s, n, "%s...", tr(steps[S.step]));
}

static void show(void)
{
    char s[1400], p[300];
    const AsEntry *e = as_get(S.prog);
    int list = S.state == ST_LIST;
    if (list) lv_obj_clear_flag(S.panes, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(S.panes, LV_OBJ_FLAG_HIDDEN);
    if (list) lv_obj_clear_flag(S.head_bar, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(S.head_bar, LV_OBJ_FLAG_HIDDEN);
    if (list) lv_obj_add_flag(S.msg, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(S.msg, LV_OBJ_FLAG_HIDDEN);
    /* the spinner turns while it waits; the bar shows an install's percent */
    /* (another program's job: job.log is an older job's, so no percent for it) */
    int bar = S.state == ST_INSTALLING && S.kind != JOB_NONE && S.pct >= 0;
    int spin = S.state == ST_CHECKING || S.state == ST_REMOVING || S.state == ST_REPAIRING ||
               (S.state == ST_INSTALLING && !bar);
    if (spin) lv_obj_clear_flag(S.spinner, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(S.spinner, LV_OBJ_FLAG_HIDDEN);
    if (bar) {
        lv_bar_set_value(S.bar, S.pct, LV_ANIM_OFF);
        lv_obj_clear_flag(S.bar, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(S.bar, LV_OBJ_FLAG_HIDDEN);

    switch (S.state) {
    case ST_DETAILS: {
        const AsEntry *pg = as_get(S.detail >= 0 ? S.detail : S.prog);
        if (!pg) break;
        i18n_label(S.title, pg->name);
        details_text(pg, s, sizeof s);
        nz_button_text(S.body, s);                  /* ({accept}: follows Settings > Controls) */
        show_parts(pg);
        break;
    }
    case ST_CHECKING:
        set_words(S.title, "%s", tr("Checking..."));
        if (S.kind == JOB_REMOVE) set_words(S.body, tr("Working out what removing %s involves. This takes about 20 seconds."), S.name);
        else if (S.step == STEP_LISTS) set_words(S.body, "%s", tr("Getting Debian's list of programs. First time only, about a minute."));
        else set_words(S.body, tr("Working out what %s needs. This takes about 30 seconds."), S.name);
        break;
    case ST_INSTALLING:
        if (S.kind == JOB_NONE) {
            set_words(S.title, "%s", tr("Working..."));
            set_words(S.body, "%s", tr("Another install or removal is running. Please wait until it is done."));
            break;
        }
        if (S.updating)
            set_words(S.title, tr("Updating %d of %d: %s..."), S.queue_done + 1, S.queue_total, S.name);
        else if (S.queue_total > 1)
            set_words(S.title, tr("Installing %d of %d: %s..."), S.queue_done + 1, S.queue_total, S.name);
        else set_words(S.title, tr("Installing %s..."), S.name);
        progress_text(p, sizeof p);
        if (S.updating)
            set_words(S.body, tr("%s\n\nKeep the charger in and leave the App Store open until all updates are done."), p);
        else
            set_words(S.body, tr("%s\n\nKeep the charger in. Closing the App Store doesn't stop it."), p);
        break;
    case ST_REMOVING:
        set_words(S.title, tr("Removing %s..."), S.name);
        set_words(S.body, "%s", tr("Please wait until it is done."));
        break;
    case ST_REPAIRING:
        set_words(S.title, "%s", tr("Repairing..."));
        set_words(S.body, "%s", tr("Finishing the interrupted install. Please wait until it is done."));
        break;
    case ST_REINSTALL: {                             /* (after install.bat: see "install again") */
        char names[300], size[24];
        lost_names(names, sizeof names);
        size_text(lost_kb(), size, sizeof size);
        lv_label_set_text_fmt(S.title, "Install your %d program%s again?", S.nlost, S.nlost == 1 ? "" : "s");
        snprintf(s, sizeof s, "NZEUS Deck was installed again (install.bat), which takes away the programs "
                              "added from the App Store: %s.\n\n"
                              "The App Store can put them back, one after the other: about %s to download. "
                              "It needs Wi-Fi. Keep the charger in.\n\n"
                              "Your games, saves and settings were kept.", names, size);
        nz_button_text(S.body, s);
        break;
    }
    case ST_DONE:
        if (S.reinstall) {                           /* "Install again": how many came back */
            int ok = S.queue_total - S.failed;
            if (!S.failed) {
                set_words(S.title, ok == 1 ? tr("Installed again: %d program") : tr("Installed again: %d programs"), ok);
                set_words(S.body, "%s", tr("They are back, and so are their Home screen tiles."));
            } else {
                set_words(S.title, tr("Installed again: %d of %d programs"), ok, S.queue_total);
                snprintf(s, sizeof s, S.failed == 1 ? tr("Could not install: %s\n\n%s\n\nThe App Store offers it again the next time it opens.")
                                                    : tr("Could not install: %s\n\n%s\n\nThe App Store offers them again the next time it opens."),
                         S.failed_names, S.failed_why);
                nz_button_text(S.body, s);
            }
        } else if (S.updating) {
            set_words(S.title, S.queue_total == 1 ? tr("Updated %d program") : tr("Updated %d programs"), S.queue_total);
            set_words(S.body, "%s", tr("The selected updates are installed."));
        } else if (S.kind == JOB_REMOVE) {
            set_words(S.title, tr("Removed: %s"), S.name);
            set_words(S.body, "%s", e && e->deck_part ? tr("Media can't play videos until it is installed again.")
                                                      : tr("Its Home screen tile is gone too."));
        } else if (S.queue_total > 1 && as_get(S.detail)) {
            char label[64];
            app_label(as_get(S.detail), label, sizeof label);
            set_words(S.title, tr("Installed: %d %s"), S.queue_total, tr(parts_word(as_get(S.detail))));
            nz_button_text_fmt(S.body, tr("Press {accept} to open %s."), label);
        } else {
            set_words(S.title, tr("Installed: %s"), S.name);
            NzAppInfo ai;
            const AsEntry *parent = as_get(S.detail);
            char label[64];
            app_label(parent, label, sizeof label);
            if (e && e->is_lib) nz_button_text_fmt(S.body, tr("Use it in Python:  import %s\n\nPress {accept} to open Python."), e->command);
            else if (e && e->deck_part) nz_button_text(S.body, tr("Media can play videos now.\n\nPress {accept} to open Media's Videos."));
            else if (e && e->nzapp && nzapps_read(e->name, &ai) == 0 && !strcmp(ai.type, "hub"))
                nz_button_text(S.body, tr("Next: press {back} and add its emulators on its page (Install all).\n\n"
                                          "Press {accept} to open it. Its tile is on the Home screen, "
                                          "and Settings has an Emulators page."));
            else if (e && e->nzapp && parent && parent != e && parent->installed && nzapps_read(e->name, &ai) == 0)
                nz_button_text_fmt(S.body, tr("%s%s%s%sPress {accept} to open %s."),
                                   ai.system[0] ? tr("Your games for it go in nzeus/games/roms/") : "", ai.system,
                                   ai.system[0] ? tr(" on the SD card.") : "", ai.system[0] ? "\n\n" : "", label);
            else if (e && e->nzapp && nzapps_read(e->name, &ai) == 0 && ai.system[0])
                nz_button_text_fmt(S.body, tr("Copy your own games to the SD card, folder nzeus/games/roms/%s "
                                              "(USB or the Files app).\n\nPress {accept} to open it."), ai.system);
            else nz_button_text(S.body, tr("Press {accept} to open it. It has a tile on the Home screen too."));
        }
        break;
    case ST_ERROR:
        if (S.kind == JOB_REMOVE) set_words(S.title, tr("Could not remove %s"), S.name);
        else if (S.kind == JOB_REPAIR) set_words(S.title, "%s", tr("Could not repair"));
        else set_words(S.title, tr("Could not install %s"), S.name);
        nz_button_text(S.body, tr(S.error));          /* (the helper may say "{back}, then {accept}") */
        break;
    case ST_BROKEN:
        set_words(S.title, "%s", tr("An install was interrupted"));
        nz_button_text(S.body, tr("Press {accept} to repair it. This finishes the install, or undoes it, so programs can be installed again."));
        break;
    case ST_NO_CATALOG:
        set_words(S.title, "%s", tr("App Store"));
        set_words(S.body, "%s", tr("The program list is missing. Update NZEUS Deck to get it back."));
        break;
    default:
        break;
    }
    if (i18n_rtl()) {                                /* Arabic: the title and the text from the right */
        lv_obj_set_style_text_align(S.title, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_align(S.body, LV_TEXT_ALIGN_RIGHT, 0);
    }
    if (S.state != ST_DETAILS) lv_obj_add_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_HIDDEN);
    if (S.state == ST_DETAILS && nzlist_selected(S.parts) > 0 &&
        !lv_obj_has_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_update_layout(S.msg);
        lv_obj_t *title = nzlist_title_obj(S.parts, nzlist_selected(S.parts));
        if (title) lv_obj_scroll_to_view_recursive(lv_obj_get_parent(lv_obj_get_parent(title)), LV_ANIM_OFF);
    } else {
        lv_obj_scroll_to_y(S.msg, 0, LV_ANIM_OFF);
    }
    set_hint();
}

/* back to the lists (from details, done, an error); after a job on a page
 * with parts, back to that page */
static void to_list(void)
{
    int parts[PARTS_MAX];
    S.queue_total = S.queue_done = 0;
    S.reinstall = 0;
    S.updating = 0;
    if (S.broken && !job_running()) S.state = ST_BROKEN;   /* repair first */
    else if (S.detail >= 0 && parts_of(as_get(S.detail), parts)) S.state = ST_DETAILS;
    else { S.state = ST_LIST; S.detail = -1; }
    show();
}

/* ---------------------------------------------------------------- answers */

static void status_done(void)
{
    char *text = read_text(STATUS_LOG);
    S.status_seen = 1;
    if (!text) return;
    S.nlost = 0;
    if (S.status_job.exit_code == 0) {               /* (a failed status says nothing about what's installed) */
        as_set_installed_from_status(text);
        S.broken = has_line(text, "BROKEN");
        read_lost(text);                             /* (what a new system took away) */
    }
    free(text);
    /* status may have forgotten programs removed some other way (Terminal):
     * their Home tiles go now, not only the next time Home shows */
    as_home_load();
    home_refresh();
    refresh_lists();
    if (S.broken && (S.state == ST_LIST || S.state == ST_DETAILS)) {
        /* status takes no lock: while a job runs, wait for it instead of repairing */
        if (job_running()) follow_job();
        else S.state = ST_BROKEN;
    }
    /* after install.bat: "Install your N programs again?", once each time the
     * store opens (never over a repair, a job, or a question already open) */
    if (!S.broken && S.nlost && !S.lost_offered && (S.state == ST_LIST || S.state == ST_DETAILS) &&
        !job_running() && !nzui_active()) {
        S.lost_offered = 1;
        S.state = ST_REINSTALL;
    }
    show();
}

/* a question's answer counts only if the store still shows that program
 * (it may have closed, or moved on to the repair screen, while it asked) */
static int still_asking(void *ctx, int list_too)
{
    return S.timer && S.prog == (int)(intptr_t)ctx &&
           (S.state == ST_DETAILS || (list_too && S.state == ST_LIST));
}

static void install_answer(int yes, void *ctx)
{
    if (yes && still_asking(ctx, 0)) start_job(JOB_INSTALL, S.name);
}

static void remove_answer(int yes, void *ctx);

/* the remove question: "Remove numpy?" and what else goes with it */
static void ask_remove_now(int extra, const char *also)
{
    static char q[600];
    if (extra > 0)            /* (the two %s after the number: English plural endings, "" in Arabic) */
        snprintf(q, sizeof q, tr("Remove %s?\nThis also removes %d other package%s that need%s it: %.120s%s"),
                 S.name, extra, PLURAL(extra), extra == 1 && !i18n_rtl() ? "s" : "", also,
                 strlen(also) > 120 ? "..." : "");
    else if (as_get(S.prog) && as_get(S.prog)->nzapp)
        snprintf(q, sizeof q, tr("Remove %s?\nYour games, BIOS files and saves are kept."), S.name);
    else
        snprintf(q, sizeof q, tr("Remove %s?\nIts Home screen tile goes too."), S.name);
    S.state = ST_DETAILS;
    show();
    nz_confirm(q, remove_answer, (void *)(intptr_t)S.prog);
}

static void plan_done(void)
{
    char line[400], also[300] = "";
    long dl = -1, space = -1;
    int extra = -1;
    S.error[0] = '\0';
    FILE *f = fopen(PLAN_LOG, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = '\0';
            if (!strncmp(line, "DOWNLOAD ", 9)) dl = atol(line + 9);
            else if (!strncmp(line, "SPACE ", 6)) space = atol(line + 6);
            else if (!strncmp(line, "EXTRA ", 6)) extra = atoi(line + 6);
            else if (!strncmp(line, "ALSO ", 5)) snprintf(also, sizeof also, "%.299s", line + 5);
            else if (!strncmp(line, "error ", 6)) set_error(line + 6);
        }
        fclose(f);
    }
    int answered = S.kind == JOB_REMOVE ? extra >= 0 : dl >= 0 && space >= 0;
    if (S.error[0] || !answered) {
        if (!S.error[0]) set_error("No answer from the App Store helper (nzeus-apps.sh).");
        S.state = ST_ERROR;
        show();
        start_status();                              /* (was an install cut off? then B shows Repair) */
        return;
    }
    if (S.kind == JOB_REMOVE) { ask_remove_now(extra, also); return; }
    if (extra < 0) extra = 0;
    /* the question, with what it costs */
    static char q[600];
    char a[24], b[24];
    size_text(dl, a, sizeof a);
    size_text(space, b, sizeof b);
    const AsEntry *e = as_get(S.prog);
    if (e && e->nzapp)
        snprintf(q, sizeof q, tr("%s %s?\nFrom a community developer (%s). It downloads %s and uses %s of the card."),
                 tr(e->installed ? "Update" : "Install"), S.name, e->author, a, b);
    else if (dl == 0 && space == 0)
        snprintf(q, sizeof q, tr("Install %s?\nIt is on the card already: this adds it to the App Store. Keep the charger in."), S.name);
    else if (extra > 0)
        snprintf(q, sizeof q, tr("Install %s?\nIt downloads %s and uses %s of the card, with %d more package%s it needs. Keep the charger in."),
                 S.name, a, b, extra, PLURAL(extra));
    else
        snprintf(q, sizeof q, tr("Install %s?\nIt downloads %s and uses %s of the card. Keep the charger in."), S.name, a, b);
    S.state = ST_DETAILS;
    show();
    nz_confirm(q, install_answer, (void *)(intptr_t)S.prog);
}

/* A = Install / Y = Remove: first ask the helper what it takes (plan or
 * plan-remove), then the question */
static void start_check(int kind)
{
    const AsEntry *e = as_get(S.prog);
    char cmd[200];
    if (!e) return;
    S.kind = kind;
    snprintf(S.name, sizeof S.name, "%s", e->name);
    S.step = STEP_NONE;
    if (!safe_name(e->name)) { set_error("That is not a program name."); S.state = ST_ERROR; show(); return; }
    snprintf(cmd, sizeof cmd, "sh " APPS_SH " %s %s", kind == JOB_REMOVE ? "plan-remove" : "plan", e->name);
    if (bgjob_start(&S.plan_job, cmd, PLAN_LOG) != 0) {
        set_error("Could not start the App Store helper (is nzeus-apps.sh on the card?)");
        S.state = ST_ERROR;
    } else S.state = ST_CHECKING;
    show();
}

static void battery_answer(int yes, void *ctx)
{
    if (yes && still_asking(ctx, 0)) start_check(JOB_INSTALL);
}

/* the first status answer (is an install half-done?) must come before any
 * install or remove starts; 1 = it has come */
static int status_known(void)
{
    if (!S.status_seen) ui_toast("One moment: checking what is installed");
    return S.status_seen;
}

static void ask_install(void)
{
    int pct = hw_battery_percent();
    if (!status_known()) return;
    if (pct >= 0 && pct < LOW_BATTERY && !hw_battery_charging())
        nz_confirm(tr("Battery is low. Plug in the charger before installing.\nInstall anyway?"), battery_answer, (void *)(intptr_t)S.prog);
    else start_check(JOB_INSTALL);
}

/* Updates include ordinary programs and parts, across all categories. */
static int updatable_count(void)
{
    int n = 0;
    for (int i = 0; i < as_count(); i++) {
        const AsEntry *e = as_get(i);
        if (e && e->installed && e->newer) n++;
    }
    return n;
}

static void update_all_answer(int yes, void *ctx)
{
    (void)ctx;
    if (!yes || !S.timer || S.state != ST_LIST || !S.on_progs || S.cat != AS_CAT_INSTALLED || S.broken || !S.status_seen) return;
    S.queue_total = S.queue_done = 0;
    for (int i = 0; i < as_count(); i++) {
        const AsEntry *e = as_get(i);
        if (e && e->installed && e->newer) S.queue[S.queue_total++] = i;
    }
    if (!S.queue_total) { show(); return; }
    S.updating = 1;
    S.detail = -1;
    start_job(JOB_INSTALL, as_get(S.queue[0])->name);
}

static void ask_update_all(void)
{
    static char q[256];
    int n = updatable_count();
    int pct = hw_battery_percent();
    if (!n || !status_known()) return;
    if (S.broken) { S.state = ST_BROKEN; show(); return; }
    if (pct >= 0 && pct < LOW_BATTERY && !hw_battery_charging())
        snprintf(q, sizeof q, n == 1 ? tr("Battery is low. Plug in the charger before updating %d program.\nUpdate anyway?") : tr("Battery is low. Plug in the charger before updating %d programs.\nUpdate anyway?"), n);
    else
        snprintf(q, sizeof q, n == 1 ? tr("Update %d program? Keep the charger in.") : tr("Update %d programs? Keep the charger in."), n);
    nz_confirm(q, update_all_answer, NULL);
}

/* "Install all": every part of the page's app that is not installed, one after the other */
static void install_all_answer(int yes, void *ctx)
{
    if (!yes || !S.timer || S.state != ST_DETAILS || S.detail != (int)(intptr_t)ctx) return;
    S.queue_total = missing_parts(as_get(S.detail), S.queue, NULL);
    S.queue_done = 0;
    if (S.queue_total > 0) start_job(JOB_INSTALL, as_get(S.queue[0])->name);
}

static void ask_install_all(void)
{
    static char q[600];
    int miss[PARTS_MAX];
    long kb = 0;
    const AsEntry *pg = as_get(S.detail);
    int m = pg ? missing_parts(pg, miss, &kb) : 0;
    char size[24];
    if (!m || !status_known()) return;
    size_text(kb, size, sizeof size);
    snprintf(q, sizeof q, tr("Install all %d %s?\nFrom a community developer (%s). About %s. Keep the charger in."),
             m, tr(parts_word(pg)), pg->author, size);
    nz_confirm(q, install_all_answer, (void *)(intptr_t)S.detail);
}

static void remove_answer(int yes, void *ctx)
{
    const AsEntry *e = as_get(S.prog);
    if (yes && e && still_asking(ctx, 1)) start_job(JOB_REMOVE, e->name);
}

/* Y: remove, only what the store installed (first what else would go, then it asks) */
static void ask_remove(void)
{
    const AsEntry *e = as_get(S.prog);
    if (!e) return;
    if (!e->installed) { ui_toast("Only programs installed by the App Store can be removed"); return; }
    if (!status_known()) return;
    start_check(JOB_REMOVE);
}

/* A on an installed program: open it (a Python library: the Python app) */
static void open_program(const AsEntry *e)
{
    if (e->old) ui_toast("This program is no longer in the App Store list. Y removes it.");
    else if (e->is_lib) ui_open_app(APP_PYTHON);
    else if (e->deck_part) app_media_open_videos();  /* (MPlayer: the app that uses it) */
    else if (e->nzapp) nzapps_open(e->name);         /* its games list, then it runs full screen */
    else app_runprog_open_fit(e->command, e->keys, e->category == AS_CAT_GAMES);   /* games fit the screen */
}

static void search_answer(const char *text, void *ctx)
{
    (void)ctx;
    int one;
    if (!S.timer || !text || !*text) return;
    if (!as_search(text, &one, 1)) {
        char msg[200];
        snprintf(msg, sizeof msg, tr("Nothing found for \"%.40s\""), text);
        ui_toast(msg);
        return;
    }
    snprintf(S.search, sizeof S.search, "%.40s", text);
    S.cat = CAT_SEARCH;
    build_categories();
    load_category(CAT_SEARCH);
    S.on_progs = nzlist_count(S.right) > 0;
    mark_focus();
    show();
}

/* ---------------------------------------------------------------- the app */

/* has the plan said "STEP lists" (Debian's list first, about a minute)? */
static int plan_says_lists(void)
{
    char line[64];
    int found = 0;
    FILE *f = fopen(PLAN_LOG, "r");
    if (!f) return 0;
    while (!found && fgets(line, sizeof line, f)) found = !strncmp(line, "STEP lists", 10);
    fclose(f);
    return found;
}

static void tick(lv_timer_t *t)
{
    (void)t;
    if (bgjob_running(&forget_job)) bgjob_poll(&forget_job);    /* ("Don't ask again": nothing to show) */
    if (bgjob_running(&S.status_job) && bgjob_poll(&S.status_job) == 0) status_done();
    if (S.state == ST_CHECKING) {
        if (bgjob_poll(&S.plan_job) == 0) plan_done();
        else if (S.step != STEP_LISTS && plan_says_lists()) { S.step = STEP_LISTS; show(); }
    }
    if (is_working(S.state)) {
        if (job_running()) {                         /* redraw only when something changed */
            int step = S.step, pct = S.pct;
            read_job_log();
            if (step != S.step || pct != S.pct) show();
        } else { finish_job(); show(); }
    }
}

static lv_obj_t *column(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_width(o, LV_PCT(100));
    lv_obj_set_flex_grow(o, 1);
    return o;
}

/* the lists and the bar above them for the language in use (Arabic: from the right) */
static void set_direction(void)
{
    int rtl = i18n_rtl();
    nzlist_set_rtl(S.left, rtl);
    nzlist_set_rtl(S.right, rtl);
    nzlist_set_rtl(S.parts, rtl);
    /* the two lists: categories on the left (English) or on the right (Arabic, mirrored) */
    lv_obj_set_flex_flow(S.panes, rtl ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
    lv_obj_align(S.head, rtl ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, rtl ? -12 : 12, 0);
    lv_obj_align(S.page_lbl, rtl ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, rtl ? 12 : -12, 0);
    if (!rtl) {                                      /* (English again: from the left, as before) */
        lv_obj_remove_local_style_prop(S.title, LV_STYLE_TEXT_ALIGN, 0);
        lv_obj_remove_local_style_prop(S.body, LV_STYLE_TEXT_ALIGN, 0);
    }
}

/* The language changed (or, in Arabic, the theme): every word again, in the same place */
static void words_changed(void)
{
    if (!S.timer) return;                            /* (the store is not open) */
    set_direction();
    S.parts_for = -1;                                /* (the parts rows: made again) */
    if (S.idx) refresh_lists();
    show();
}

/* the program to show first when the store opens (app_appstore_open_program); "" = none */
static char wanted[64];

/* Show program `name`'s page, if the list knows it and nothing else is on screen
 * (an install or a repair in progress stays). wanted is used up either way. */
static void show_wanted(void)
{
    int i = wanted[0] ? as_find(wanted) : -1;
    wanted[0] = 0;
    if (i < 0 || (S.state != ST_LIST && S.state != ST_DETAILS)) return;
    S.prog = S.detail = i;
    nzlist_select(S.parts, 0);
    lv_obj_scroll_to_y(S.msg, 0, LV_ANIM_OFF);
    S.state = ST_DETAILS;
}

void app_appstore_open_program(const char *name)
{
    snprintf(wanted, sizeof wanted, "%s", name ? name : "");
    if (S.timer) { show_wanted(); show(); }          /* the store is open already: just go there */
    ui_open_app(APP_APPSTORE);                       /* (create() shows it when it opens) */
}

static void create(NzApp *a, lv_obj_t *root)
{
    (void)a;
    memset(&S, 0, sizeof S);
    S.prog = -1;
    S.detail = -1;
    S.parts_for = -1;
    S.all_row = -1;
    S.cat = -1;
    th_add(root, TS_SCREEN);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);

    /* the bar above the lists: the category and its page */
    S.head_bar = th_box(root, TS_BAR);
    lv_obj_set_size(S.head_bar, LV_PCT(100), 26);
    S.head = th_label(S.head_bar, "", TS_TEXT);
    lv_obj_align(S.head, LV_ALIGN_LEFT_MID, 12, 0);
    S.page_lbl = th_label(S.head_bar, "", TS_SMALL);
    lv_obj_align(S.page_lbl, LV_ALIGN_RIGHT_MID, -12, 0);

    /* the two lists side by side */
    S.panes = column(root);
    lv_obj_set_flex_flow(S.panes, LV_FLEX_FLOW_ROW);
    S.left = nzlist_create(S.panes, 0);
    lv_obj_set_size(nzlist_obj(S.left), LEFT_W, LV_PCT(100));
    th_add(nzlist_obj(S.left), TS_BAR);              /* (a little darker: it is the side list) */
    S.right = nzlist_create(S.panes, 0);
    lv_obj_set_height(nzlist_obj(S.right), LV_PCT(100));
    lv_obj_set_flex_grow(nzlist_obj(S.right), 1);

    /* the page for details, questions' answers and progress */
    S.msg = column(root);
    lv_obj_set_flex_flow(S.msg, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(S.msg, 16, 0);
    lv_obj_set_style_pad_row(S.msg, 12, 0);
    S.title = th_label(S.msg, "", TS_HEADING);
    lv_obj_set_width(S.title, LV_PCT(100));
    lv_label_set_long_mode(S.title, LV_LABEL_LONG_DOT);
    S.body = th_label(S.msg, "", TS_TEXT);
    lv_obj_set_width(S.body, LV_PCT(100));
    lv_label_set_long_mode(S.body, LV_LABEL_LONG_WRAP);
    S.parts = nzlist_create(S.msg, 0);               /* (a page with parts: the program and its parts) */
    lv_obj_set_width(nzlist_obj(S.parts), LV_PCT(100));
    lv_obj_set_height(nzlist_obj(S.parts), LV_SIZE_CONTENT);
    lv_obj_clear_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(S.msg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_HIDDEN);
    S.bar = lv_bar_create(S.msg);
    lv_bar_set_range(S.bar, 0, 100);
    lv_obj_set_size(S.bar, LV_PCT(100), 12);
    th_add(S.bar, TS_BTN);
    th_add_to(S.bar, TS_BTN_ACCENT, LV_PART_INDICATOR);
    S.spinner = lv_spinner_create(S.msg, 1000, 60);  /* one turn a second, a 60 degree arc */
    lv_obj_remove_style_all(S.spinner);              /* a plain ring in the theme's colours */
    th_add(S.spinner, TS_ARC);
    th_add_to(S.spinner, TS_ARC_IND, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(S.spinner, 4, 0);
    lv_obj_set_style_arc_width(S.spinner, 4, LV_PART_INDICATOR);
    lv_obj_clear_flag(S.spinner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(S.spinner, 32, 32);

    S.hint_bar = th_box(root, TS_BAR);
    lv_obj_set_size(S.hint_bar, LV_PCT(100), 26);
    S.timer = lv_timer_create(tick, 300, NULL);
    set_direction();
    i18n_on_change(words_changed);                   /* (once: it is kept) */

    /* the list of programs (read once, freed on close) */
    if (as_load() < 0) { S.state = ST_NO_CATALOG; show(); return; }
    S.idx = malloc((as_count() > 0 ? as_count() : 1) * sizeof *S.idx);
    S.queue = malloc((as_count() > QUEUE_MAX ? as_count() : QUEUE_MAX) * sizeof *S.queue);
    if (!S.idx || !S.queue) { free(S.idx); free(S.queue); S.idx = S.queue = NULL; as_free(); S.state = ST_NO_CATALOG; show(); return; }
    as_home_load();
    load_category(build_categories());

    if (job_running()) follow_job();                 /* opened again during an install */
    else {
        if (access(JOB_INFO, F_OK) == 0) finish_job();   /* a job ended while the store was closed */
        else start_status();
    }
    show_wanted();                                   /* (Home's Retro Games tile: its page) */
    show();
}

static int key_list(int k)
{
    NzList *l = S.on_progs ? S.right : S.left;
    /* Arabic: the lists are mirrored (the programs on the left), so LEFT and RIGHT swap */
    if (i18n_rtl() && (k == NZ_KEY_LEFT || k == NZ_KEY_RIGHT)) k = k == NZ_KEY_LEFT ? NZ_KEY_RIGHT : NZ_KEY_LEFT;
    switch (k) {
    case NZ_KEY_LEFT:
        S.on_progs = 0;
        mark_focus();
        set_hint();
        return 1;
    case NZ_KEY_RIGHT:
        if (nzlist_count(S.right)) { S.on_progs = 1; mark_focus(); set_hint(); }
        return 1;
    case NZ_KEY_L: case NZ_KEY_R: {                  /* the last / next page */
        int page = S.page + (k == NZ_KEY_R ? 1 : -1);
        if (page >= 0 && page * PAGE < S.nidx) { S.page = page; fill_page(0); }
        return 1;
    }
    case NZ_KEY_A:
        if (!S.on_progs) { if (nzlist_count(S.right)) { S.on_progs = 1; mark_focus(); set_hint(); } return 1; }
        S.detail = S.prog = selected_program();
        nzlist_select(S.parts, 0);
        lv_obj_scroll_to_y(S.msg, 0, LV_ANIM_OFF);
        if (S.prog >= 0) { S.state = ST_DETAILS; show(); }
        return 1;
    case NZ_KEY_X:
        nz_prompt(tr("Search for a program"), S.search, search_answer, NULL);
        return 1;
    case NZ_KEY_Y:
        if (S.on_progs && S.cat == AS_CAT_INSTALLED && S.status_seen && !S.broken && updatable_count())
            ask_update_all();
        else if (S.on_progs) { S.prog = selected_program(); S.detail = -1; ask_remove(); }
        return 1;
    case NZ_KEY_UP: case NZ_KEY_DOWN:
        nzlist_key(l, k);
        if (l == S.left) {                           /* another category: its programs */
            int c = S.cats[nzlist_selected(S.left)];
            if (c != S.cat) load_category(c);
        }
        return 1;
    default:
        return 0;                                    /* B: the app closes */
    }
}

static int key(NzApp *a, int k)
{
    (void)a;
    const AsEntry *e = as_get(S.prog);
    switch (S.state) {
    case ST_LIST:
        return key_list(k);
    case ST_DETAILS:
        if (!e) { S.state = ST_LIST; show(); return 1; }
        if (k == NZ_KEY_A && all_row_chosen()) ask_install_all();
        else if (k == NZ_KEY_A) { if (e->installed && !e->newer) open_program(e); else ask_install(); }
        else if (k == NZ_KEY_Y) ask_remove();
        else if (k == NZ_KEY_X && e->installed && !e->is_lib && !e->deck_part && !e->old) {   /* Hide from Home / Show on Home */
            if (as_home_has(e->name)) as_home_remove(e->name); else as_home_add(e->name);
            home_refresh();
            show();
        } else if ((k == NZ_KEY_UP || k == NZ_KEY_DOWN) &&
                   !lv_obj_has_flag(nzlist_obj(S.parts), LV_OBJ_FLAG_HIDDEN) && nzlist_count(S.parts) > 1) {
            nzlist_key(S.parts, k);
            show();
        } else if (k == NZ_KEY_UP || k == NZ_KEY_DOWN) {
            lv_obj_scroll_by(S.msg, 0, k == NZ_KEY_UP ? 60 : -60, LV_ANIM_OFF);
        } else if (k == NZ_KEY_B) { S.detail = -1; to_list(); }
        return 1;
    case ST_CHECKING:
        if (k == NZ_KEY_B) { bgjob_stop(&S.plan_job); S.state = ST_DETAILS; show(); }
        return 1;
    case ST_INSTALLING: case ST_REMOVING: case ST_REPAIRING:   /* never half-way: wait for it */
        if (k == NZ_KEY_B)
            ui_toast(S.state == ST_REMOVING ? "Removing - please wait until it is done" :
                     S.state == ST_REPAIRING ? "Repairing - please wait until it is done" :
                                               "Installing - please wait until it is done");
        return 1;
    case ST_REINSTALL:
        if (k == NZ_KEY_A) ask_reinstall();          /* Install again */
        else if (k == NZ_KEY_Y) forget_lost();       /* Don't ask again */
        else if (k == NZ_KEY_B) to_list();           /* Not now (asked again the next time the store opens) */
        return 1;
    case ST_DONE:
        if (S.reinstall || S.updating) {             /* a batch: back to the list */
            if (k == NZ_KEY_A || k == NZ_KEY_B) to_list();
            return 1;
        }
        if (k == NZ_KEY_A && S.kind == JOB_INSTALL && e) {
            /* a part of an app (an emulator): A opens the app it belongs to */
            const AsEntry *parent = as_get(S.detail);
            if (parent && parent != e && parent->installed && parent->nzapp) open_program(parent);
            else open_program(e);
        }
        else if (k == NZ_KEY_A || k == NZ_KEY_B) to_list();
        return 1;
    case ST_ERROR:
        if (k == NZ_KEY_A || k == NZ_KEY_B) to_list();
        return 1;
    case ST_BROKEN:
        if (k == NZ_KEY_A) { start_job(JOB_REPAIR, ""); return 1; }
        return k != NZ_KEY_B;                        /* B: the app closes */
    default:
        return k != NZ_KEY_B;                        /* (no list) B: the app closes */
    }
}

static void destroy(NzApp *a)
{
    (void)a;
    if (S.timer) lv_timer_del(S.timer);
    bgjob_stop(&S.status_job);
    bgjob_stop(&S.plan_job);                         /* (a check can stop; an install can't) */
    nzlist_free(S.left);
    nzlist_free(S.right);
    nzlist_free(S.parts);
    free(S.idx);
    free(S.queue);
    as_free();                                       /* the list's memory goes back */
    memset(&S, 0, sizeof S);
    wanted[0] = 0;                                   /* (not used: the store had no list) */
}

/* for tests */
int app_appstore_state(void) { return S.state; }
int app_appstore_bar(void) { return S.bar && !lv_obj_has_flag(S.bar, LV_OBJ_FLAG_HIDDEN) ? lv_bar_get_value(S.bar) : -1; }
int app_appstore_category(void) { return S.cat; }
int app_appstore_rows(void) { return S.right ? nzlist_count(S.right) : 0; }
const char *app_appstore_title(void)                /* (Arabic: in reading order) */
{
    if (!S.head) return "";
    return i18n_label_text(S.state == ST_LIST ? S.head : S.title);
}
const char *app_appstore_text(void)
{
    if (!S.body) return "";
    return i18n_label_text(S.state == ST_LIST ? S.page_lbl : S.body);
}
const char *app_appstore_part_row(int i)         /* a details page's row i: "name  state", "" = none */
{
    static char t[200];
    lv_obj_t *n = S.parts ? nzlist_title_obj(S.parts, i) : NULL, *r = S.parts ? nzlist_right_obj(S.parts, i) : NULL;
    snprintf(t, sizeof t, "%s  %s", n ? lv_label_get_text(n) : "", r ? lv_label_get_text(r) : "");
    return n ? t : "";
}
const char *app_appstore_target(void) { const AsEntry *e = as_get(S.prog); return e ? e->name : ""; }   /* the row the buttons act on */
const char *app_appstore_row_sub(int i)          /* row i's line under its name */
{
    lv_obj_t *t = S.right ? nzlist_sub_obj(S.right, i) : NULL;
    return t ? lv_label_get_text(t) : "";
}

/* tests: where things are on the screen. The categories' list (0) or the
 * programs' list (1); program row i's parts: 0 its icon, 1 its name and the
 * line under it, 2 its size on the side */
lv_obj_t *app_appstore_list_obj(int programs)
{
    NzList *l = programs ? S.right : S.left;
    return l ? nzlist_obj(l) : NULL;
}
lv_obj_t *app_appstore_row_part(int i, int part)
{
    if (!S.right) return NULL;
    if (part == 0) return nzlist_icon_obj(S.right, i);
    if (part == 2) return nzlist_right_obj(S.right, i);
    lv_obj_t *t = nzlist_title_obj(S.right, i);
    return t ? lv_obj_get_parent(t) : NULL;
}

const char *app_appstore_row(int i)
{
    lv_obj_t *t = S.right ? nzlist_title_obj(S.right, i) : NULL, *r = S.right ? nzlist_right_obj(S.right, i) : NULL;
    snprintf(S.rowtext, sizeof S.rowtext, "%s  %s", t ? lv_label_get_text(t) : "", r ? lv_label_get_text(r) : "");
    return S.rowtext;
}

NzApp app_appstore = {
    .id = APP_APPSTORE, .title = "App Store", .icon = ICON_STORE,
    .create = create, .key = key, .destroy = destroy,
};
