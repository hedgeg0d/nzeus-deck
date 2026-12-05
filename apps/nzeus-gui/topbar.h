#ifndef NZEUS_TOPBAR_H
#define NZEUS_TOPBAR_H

#include <stddef.h>
#include <time.h>

/* The top bar's settings (Settings > Top bar). Everything is saved in settings.ini as
 *   topbar_title    left | center | right | off     the "NZEUS Deck" name   (default left)
 *   topbar_order    clock,network,battery,turbo,usb  top of the list = rightmost on the bar (the default)
 *   topbar_turbo    color | static | off            the rocket in Turbo mode (default color)
 *   topbar_network  connected | always | off        the Wi-Fi sign          (default connected)
 *   topbar_usb      on | off                        the USB sign while a PC is connected (default on)
 *   topbar_clock    24h | 12h                       the clock               (default 24h)
 *   topbar_date     off | short | long              a date before the clock (default off)
 * (the battery has its own key, battery_display). The defaults are what the bar showed before
 * the settings existed (plus the USB sign). "Left" and "right" are the start and the end of the
 * line: in Arabic the bar is mirrored, so they swap. */
enum { TB_CLOCK, TB_NETWORK, TB_USB, TB_BATTERY, TB_TURBO, TB_ITEMS };
enum { TB_TITLE_LEFT, TB_TITLE_CENTER, TB_TITLE_RIGHT, TB_TITLE_OFF };
enum { TB_TURBO_COLOR, TB_TURBO_STATIC, TB_TURBO_OFF };
enum { TB_NET_CONNECTED, TB_NET_ALWAYS, TB_NET_OFF };
enum { TB_DATE_OFF, TB_DATE_SHORT, TB_DATE_LONG };

const char *topbar_item_id(int item);                   /* "clock", "network", ... */

/* the order, rightmost first: always every item once (an unknown or missing name in the
 * file is dropped or put in its default place) */
void topbar_order(int out[TB_ITEMS]);
void topbar_set_order(const int in[TB_ITEMS]);
/* swap ITEM with its neighbour in the order among the items that are in LIST (n of them;
 * the others stay where they are): dir -1 = one place towards the right end of the bar
 * (up in the settings list), +1 = towards the left. Returns 1 if it moved. */
int topbar_move(int item, int dir, const int list[], int n);

int topbar_title(void);                                 /* TB_TITLE_* */
void topbar_set_title(int v);
int topbar_turbo(void);                                 /* TB_TURBO_* */
void topbar_set_turbo(int v);
int topbar_network(void);
void topbar_set_network(int v);
int topbar_usb(void);                                   /* 1 = show */
void topbar_set_usb(int on);
int topbar_clock_12h(void);
void topbar_set_clock_12h(int on);
int topbar_date(void);
void topbar_set_date(int v);

/* "14:01", or "2:01 PM" in the 12-hour format */
void topbar_format_time(char *out, size_t n, time_t t);
/* "", "05.12" or "Sat 5 Dec" */
void topbar_format_date(char *out, size_t n, time_t t);

#endif
