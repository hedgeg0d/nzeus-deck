/* nzapps.c - opening NZEUS apps (see nzapps.h and docs/GAMES-APPS.md): find
 * the app's description, list the user's games for it, start it full screen. */
#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "hw.h"                 /* hw_fullscreen_run */
#include "nzapps.h"
#include "nzui.h"
#include "settings.h"           /* NZ_DIR */
#include "theme.h"              /* the colours handed to the games (NZ_UI) */
#include "ui.h"                 /* ui_toast */

#define MAX_GAMES   32          /* the game list shows at most this many (A to Z) */
#define MAX_ARGS    16

/* ---------------------------------------------------------------- where things live */
/* (the same as at the top of core/deck-modern/nzeus-apps.sh: change both together) */
#define GAMES_HOME_DEFAULT NZ_DIR "/games"           /* = /data/nzeus/deck/nzeus/games on the console */
#define SD_GAMES_DEFAULT   "/sdcard/nzeus/games"     /* the card's big FAT partition */
#define NZAPP_DIR_DEFAULT  "/data/nzeus/nzapps"

static const char *env_or(const char *name, const char *dflt)
{
    const char *v = getenv(name);
    return v && *v ? v : dflt;
}

static const char *joined(char *buf, size_t n, const char *a, const char *b)
{
    snprintf(buf, n, "%s/%s", a, b);
    return buf;
}

const char *nzapps_games_home(void) { return env_or("NZ_GAMES_HOME", GAMES_HOME_DEFAULT); }
const char *nzapps_dir(void) { return env_or("NZ_NZAPP_DIR", NZAPP_DIR_DEFAULT); }
const char *nzapps_cores_dir(void) { static char b[300]; return joined(b, sizeof b, nzapps_games_home(), "cores"); }
const char *nzapps_saves_dir(void) { static char b[300]; return joined(b, sizeof b, nzapps_games_home(), "saves"); }
const char *nzapps_roms_dir(void) { static char b[300]; return joined(b, sizeof b, env_or("NZ_SD_GAMES", SD_GAMES_DEFAULT), "roms"); }
const char *nzapps_bios_dir(void) { static char b[300]; return joined(b, sizeof b, env_or("NZ_SD_GAMES", SD_GAMES_DEFAULT), "bios"); }

/* ---------------------------------------------------------------- the description */

/* a name or path from the description: no "/" at the start, no "..", nothing
 * odd (the helper checked the same when it installed it) */
static int safe_part(const char *s, int slash_ok)
{
    if (!*s || *s == '/' || strstr(s, "..")) return 0;
    for (; *s; s++) {
        char c = *s;
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '_' || c == '-' || c == '.' || c == '+' || (slash_ok && c == '/');
        if (!ok) return 0;
    }
    return 1;
}

static int read_in(const char *dir, const char *name, NzAppInfo *a)
{
    char path[512], line[300];
    memset(a, 0, sizeof *a);
    snprintf(path, sizeof path, "%s/%s/nzeus-app.txt", dir, name);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    static const struct { const char *key; size_t off, size; } keys[] = {
        { "name=", offsetof(NzAppInfo, name), sizeof a->name },
        { "version=", offsetof(NzAppInfo, version), sizeof a->version },
        { "title=", offsetof(NzAppInfo, title), sizeof a->title },
        { "type=", offsetof(NzAppInfo, type), sizeof a->type },
        { "run=", offsetof(NzAppInfo, run), sizeof a->run },
        { "settings=", offsetof(NzAppInfo, settings), sizeof a->settings },
        { "files=", offsetof(NzAppInfo, files), sizeof a->files },
        { "system=", offsetof(NzAppInfo, system), sizeof a->system },
        { "license=", offsetof(NzAppInfo, license), sizeof a->license },
    };
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        for (size_t k = 0; k < sizeof keys / sizeof keys[0]; k++) {
            size_t n = strlen(keys[k].key);
            char *dst = (char *)a + keys[k].off;
            if (!strncmp(line, keys[k].key, n) && !dst[0]) snprintf(dst, keys[k].size, "%s", line + n);
        }
    }
    fclose(f);
    snprintf(a->dir, sizeof a->dir, "%s/%s", dir, name);
    if (!a->type[0]) snprintf(a->type, sizeof a->type, "app");
    char prog[256];
    snprintf(prog, sizeof prog, "%s", a->run);
    prog[strcspn(prog, " ")] = '\0';
    if (strcmp(a->name, name)) return -1;
    if (strcmp(a->type, "core") && !safe_part(prog, 1)) return -1;      /* (a core has no program) */
    if (a->system[0] && !safe_part(a->system, 0)) return -1;
    return 0;
}

