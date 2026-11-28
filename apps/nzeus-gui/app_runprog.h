#ifndef NZEUS_APP_RUNPROG_H
#define NZEUS_APP_RUNPROG_H

/* The program screen: opens a program from the App Store full screen.
 * command: what to run (e.g. "nethack"); keys: button changes for it
 * ("A=space Y=q", or "" for none). Returns 1 if it opened, 0 if not. */
int app_runprog_open(const char *command, const char *keys);

#endif
