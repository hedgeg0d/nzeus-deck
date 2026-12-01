/* appstore.c - the App Store's list of programs and the Home pages' tiles.
 * (What the files look like: see appstore.h.)
 *
 * The list is read in one go: the whole file goes into one block of memory
 * (about 1 MB for 10,000 programs), the tabs and line ends in it become end
 * marks ('\0'), and each entry's texts point into that block. One malloc for
 * the text, one for the entries, both freed by as_free(). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include "appstore.h"
#include "settings.h"

#define CONSOLE_CATALOG "/usr/local/lib/nzeus/appstore/catalog.tsv"
#define CONSOLE_NZAPPS  "/usr/local/lib/nzeus/appstore/nzeus-apps.tsv"   /* NZEUS apps (spec 13) */
#define NZAPPS_MAX      64                              /* NZEUS apps read at most */
#define APPSTORE_DIR    NZ_DIR "/appstore"
#define INSTALLED_FILE  APPSTORE_DIR "/installed.txt"   /* written by nzeus-apps.sh */
#define HOME_FILE       APPSTORE_DIR "/home.txt"        /* the Home pages' program tiles */
#define MAX_FILE        (16 * 1024 * 1024)              /* a bigger "list" is not ours */
#define FIELDS          9                               /* columns in a catalog row */
#define NZ_FIELDS       10                              /* nzeus-apps.tsv version 1: 9, or 10 with parts */
#define NZ_FIELDS2      11                              /* version 2: + the processor column */

/* The console's processor type, the way Debian names it (dpkg --print-architecture).
 * This program is built for it, so the compiler knows. The App Store's lists are
 * per processor type: catalog.tsv is made for one (its first line says which), and
 * nzeus-apps.tsv has one download per processor type. nzeus-apps.sh asks dpkg the
 * same question. The PC preview and the PC tests stand in for the HiChip console. */
#if defined(__aarch64__)
#define CONSOLE_ARCH "arm64"
#elif defined(__arm__)
#define CONSOLE_ARCH "armhf"
#else
#define CONSOLE_ARCH "mipsel"                           /* (the HiChip consoles; and the PC) */
#endif

static char *text;          /* the whole file (fields are cut out of it) */
static char *nz_text;       /* the same for nzeus-apps.tsv */
static AsEntry *entries;
static int count;

/* programs the store installed that this list no longer has (AsEntry.old) */
#define OLD_MAX      64
#define OLD_NAME_LEN 96
static char old_names[OLD_MAX][OLD_NAME_LEN];

/* ---------------------------------------------------------------- reading */

const char *as_catalog_path(void)
{
    const char *p = getenv("NZ_APPSTORE_CATALOG");
    return p && *p ? p : CONSOLE_CATALOG;
}

const char *as_nzapps_path(void)
{
    const char *p = getenv("NZ_APPSTORE_NZAPPS");
    return p && *p ? p : CONSOLE_NZAPPS;
}

const char *as_arch(void)
{
    const char *p = getenv("NZ_APPSTORE_ARCH");
    return p && *p ? p : CONSOLE_ARCH;
}

/* Is the catalog (its first line, ending at the first '\0' or '\n') made for this
 * console's processor? "... arch=arm64": for that one. No "arch=" word: an older
 * list, made only for the HiChip consoles (mipsel). */
static int catalog_fits(const char *first_line)
{
    size_t end = strcspn(first_line, "\r\n");
    const char *p = first_line, *arch = "mipsel";
    size_t len = strlen(arch);
    while ((p = strstr(p, " arch=")) && (size_t)(p - first_line) < end) {
        arch = p + 6;
        len = strcspn(arch, " \r\n");
        p = arch;
    }
    return strlen(as_arch()) == len && !strncmp(arch, as_arch(), len);
}

void as_free(void)
{
    free(nz_text);
    nz_text = NULL;
    free(text);
    free(entries);
    text = NULL;
    entries = NULL;
    count = 0;
}

/* the category key in the file -> AS_CAT_... (anything unknown goes to Tools) */
static int category_of(const char *key)
{
    static const char *keys[] = { "games", "tools", "internet", "programming", "python",
                                  "electronics", "science", "media" };
    for (int i = 0; i < 8; i++) if (!strcmp(key, keys[i])) return AS_CAT_GAMES + i;
    return AS_CAT_TOOLS;
}