int nzapps_read(const char *name, NzAppInfo *a)
{
    if (!name || !safe_part(name, 0)) { memset(a, 0, sizeof *a); return -1; }
    const char *dirs[3] = { nzapps_games_home(), nzapps_cores_dir(), nzapps_dir() };
    for (int i = 0; i < 3; i++)
        if (read_in(dirs[i], name, a) == 0) return 0;
    return -1;
}

int nzapps_games_app(NzAppInfo *info)
{
    NzAppInfo a;
    DIR *d = opendir(nzapps_games_home());
    if (!d) return 0;
    struct dirent *de;
    int found = 0;
    while (!found && (de = readdir(d))) {
        if (de->d_name[0] == '.' || !safe_part(de->d_name, 0)) continue;
        found = read_in(nzapps_games_home(), de->d_name, &a) == 0 && !strcmp(a.type, "hub");
    }
    closedir(d);
    if (found && info) *info = a;
    return found;
}

/* ---------------------------------------------------------------- starting it */

static NzAppInfo app;                        /* the app being opened */
static char games[MAX_GAMES][600];           /* its games: paths under ROMS/SYSTEM */
static char labels[MAX_GAMES][40];           /* ... as the list shows them */
static int ngames;

/* start app full screen: its program, then the words of `words` ({file} = the
 * game at games[g]; g < 0: no file). It gets the games folders in NZ_GAMES_*,
 * and HOME = its saves folder (for a player: SAVES/SYSTEM) */
static void start(const char *words, int g)
{
    char prog[600], home[340], file[1300], buf[300], *save = NULL;
    char roms[340], bios[340], saves[340], cores[340], ui[120];
    const char *argv[MAX_ARGS + 8];
    int n = 0;
    if (app.system[0]) snprintf(home, sizeof home, "HOME=%s/%s", nzapps_saves_dir(), app.system);
    else snprintf(home, sizeof home, "HOME=%s", nzapps_saves_dir());
    snprintf(roms, sizeof roms, "NZ_GAMES_ROMS=%s", nzapps_roms_dir());
    snprintf(bios, sizeof bios, "NZ_GAMES_BIOS=%s", nzapps_bios_dir());
    snprintf(saves, sizeof saves, "NZ_GAMES_SAVES=%s", nzapps_saves_dir());
    snprintf(cores, sizeof cores, "NZ_GAMES_CORES=%s", nzapps_cores_dir());
    /* the Deck's colours for the games' own menus (the emulators' common/gameui.c reads
     * NZ_UI; without it they draw in their built-in green) */
    const NzTheme *t = theme();
    snprintf(ui, sizeof ui, "NZ_UI=%06x %06x %06x %06x %06x %06x %06x %06x %d",
             (unsigned)(t->bg & 0xffffff), (unsigned)(t->surface & 0xffffff), (unsigned)(t->surface_hi & 0xffffff),
             (unsigned)(t->border & 0xffffff), (unsigned)(t->accent & 0xffffff), (unsigned)(t->on_accent & 0xffffff),
             (unsigned)(t->text & 0xffffff), (unsigned)(t->muted & 0xffffff), t->radius);
    if (g >= 0) snprintf(file, sizeof file, "%s/%s/%s", nzapps_roms_dir(), app.system, games[g]);
    mkdir(nzapps_games_home(), 0755);                /* (its saves folder must be there) */
    mkdir(nzapps_saves_dir(), 0755);
    if (app.system[0]) { char d[340]; snprintf(d, sizeof d, "%s/%s", nzapps_saves_dir(), app.system); mkdir(d, 0755); }
    /* env HOME=... NZ_GAMES_...=... <its program> <the words> */
    argv[n++] = "/usr/bin/env";
    argv[n++] = home;
    argv[n++] = roms;
    argv[n++] = bios;
    argv[n++] = saves;
    argv[n++] = cores;
    argv[n++] = ui;
    snprintf(buf, sizeof buf, "%s", app.run);
    char *first = strtok_r(buf, " ", &save);
    if (!first) return;
    snprintf(prog, sizeof prog, "%s/%s", app.dir, first);
    argv[n++] = prog;
    char more[300], *save2 = NULL;
    snprintf(more, sizeof more, "%s", words);
    for (char *w = strtok_r(more, " ", &save2); w && n < MAX_ARGS + 6; w = strtok_r(NULL, " ", &save2)) {
        if (!strcmp(w, "{file}")) { if (g >= 0) argv[n++] = file; }
        else argv[n++] = w;
    }
    argv[n] = NULL;
    if (!hw_fullscreen_run) { ui_toast("This Deck can't start full-screen apps"); return; }
    int rc = hw_fullscreen_run(argv);                /* (the Deck waits; the app has the screen) */
    if (rc < 0) {
        char msg[120];
        snprintf(msg, sizeof msg, "Could not start %s", app.title[0] ? app.title : app.name);
        ui_toast(msg);
    }
}

