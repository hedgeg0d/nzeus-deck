#ifndef NZEUS_APP_RUNPROG_H
#define NZEUS_APP_RUNPROG_H
#include "lvgl.h"

/* The program screen: opens a program from the App Store full screen.
 * command: what to run (e.g. "nethack"); keys: button changes for it
 * ("A=space Y=q", or "" for none). Returns 1 if it opened, 0 if not. */
int app_runprog_open(const char *command, const char *keys);
/* The same, and fit = 1: "Fit to screen" from the start (games): a program
 * that draws on only part of the screen is shown bigger. START > Fit to
 * screen / Normal size switches it for any program. */
int app_runprog_open_fit(const char *command, const char *keys, int fit);

/* for tests */
int app_runprog_running(void);                   /* 1 while the program runs */
const char *app_runprog_row(int r);              /* row r of its screen as text ("" = none) */
const char *app_runprog_status(void);            /* the note shown over the program ("" = none) */
void app_runprog_grid(int *cols, int *rows);     /* the screen's size in letters */
lv_obj_t *app_runprog_terminal(void);            /* its terminal (vtwidget.h), NULL = none */
int app_runprog_fit(void);                       /* 1 = "Fit to screen" is on */

#endif