/* a whole small text file into a new block (with an end mark); NULL = can't */
static char *read_file(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n >= 0 && n <= MAX_FILE && fseek(f, 0, SEEK_SET) == 0) {
        buf = malloc(n + 1);
        if (buf && (long)fread(buf, 1, n, f) != n) { free(buf); buf = NULL; }
    }
    fclose(f);
    if (!buf) return NULL;
    buf[n] = '\0';
    if (size) *size = n;
    return buf;
}

/* cut one line into at most MAX fields (writes '\0' over the tabs); returns
 * how many, 0 = more than MAX */
static int split_row(char *line, char **field, int max)
{
    int n = 0;
    field[n++] = line;
    for (char *p = line; *p; p++) {
        if (*p != '\t') continue;
        if (n == max) return 0;                 /* too many columns */
        *p = '\0';
        field[n++] = p + 1;
    }
    return n;
}

/* a Debian package name the way nzeus-apps.sh checks it: a-z 0-9 first, then
 * a-z 0-9 + . - only */
static int good_name(const char *s)
{
    if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))) return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '+' || *s == '.' || *s == '-'))
            return 0;
    return 1;
}

/* mark the programs named in installed.txt (one name per line). One that this
 * list no longer has gets an "old" entry of its own (room was kept for OLD_MAX) */
static void read_installed(void)
{
    FILE *f = fopen(INSTALLED_FILE, "r");
    if (!f) return;                             /* nothing installed from the store yet */
    char line[256];
    int olds = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        int i = as_find(line);
        if (i >= 0) { entries[i].installed = 1; continue; }
        if (olds == OLD_MAX || strlen(line) >= OLD_NAME_LEN || !good_name(line)) continue;
        snprintf(old_names[olds], OLD_NAME_LEN, "%s", line);
        AsEntry *e = &entries[count++];
        memset(e, 0, sizeof *e);
        e->name = old_names[olds++];
        e->summary = "No longer in the App Store list";
        e->version = e->command = e->keys = e->author = e->license = e->parts = "";
        e->category = AS_CAT_INSTALLED;         /* (in no shelf of its own: only Installed) */
        e->installed = 1;
        e->old = 1;
    }
    fclose(f);
}

/* a processor type in nzeus-apps.tsv: mipsel, arm64, all, ... (a-z 0-9 only) */
static int good_arch(const char *s)
{
    if (!*s) return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))) return 0;
    return 1;
}

/* the NZEUS apps (nzeus-apps.tsv), after the Debian programs. All rows or
 * none: a damaged row, a bad name, or a name the Debian list has too leaves
 * the whole file out. A missing file is fine (no NZEUS apps shelf).
 * Version 1 ("#nzeus-apps 1"): every row is a download for the HiChip consoles
 * (mipsel). Version 2 ("#nzeus-apps 2") has the processor type as its 2nd
 * column: one row per type (mipsel, arm64), or one "all" row for every console.
 * Only the rows for this console are listed; a name with two rows that fit
 * here is damage too (nzeus-apps.sh would not know which one to download). */
