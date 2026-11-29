#ifndef NZEUS_GAMEPAD_H
#define NZEUS_GAMEPAD_H

#include <stddef.h>

/* gamepad.c - USB and Bluetooth game controllers as the console's own buttons.
 *
 * Linux turns every game controller (USB in Settings > USB > Devices, or a
 * paired Bluetooth one) into a /dev/input/eventN file, like a keyboard. This
 * file finds those, reads them, and turns their buttons into the console's
 * buttons: the same Linux key codes the console's own button driver sends
 * (KEY_LEFTCTRL = A, KEY_ENTER = START... see nzeus-modern.c's keymap).
 *
 * nzeus-modern runs it in a small helper process that types those keys into
 * a virtual button device (uinput) with the console's own button name, so
 * the Deck, the full-screen programs and Retro Games all see a controller
 * exactly like the built-in buttons.
 *
 * The layout (Linux's standard one; a controller's buttons may be labelled
 * differently):
 *   bottom button       = the Confirm button (A, or B when Settings > Controls
 *                         says "B to accept"); the right button = the other one
 *   top / left button   = X / Y (where they are on the console)
 *   D-pad, hat, left stick = the D-pad
 *   L1 R1 L2 R2, SELECT (Back/Share), START (Menu/Options) = the same
 * Plain "USB Gamepad"-style controllers (joystick buttons 1-10) are mapped
 * the same way by position. */

#define GAMEPAD_MAX 4                       /* controllers used at the same time */
#define GAMEPAD_STATUS_FILE "/tmp/nzeus-gamepads.txt"
extern const char *gamepad_status_file;     /* the connected controllers' names, one a line (tests use their own) */
extern const char *gamepad_input_dir;       /* "/dev/input" (tests: a folder without controllers) */

/* out(code, 1 or 0): a console key went down or up. out(-1, 0) ends a group
 * of changes (time to send them: a SYN_REPORT for uinput). */
typedef void (*GamepadOut)(int code, int value);

void gamepad_init(GamepadOut out);          /* opens the controllers plugged in now */
void gamepad_close(void);                   /* lets go of every button, removes the status file */

/* Waits up to wait_ms for button presses (a controller's events wake it at
 * once), reports the changes to out, and looks for new controllers every
 * 1.5 s. Returns how many controllers are open. */
int  gamepad_poll(int wait_ms);

/* the Confirm button rule (Settings > Controls): 1 = B accepts */
void gamepad_set_accept_b(int b);
/* reads Settings > Controls again when settings.ini changed (the helper
 * process calls it about once a second) */
void gamepad_follow_settings(void);

/* Is this input device a game controller? keys / abs: its EV_KEY / EV_ABS bits
 * (EVIOCGBIT). Yes when it has a gamepad or joystick button. */
int  gamepad_is_controller(const char *name, const unsigned char *keys, size_t keys_size);

/* Settings > Controls: the connected controllers (from the status file), as
 * "Name, Name" in buf; returns how many */
int  gamepad_connected(char *buf, size_t n);

#ifdef NZ_TESTING
/* PC tests: a pretend controller. fd = a pipe the test writes struct
 * input_event into (-1 = none, use gamepad_test_event); the left stick goes
 * from stick_min to stick_max. Returns its number, or -1. */
int  gamepad_test_attach(const char *name, int fd, int stick_min, int stick_max);
void gamepad_test_event(int pad, int type, int code, int value);   /* as if the kernel reported it */
void gamepad_test_detach(int pad);                                 /* unplugged */
#endif

#endif
