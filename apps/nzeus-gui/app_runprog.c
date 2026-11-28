/* app_runprog.c - the program screen: opens a program from the App Store
 * full screen (see app_runprog.h).
 * Not built yet: for now it only says so. */
#include "app_runprog.h"
#include "ui.h"

int app_runprog_open(const char *command, const char *keys)
{
    (void)command;
    (void)keys;
    ui_toast("Coming soon");
    return 0;
}