static void read_nzapps(void)
{
    long size = 0;
    nz_text = read_file(as_nzapps_path(), &size);
    if (!nz_text) return;
    int version = 0;
    if ((long)strlen(nz_text) == size && !strncmp(nz_text, "#nzeus-apps ", 12) &&
        strchr("12", nz_text[12]) && strchr(" \r\n", nz_text[13]))
        version = nz_text[12] - '0';
    int first = count, ok = version > 0;
    char *line = ok ? strchr(nz_text, '\n') : NULL;
    while (ok && line) {
        line++;
        char *next = strchr(line, '\n');
        if (next) *next = '\0';
        size_t len = strlen(line);
        if (len && line[len - 1] == '\r') line[--len] = '\0';
        if (len) {
            char *row[NZ_FIELDS2], *f[NZ_FIELDS];
            int n = split_row(line, row, version == 2 ? NZ_FIELDS2 : NZ_FIELDS);
            const char *arch = "mipsel";                /* (version 1: every row) */
            if (version == 2) {                         /* (take the processor column out) */
                if (n < FIELDS + 1 || !good_arch(row[1])) { ok = 0; break; }
                arch = row[1];
                f[0] = row[0];
                for (int i = 2; i < n; i++) f[i - 1] = row[i];
                n--;
            } else {
                for (int i = 0; i < n; i++) f[i] = row[i];
            }
            if (count - first >= NZAPPS_MAX || n < FIELDS || !good_name(f[0])) {
                ok = 0;
                break;
            }
            if (strcmp(arch, as_arch()) && strcmp(arch, "all")) {   /* another console's download */
                line = next;
                continue;
            }
            if (as_find(f[0]) >= 0) {
                ok = 0;
                break;
            }
            AsEntry *e = &entries[count++];
            e->name = e->command = f[0];
            e->category = category_of(f[1]);
            e->version = f[2];
            e->size_kb = atoi(f[3]);
            if (e->size_kb < 0) e->size_kb = 0;
            e->author = f[6];
            e->license = f[7];
            e->summary = f[8];
            e->parts = n > FIELDS ? f[9] : "";  /* (names of other rows, split by spaces) */
            e->keys = "";
            e->tested = 1;                      /* (only a version the owner tested is ever listed) */
            e->nzapp = 1;
            e->order = count - first;           /* (1, 2, ...: the owner's order, the Games app first) */
        }
        line = next;
    }
    if (!ok) {                                  /* no half shelf */
        memset(&entries[first], 0, (size_t)(count - first) * sizeof *entries);
        count = first;
        free(nz_text);
        nz_text = NULL;
    }
}

/* Mark referenced components once; their owners' lists are space-separated. */
static void mark_parts(void)
{
    for (int i = 0; i < count; i++) {
        const char *p = entries[i].parts;
        if (!p) continue;
        while (*p) {
            p += strspn(p, " ");
            size_t len = strcspn(p, " ");
            if (!len) break;
            for (int j = 0; j < count; j++)
                if (j != i && entries[j].nzapp && strlen(entries[j].name) == len &&
                    !strncmp(entries[j].name, p, len)) entries[j].part = 1;
            p += len;
        }
    }
}

int as_load(void)
{
    as_free();
    long size = 0;
    text = read_file(as_catalog_path(), &size);
    if (!text) return -1;
    /* a zero byte inside would end the text early (a half list): damaged.
     * The first line must say what this is. */
    if ((long)strlen(text) != size ||
        strncmp(text, "#nzeus-appstore 1", 17) || !strchr(" \r\n", text[17])) {   /* (or "...1" = end of file) */
        as_free();
        return -1;
    }
    /* a list made for another processor type names Debian programs (and sizes) that
     * are not this console's: none of it could be installed here */
    if (!catalog_fits(text)) {
        as_free();
        return -1;
    }
    /* one entry per line at most */
    int lines = 1;
    for (long i = 0; i < size; i++) if (text[i] == '\n') lines++;
    entries = calloc(lines + OLD_MAX + NZAPPS_MAX, sizeof *entries);   /* (+ room for "old" ones and NZEUS apps) */
    if (!entries) { as_free(); return -1; }

    char *line = strchr(text, '\n');            /* (skip the first line) */
    while (line) {
        line++;
        char *next = strchr(line, '\n');
        if (next) *next = '\0';
        size_t len = strlen(line);
        if (len && line[len - 1] == '\r') line[--len] = '\0';   /* (Windows line ends) */
        if (len) {
            char *f[FIELDS];
            if (split_row(line, f, FIELDS) != FIELDS || !f[0][0]) { as_free(); return -1; }   /* damaged: no half list */
            AsEntry *e = &entries[count++];
            e->name = f[0];
            e->category = category_of(f[1]);
            e->is_lib = !strcmp(f[2], "lib");
            e->deck_part = !strcmp(f[2], "deck");
            e->tested = !strcmp(f[3], "T");
            e->size_kb = atoi(f[4]);
            if (e->size_kb < 0) e->size_kb = 0;
            e->version = f[5];
            e->command = f[6];
            e->keys = f[7];
            e->summary = f[8];
            e->author = e->license = e->parts = "";
        }
        line = next;
    }
    read_nzapps();
    mark_parts();
    int listed = count;
    read_installed();                           /* (may add "old" entries after these) */
    return listed;
}

int as_count(void) { return count; }

