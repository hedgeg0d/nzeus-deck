#ifndef NZEUS_I18N_H
#define NZEUS_I18N_H
#include "lvgl.h"

/* NZEUS Deck's own words in English or Arabic (Settings > Appearance > Language).
 *
 * Every word on a screen is written in English in the code. tr() looks the
 * English up in one table (i18n.c) and gives the Arabic when Arabic is chosen;
 * English stays English when the table has no Arabic for it (and names like
 * Python, Wi-Fi or a program's name are never in the table).
 *
 *   lv_label_set_text(l, tr("Settings"))   -> NOT enough for Arabic:
 *   i18n_label(l, tr("Settings"))          -> joins the Arabic letters and
 *                                             puts them right to left (artext.h)
 *
 * The choice is saved in settings.ini (language=en / language=ar) and changes
 * live: screens that show words listen with i18n_on_change() and draw their
 * words again. */

enum { LANG_EN, LANG_AR, LANG_COUNT };

int  i18n_lang(void);                    /* LANG_EN or LANG_AR (from settings.ini) */
void i18n_set(int lang);                 /* switch live and save it */
int  i18n_rtl(void);                     /* 1 = Arabic: read right to left */
const char *i18n_name(int lang);         /* "English", "العربية" (each in its own language) */

/* The words for `english` in the language in use. With English chosen (or no
 * translation) it returns `english` itself. A format ("Installing %s...") is
 * translated as a whole: its Arabic has the same %s / %d in the same order. */
const char *tr(const char *english);

/* fn runs after the language changes - and, while Arabic is in use, after the
 * theme changes too (Arabic labels carry their own copy of the theme's font,
 * so they must be drawn again). Up to 8 listeners. */
void i18n_on_change(void (*fn)(void));

/* Put `text` on label l the right way: English as it is; Arabic with its
 * letters joined and right to left, each paragraph in its own direction.
 * A label with a width and LONG_WRAP wraps, LONG_DOT is cut to one line with
 * "..." (keeping the Arabic start). A centred label stays centred, any other
 * Arabic label is right-aligned. The same text twice draws nothing new. */
void i18n_label(lv_obj_t *l, const char *text);
/* Like i18n_label, but `left` and `right` (arrows, signs) are drawn exactly on
 * the left and the right of the text, whatever its direction: "<  value  >"
 * stays like that around an Arabic value too. One line. */
void i18n_label_framed(lv_obj_t *l, const char *left, const char *text, const char *right);
/* the text last given to i18n_label (Arabic in reading order), else the label's text (tests) */
const char *i18n_label_text(lv_obj_t *l);

/* "s" for an English plural (n != 1), "" for one - and always "" in Arabic,
 * whose sentences in the table don't use it */
const char *tr_s(int n);

/* the table, for tests: how many words, and word i in English and Arabic */
int i18n_count(void);
const char *i18n_english(int i);
const char *i18n_arabic(int i);

#endif
