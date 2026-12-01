#ifndef NZEUS_APPSTORE_H
#define NZEUS_APPSTORE_H

/* The App Store's list of programs (catalog.tsv) and the Home pages' list of
 * program tiles (home.txt).
 *
 * catalog.tsv (made on the PC by tools/appstore/build_catalog.py, on the
 * console in /usr/local/lib/nzeus/appstore/): a first line
 *     #nzeus-appstore 1 built=YYYY-MM-DD debian=12.15
 * then one program per line, 9 fields split by tabs:
 *     name category kind label size_kb version command keys summary
 * (keys is often empty: two tabs in a row). kind: prog (a program you open),
 * lib (a Python library) or deck (a part a Deck app uses, e.g. MPlayer for
 * Media's videos: no Home tile, its app opens instead). The whole file is read into one
 * block of memory; the entries point into it. Freed by as_free().
 *
 * Which programs the store installed: NZ_DIR/appstore/installed.txt (one name
 * per line, written by core/deck-modern/nzeus-apps.sh). */

/* the store's categories, in the order of the list on screen */
enum { AS_CAT_INSTALLED, AS_CAT_TESTED, AS_CAT_NZEUS, AS_CAT_GAMES, AS_CAT_TOOLS, AS_CAT_INTERNET,
       AS_CAT_PROGRAMMING, AS_CAT_PYTHON, AS_CAT_ELECTRONICS, AS_CAT_SCIENCE,
       AS_CAT_SOUND, AS_CAT_COUNT };

typedef struct {
    const char *name, *summary, *version, *command, *keys;   /* keys: "" or "A=space Y=q" */
    int category, is_lib, tested, size_kb, installed;
    int deck_part;  /* kind "deck": a part of NZEUS Deck's own apps (MPlayer: Media's
                     * videos). No Home tile; "open" opens the app that uses it */
    int old;    /* 1 = installed by the store, but this list no longer has it (an update
                 * took it out): shown under Installed so it can be removed; no command,
                 * so it is never opened and gets no Home tile */
    /* NZEUS apps (not in Debian; nzeus-apps.tsv, spec section 13): from a community
     * developer's pinned release. command = its name (nzapps_open opens it) */
    int nzapp, newer, part;                 /* newer: the owner pinned another version (status NEWER) */
    int order;                        /* an NZEUS app's row in nzeus-apps.tsv */
    const char *author, *license;     /* "" for Debian programs */
    const char *parts;                /* other NZEUS apps that go with this one (the Games app's
                                       * emulators), names split by spaces; "" = none */
} AsEntry;

/* nzeus-apps.tsv: a first line "#nzeus-apps 2", then 10 fields split by tabs:
 *     name arch category version size_kb url sha256 author license summary
 * and an optional 11th, parts: other rows' names, split by spaces, that its
 * page offers to install too (the Games app's emulators). arch is the
 * processor type the download is made for (mipsel, arm64, or all): one row per
 * type, and a console lists only its own. (The helper downloads url and checks
 * sha256; the store shows the rest.) "#nzeus-apps 1" is the older shape without
 * arch: every row is a mipsel download. A damaged row leaves the whole file
 * out: never a half shelf.
 * catalog.tsv is made for one processor type: its first line ends "arch=arm64"
 * (none: mipsel). A list for another type is refused (as_load gives -1). */
const char *as_catalog_path(void);   /* NZ_APPSTORE_CATALOG env, else the console path */
const char *as_nzapps_path(void);    /* NZ_APPSTORE_NZAPPS env, else the console path */
const char *as_arch(void);           /* this console's processor type: NZ_APPSTORE_ARCH env
                                      * (PC tests), else what the program was built for */
int  as_load(void);                  /* reads catalog + NZ_DIR/appstore/installed.txt; the list's programs
                                      * (not counting "old" ones: as_count() does), -1 = missing/damaged */
void as_free(void);
int  as_count(void);
const AsEntry *as_get(int i);
int  as_find(const char *name);                       /* index or -1 */
int  as_list(int category, int *out, int max);         /* Tested first, then A-Z; returns n */
int  as_search(const char *text, int *out, int max);   /* name or summary, any case */
const char *as_category_name(int category);            /* "Installed", "★ Tested", "NZEUS apps", "Games", ... */
void as_set_installed_from_status(const char *status_lines);  /* the helper's `status` answer (INSTALLED, OLD, NEWER) */
/* Home pages (home.txt) */
int  as_home_load(void);                  /* drops names no longer installed; returns count */
int  as_home_count(void);
const char *as_home_name(int i);
void as_home_add(const char *name);       /* appends, saves; libraries are ignored */
void as_home_remove(const char *name);    /* saves */
int  as_home_has(const char *name);

/* The App Store app (app_appstore.c): open it on one program's page (a program
 * the list doesn't know: the store opens as usual). Home's Retro Games tile uses
 * it while Retro Games isn't installed yet. */
void app_appstore_open_program(const char *name);

#endif