const AsEntry *as_get(int i)
{
    return i >= 0 && i < count ? &entries[i] : NULL;
}

int as_find(const char *name)
{
    if (!name || !*name) return -1;
    for (int i = 0; i < count; i++) if (!strcmp(entries[i].name, name)) return i;
    return -1;
}

/* ---------------------------------------------------------------- lists */

/* one program found, with how it sorts: a lower rank comes first, then A to Z */
typedef struct { int index, rank; } Hit;

static int by_rank_then_name(const void *a, const void *b)
{
    const Hit *x = a, *y = b;
    if (x->rank != y->rank) return x->rank - y->rank;
    return strcmp(entries[x->index].name, entries[y->index].name);
}

/* sort the hits, copy the first `max` into out; returns how many */
static int sorted_out(Hit *hits, int n, int *out, int max)
{
    qsort(hits, n, sizeof *hits, by_rank_then_name);
    if (n > max) n = max;
    for (int i = 0; i < n; i++) out[i] = hits[i].index;
    return n;
}

int as_list(int category, int *out, int max)
{
    if (!count || !out || max <= 0) return 0;
    Hit *hits = malloc(count * sizeof *hits);
    if (!hits) return 0;
    int n = 0;
    for (int i = 0; i < count; i++) {
        const AsEntry *e = &entries[i];
        int in = category == AS_CAT_INSTALLED ? e->installed :
                 category == AS_CAT_TESTED    ? e->tested    :
                 category == AS_CAT_NZEUS     ? e->nzapp     : e->category == category;
        /* Components follow all ordinary apps, preserving the usual order within each group. */
        if (in) { hits[n].index = i; hits[n].rank = (e->part ? 1000 : 0) +
                       (e->nzapp ? e->order - NZAPPS_MAX - 1 : e->tested ? 0 : 1); n++; }
    }
    n = sorted_out(hits, n, out, max);
    free(hits);
    return n;
}

/* does `hay` contain `needle`, big or small letters alike? */
static int contains_any_case(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t k = 0;
        while (k < n && hay[k] && tolower((unsigned char)hay[k]) == tolower((unsigned char)needle[k])) k++;
        if (k == n) return 1;
    }
    return 0;
}

int as_search(const char *find, int *out, int max)
{
    if (!count || !find || !*find || !out || max <= 0) return 0;
    Hit *hits = malloc(count * sizeof *hits);
    if (!hits) return 0;
    int n = 0;
    for (int i = 0; i < count; i++) {
        const AsEntry *e = &entries[i];
        int rank;
        if (contains_any_case(e->name, find)) rank = 0;            /* the name matches: first */
        else if (contains_any_case(e->summary, find)) rank = 2;    /* only the summary: after */
        else continue;
        if (!e->tested) rank++;                                    /* Tested first in each */
        if (e->part) rank += 1000;                                  /* components last */
        hits[n].index = i; hits[n].rank = rank; n++;
    }
    n = sorted_out(hits, n, out, max);
    free(hits);
    return n;
}

const char *as_category_name(int category)
{
    static const char *names[AS_CAT_COUNT] = {
        "Installed", "\xe2\x98\x85 Tested",        /* (a star, U+2605) */
        "NZEUS apps",
        "Games", "Tools", "Internet", "Programming", "Python",
        "Electronics & Radio", "Science & Math", "Sound & Video" };
    return category >= 0 && category < AS_CAT_COUNT ? names[category] : "";
}

void as_set_installed_from_status(const char *status_lines)
{
    for (int i = 0; i < count; i++) entries[i].installed = entries[i].newer = 0;
    const char *p = status_lines;
    while (p && *p) {
        size_t len = strcspn(p, "\r\n");
        /* INSTALLED name, or OLD name (one this list no longer has) */
        int skip = !strncmp(p, "INSTALLED ", 10) ? 10 : !strncmp(p, "OLD ", 4) ? 4 :
                   !strncmp(p, "NEWER ", 6) ? 6 : 0;
        if (skip && len > (size_t)skip && len < 256) {
            char name[256];
            memcpy(name, p + skip, len - skip);
            name[len - skip] = '\0';
            int i = as_find(name);
            if (i >= 0 && skip == 6) { if (entries[i].nzapp) entries[i].newer = 1; }   /* NEWER: an update to offer */
            else if (i >= 0 && entries[i].old == (skip == 4)) entries[i].installed = 1;
        }
        p += len;
        while (*p == '\r' || *p == '\n') p++;
    }
}