/* the options after the program in run= ("nzeus-ps1 -iso {file}" -> "-iso {file}") */
static const char *run_options(void)
{
    const char *sp = strchr(app.run, ' ');
    return sp ? sp + 1 : "";
}

/* ---------------------------------------------------------------- the games */

/* does the file name end in one of the app's endings ("files=.cue .iso")? */
static int wanted(const char *file)
{
    char list[sizeof app.files], *save = NULL;
    snprintf(list, sizeof list, "%s", app.files);
    size_t fl = strlen(file);
    for (char *w = strtok_r(list, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        size_t wl = strlen(w);
        if (wl && fl > wl && !strcasecmp(file + fl - wl, w)) return 1;
    }
    return 0;
}

/* collect the games in folder `dir` (`sub` = its path below ROMS/SYSTEM, ""
 * at the top); one folder level down, for discs made of several files */
static void scan(const char *dir, const char *sub, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && ngames < MAX_GAMES) {
        char path[1200], rel[600];
        struct stat st;
        if (de->d_name[0] == '.') continue;
        /* (a name too long to keep whole is left out: a cut-off path would start the wrong file) */
        int np = snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
        int nr = snprintf(rel, sizeof rel, "%s%s%s", sub, sub[0] ? "/" : "", de->d_name);
        if (np < 0 || np >= (int)sizeof path || nr < 0 || nr >= (int)sizeof rel) continue;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth == 0) scan(path, rel, 1); continue; }
        if (S_ISREG(st.st_mode) && wanted(de->d_name)) snprintf(games[ngames++], sizeof games[0], "%s", rel);
    }
    closedir(d);
}

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

static void game_chosen(int c, void *ctx)
{
    (void)ctx;
    if (c >= 0 && c < ngames) start(run_options(), c);
}

int nzapps_game_count(void) { return ngames; }
const char *nzapps_game(int i) { return i >= 0 && i < ngames ? games[i] : ""; }

void nzapps_open(const char *name)
{
    static const char *items[MAX_GAMES];
    static char text[400];
    ngames = 0;
    if (nzapps_read(name, &app) != 0) {
        ui_toast("This app is not installed properly. Remove it and install it again.");
        return;
    }
    if (!strcmp(app.type, "core")) { ui_toast("This is a part of the Games app: open it from there."); return; }
    if (!app.files[0] || !app.system[0]) { start(run_options(), -1); return; }   /* it opens no files */
    char dir[340];
    snprintf(dir, sizeof dir, "%s/%s", nzapps_roms_dir(), app.system);
    scan(dir, "", 0);
    if (!ngames) {
        static const char *const ok[] = { "OK" };
        snprintf(text, sizeof text,
                 "No games yet\n\nCopy your own games (%s) to the SD card, folder nzeus/games/roms/%s, "
                 "with a USB cable or the Files app.\nThe App Store never downloads games or BIOS files.",
                 app.files, app.system);
        nz_menu(text, ok, 1, NULL, NULL);
        return;
    }
    qsort(games, ngames, sizeof games[0], by_name);
    for (int i = 0; i < ngames; i++) {
        const char *base = strrchr(games[i], '/');
        base = base ? base + 1 : games[i];
        if (strlen(base) < sizeof labels[0]) snprintf(labels[i], sizeof labels[0], "%s", base);
        else snprintf(labels[i], sizeof labels[0], "%.34s...", base);
        items[i] = labels[i];
    }
    snprintf(text, sizeof text, "%s: choose a game", app.title[0] ? app.title : app.name);
    nz_menu(text, items, ngames, game_chosen, NULL);
}

void nzapps_open_games_settings(void)
{
    ngames = 0;
    if (!nzapps_games_app(&app)) { ui_toast("The Games app is not installed"); return; }
    start(app.settings, -1);                         /* its program with its settings= options */
}
