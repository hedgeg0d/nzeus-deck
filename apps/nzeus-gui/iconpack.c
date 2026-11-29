/* iconpack.c - the icon packs (see iconpack.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iconpack.h"
#include "icons.h"
#include "settings.h"
#include "theme.h"
#include "src/extra/libs/png/lodepng.h"

#define CONSOLE_ICON_DIR "/usr/local/lib/nzeus/icons"
#define MAX_KEPT 600            /* pictures (and "no such picture" answers) kept at once */

static const char *const pack_key[ICONPACK_COUNT]   = { "glossy", "flat", "classic" };
static const char *const pack_label[ICONPACK_COUNT] = { "Glossy", "Flat", "Classic" };

/* one picture read from its file (or the answer "there is none": data NULL) */
typedef struct {
    char key[64];
    int size;
    lv_img_dsc_t dsc;
    uint8_t *data;              /* RGB565 + alpha, 3 bytes a pixel; NULL = no picture */
} Kept;

static Kept *kept[MAX_KEPT];    /* (each one stays where it is: screens point at its dsc) */
static int kept_n;
static int kept_pack = -1;      /* the pack they belong to */

int iconpack_current(void)
{
    const char *v = settings_get("icons", "glossy");
    for (int i = 0; i < ICONPACK_COUNT; i++) if (!strcmp(v, pack_key[i])) return i;
    return ICONPACK_GLOSSY;
}

const char *iconpack_label(int pack)
{
    return pack >= 0 && pack < ICONPACK_COUNT ? pack_label[pack] : "?";
}

void iconpack_free_all(void)
{
    for (int i = 0; i < kept_n; i++) { free(kept[i]->data); free(kept[i]); }
    kept_n = 0;
    kept_pack = -1;
}

void iconpack_set(int pack)
{
    if (pack < 0 || pack >= ICONPACK_COUNT) return;
    settings_set("icons", pack_key[pack]);
    iconpack_free_all();
}

int iconpack_loaded(void)
{
    int n = 0;
    for (int i = 0; i < kept_n; i++) n += kept[i]->data != NULL;
    return n;
}

/* a key is only a-z 0-9 . - (it becomes part of a file path) */
static int safe_key(const char *k)
{
    if (!k || !*k || strlen(k) >= sizeof kept[0]->key || k[0] == '.') return 0;
    for (; *k; k++)
        if (!((*k >= 'a' && *k <= 'z') || (*k >= '0' && *k <= '9') || *k == '-' || *k == '.')) return 0;
    return 1;
}

/* Read dir/pack/size/key.png into k (data NULL when there is no usable file). */
static void read_picture(Kept *k, int pack)
{
    const char *dir = getenv("NZ_ICON_DIR");
    char path[512];
    unsigned char *rgba = NULL;
    unsigned w = 0, h = 0;
    snprintf(path, sizeof path, "%s/%s/%d/%s.png", dir && *dir ? dir : CONSOLE_ICON_DIR,
             pack_key[pack], k->size, k->key);
    /* the file into memory first (lodepng's own file reading goes through LVGL's
     * drive letters); an icon is a few KB, more than MAX_FILE is not one of ours */
    enum { MAX_FILE = 256 * 1024 };
    FILE *f = fopen(path, "rb");
    if (!f) return;                                   /* no picture for this key */
    unsigned char *png = malloc(MAX_FILE);
    size_t got = png ? fread(png, 1, MAX_FILE, f) : 0;
    int too_big = png && got == MAX_FILE && fgetc(f) != EOF;
    fclose(f);
    if (!png || !got || too_big ||
        lodepng_decode32(&rgba, &w, &h, png, got) || !rgba || w != (unsigned)k->size || h != (unsigned)k->size) {
        free(png);
        free(rgba);                 /* a damaged file, or the wrong size: no picture */
        return;
    }
    free(png);
    k->data = malloc((size_t)w * h * 3);
    if (!k->data) { free(rgba); return; }
    for (unsigned i = 0; i < w * h; i++) {
        const unsigned char *p = rgba + i * 4;
        uint16_t c = (uint16_t)(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3));
        k->data[i * 3]     = (uint8_t)(c & 0xFF);          /* RGB565, low byte first */
        k->data[i * 3 + 1] = (uint8_t)(c >> 8);
        k->data[i * 3 + 2] = p[3];                        /* how see-through */
    }
    free(rgba);
    k->dsc.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    k->dsc.header.always_zero = 0;
    k->dsc.header.w = w;
    k->dsc.header.h = h;
    k->dsc.data_size = w * h * 3;
    k->dsc.data = k->data;
}

/* programs whose picture is an app's: their own name in the App Store's list */
static const char *alias(const char *key)
{
    if (key && !strcmp(key, "prog-nzeus-emulators")) return "retro-games";   /* Retro Games (hedgeg0d) */
    return key;
}

const lv_img_dsc_t *iconpack_get(const char *key, int size)
{
    int pack = iconpack_current();
    key = alias(key);
    if (pack == ICONPACK_CLASSIC || !safe_key(key)) return NULL;
    if (pack != kept_pack) { iconpack_free_all(); kept_pack = pack; }   /* (the setting changed) */
    for (int i = 0; i < kept_n; i++)
        if (kept[i]->size == size && !strcmp(kept[i]->key, key))
            return kept[i]->data ? &kept[i]->dsc : NULL;
    Kept *k = calloc(1, sizeof *k);
    if (!k) return NULL;
    snprintf(k->key, sizeof k->key, "%s", key);
    k->size = size;
    read_picture(k, pack);
    if (kept_n < MAX_KEPT) kept[kept_n++] = k;              /* (also "none": no second look) */
    else if (k->data) { free(k->data); free(k); return NULL; }   /* full: the line icon */
    else { free(k); return NULL; }
    return k->data ? &k->dsc : NULL;
}

const lv_img_dsc_t *iconpack_get2(const char *key, const char *fallback_key, int size)
{
    const lv_img_dsc_t *d = iconpack_get(key, size);
    return d ? d : fallback_key ? iconpack_get(fallback_key, size) : NULL;
}

void iconpack_show(lv_obj_t *img, const lv_img_dsc_t *src, int icon, int line_size)
{
    th_remove(img, TS_ICON);
    if (src) {
        lv_obj_clear_flag(img, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(img, src);
    } else if (icon >= 0) {
        lv_obj_clear_flag(img, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(img, icon_get((NzIcon)icon, line_size));
        th_add(img, TS_ICON);
    } else {
        lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    }
}