/* ---------------------------------------------------------------- Home pages */

#define HOME_MAX  512                 /* program tiles at most (about 40 pages) */
#define HOME_NAME_LEN 96                  /* longest program name kept */

static char home[HOME_MAX][HOME_NAME_LEN];
static int home_n;
static int home_loaded;       /* 1 = home.txt was read (or there is none yet): safe to save */

/* is `name` a line of installed.txt? 1 = yes, 0 = no (or no file yet: nothing
 * installed), -1 = the file is there but can't be read (then we can't tell) */
static int installed_on_card(const char *name)
{
    FILE *f = fopen(INSTALLED_FILE, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    char line[256];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        found = !strcmp(line, name);
    }
    if (!found && ferror(f)) found = -1;
    fclose(f);
    return found;
}

/* a Python library in the loaded list? (they get no tile) */
static int is_library(const char *name)
{
    const AsEntry *e = as_get(as_find(name));
    return e && e->is_lib;
}

/* write home.txt again: into home.txt.new, then rename it over home.txt, and
 * only if every byte reached the card (a full card must not leave a cut-off
 * home.txt in place of the good one) */
static void home_save(void)
{
    mkdir(APPSTORE_DIR, 0755);
    FILE *f = fopen(HOME_FILE ".new", "w");
    if (!f) return;
    for (int i = 0; i < home_n; i++) fprintf(f, "%s\n", home[i]);
    int ok = fflush(f) == 0 && !ferror(f) && fsync(fileno(f)) == 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok || rename(HOME_FILE ".new", HOME_FILE) != 0) remove(HOME_FILE ".new");
}

int as_home_load(void)
{
    home_n = 0;
    home_loaded = 0;
    FILE *f = fopen(HOME_FILE, "r");
    if (!f) {
        if (errno == ENOENT) home_loaded = 1;   /* no tiles yet; anything else: don't touch it */
        return 0;
    }
    char line[256];
    int dropped = 0, unsure = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        int inst = installed_on_card(line);
        if (inst < 0) unsure = 1;            /* installed.txt can't be read: keep the name */
        /* keep a name only if it is still installed, not a library, not twice */
        if (strlen(line) >= HOME_NAME_LEN || home_n >= HOME_MAX || as_home_has(line) ||
            inst == 0 || is_library(line)) {
            dropped = 1;
            continue;
        }
        strcpy(home[home_n++], line);
    }
    int read_ok = !ferror(f);
    fclose(f);
    if (!read_ok) return home_n;              /* half read: show it, never save over it */
    home_loaded = 1;
    if (dropped && !unsure) home_save();      /* (when unsure, home.txt stays as it is) */
    return home_n;
}

int as_home_count(void) { return home_n; }

const char *as_home_name(int i)
{
    return i >= 0 && i < home_n ? home[i] : NULL;
}

int as_home_has(const char *name)
{
    if (!name) return 0;
    for (int i = 0; i < home_n; i++) if (!strcmp(home[i], name)) return 1;
    return 0;
}

/* read home.txt again before each change: saving a list that was never read
 * would wipe the owner's tiles, and one read a while ago (Home reads it each
 * time it shows) may miss a tile the helper added since; 0 = it can't be
 * read, change nothing */
static int home_ready(void)
{
    as_home_load();
    return home_loaded;
}

void as_home_add(const char *name)
{
    const AsEntry *e = as_get(as_find(name));
    /* only programs from the list, never a library or a Deck part, never twice */
    if (!e || e->is_lib || e->deck_part || strlen(name) >= HOME_NAME_LEN || !home_ready() ||
        as_home_has(name) || home_n >= HOME_MAX) return;
    strcpy(home[home_n++], name);
    home_save();
}

void as_home_remove(const char *name)
{
    if (!name || !home_ready()) return;
    for (int i = 0; i < home_n; i++) {
        if (strcmp(home[i], name)) continue;
        /* move the ones after it up by one */
        memmove(home[i], home[i + 1], (size_t)(home_n - i - 1) * HOME_NAME_LEN);
        home_n--;
        home_save();
        return;
    }
}
