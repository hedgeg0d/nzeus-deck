#ifndef NZEUS_ICONPACK_H
#define NZEUS_ICONPACK_H
#include "lvgl.h"

/* iconpack.c - the icon packs: coloured pictures for apps, App Store categories
 * and programs (docs/specs/2026-11-29-icon-packs-design.md).
 *
 * Settings > Appearance > Icons picks one (settings.ini icons=):
 *   Flat (the default)   - flat icons in the Papirus style
 *   Glossy               - glossy app icons, each its own colour
 *   Classic              - the line icons in the theme's colour (icons.c), no pictures
 *
 * The pictures are PNG files made on the PC (tools/make_icon_packs.py):
 *   /usr/local/lib/nzeus/icons/<pack>/<size>/<key>.png   (NZ_ICON_DIR for the PC tests)
 * size 72 (Home), 32 and 24 (lists). A picture is read once and kept (RGB565 +
 * alpha); changing the pack lets them all go. A key with no file gives NULL: the
 * caller then shows the line icon, so a missing picture never breaks a screen.
 * Keys: app names ("terminal", "retro-games"), "cat-<category>" and "prog-<name>". */

enum { ICONPACK_GLOSSY, ICONPACK_FLAT, ICONPACK_CLASSIC, ICONPACK_COUNT };

int  iconpack_current(void);                 /* the pack in use (from the setting) */
const char *iconpack_label(int pack);        /* "Glossy", "Flat", "Classic" */
void iconpack_set(int pack);                 /* saves the setting; the old pictures go */

/* The picture for key at size (72, 32 or 24) in the pack in use; NULL = the Classic
 * pack, no such picture, or it could not be read. It stays valid until the pack
 * changes (iconpack_set): screens that show it are drawn again then. */
const lv_img_dsc_t *iconpack_get(const char *key, int size);

/* The same with a fallback: key, else fallback_key (e.g. a program's own icon,
 * else its category's). */
const lv_img_dsc_t *iconpack_get2(const char *key, const char *fallback_key, int size);

/* An image object showing src, or the line icon `icon` (NzIcon, -1 = none) at
 * line_size in the theme's colour when src is NULL. The pictures are drawn as
 * they are (no theme colour). */
void iconpack_show(lv_obj_t *img, const lv_img_dsc_t *src, int icon, int line_size);

/* for tests */
int  iconpack_loaded(void);                  /* pictures read and kept now */
void iconpack_free_all(void);

#endif
