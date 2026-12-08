# nzeus-modern: NZEUS Deck on the new Linux 7.2 kernel

## What it is

NZEUS Deck on the console's Linux 7.2 (the SD Debian) is **one static
program**, `nzeus-modern`: the NZEUS core (`apps/nzeus-gui`) linked straight
into a small frontend (`nzeus-modern.c`). No shared libraries, no dlopen, no
maker code. (The old "NZEUS Deck 0.9" for the factory 4.4 kernel - picoarch,
the stock devices, nzeus-netd - was removed from the core on 2026-10-13.)
It only uses standard Linux interfaces:

| What | How |
|---|---|
| Screen | `/dev/fb0` "hc16xx-gma-argb", 640x480, same checks as `ports/r36s-hichip/input/box-demo.c`; switched on with FBIOBLANK UNBLANK, handed back to the firmware (POWERDOWN) at the end, on Ctrl+C / SIGTERM and on a crash |
| Buttons | `/dev/input/event*` "r36s-keys" + "serializer-keys" (and "r36s-power-button", including Power) |
| Game controllers | USB and Bluetooth ones: a helper process (`apps/nzeus-gui/gamepad.c`) reads them and types their buttons into a virtual button device (`/dev/uinput`, also named "r36s-keys", same key codes), see [Game controllers](#game-controllers) |
| Battery, charger | `/sys/class/power_supply/battery/capacity`, `.../charger/online`, raw levels in `/sys/bus/platform/devices/188184d0.power/stock_levels` |
| Brightness | `/sys/class/backlight/r36s-avp/brightness` (0..255, NZEUS's own percent curve); without it, any other `/sys/class/backlight/*` device (e.g. r36s-pwm), scaled to its `max_brightness` |
| Sound | the ALSA card "R36S": raw ALSA ioctls on `/dev/snd/pcmC0D0p`, volume = "Master Playback Volume"; speaker switch = the sound driver's sysfs `headphones` |
| Power off / restart | Debian's `poweroff` / `reboot` (restart only with the watchdog-restart kernel); without Debian `sync()` + `reboot(RB_POWER_OFF)` |
| Network | the kernel's own TCP/IP; "online" = a default route in `/proc/net/route` |
| Web | NetSurf (`apt install netsurf-fb`) full screen through `nzeus/bin/nzeus-browser` (`hw_fullscreen_run`) |
| Videos | Media > Videos: MPlayer (the App Store's `mplayer`, a Deck part) full screen through `nzeus/bin/nzeus-video` (`hw_fullscreen_run`; the sound card is let go first, `hw_pcm_release`) |
| Files | `/tmp/nzeus-data` (`nzeus-deck` links it to `/data/nzeus/deck`) |

The hardware code is `apps/nzeus-gui/hw_modern.c` (devices) and `hw.c`
(restart/power-off rules, the clock keeper). The PC tests
(`scripts/build_nzeus_gui.sh pc`) build the same core with fake files for all of
these.

## Buttons

| Console | Linux key | NZEUS |
|---|---|---|
| D-pad / left stick | KEY_UP/DOWN/LEFT/RIGHT | move |
| A / B / X / Y | KEY_LEFTCTRL / KEY_LEFTALT / KEY_SPACE / KEY_LEFTSHIFT | A / B / X / Y, as on the stock system |
| L1 / R1 | KEY_TAB / KEY_BACKSPACE | L1 / R1 |
| Select / Start | KEY_ESC / KEY_ENTER | Select / Start (Select + L1 = screenshot) |
| L2 / R2 | KEY_PAGEUP / KEY_PAGEDOWN | passed on (NZEUS doesn't use them) |
| Vol+ / FN | KEY_VOLUMEUP / KEY_MENU | logged only |
| Power | KEY_POWER | Press twice quickly for the power menu in Deck; hold for 3 s for kernel power-off. A short press sleeps only with `sleep_on_short_press` enabled. This needs the matching power driver. |

## Game controllers

USB controllers (Settings > USB > Devices) and paired Bluetooth controllers
become `/dev/input/eventN` devices like a keyboard. At start `nzeus-modern`
makes a **virtual button device** with `/dev/uinput`: it has the console's
button name, `r36s-keys`, and exactly the console's key codes (the table
above), with auto-repeat like the real buttons. A small **helper process**
(forked at start, `apps/nzeus-gui/gamepad.c`) finds the controllers (any
device with a gamepad or joystick button, BTN_TRIGGER..BTN_THUMBR; never the
console's own devices), every 1.5 s looks for new ones, and types their buttons
into the virtual device:

| Controller | Console |
|---|---|
| bottom button (BTN_SOUTH; joystick button 3) | the Confirm button: A, or B when Settings > Controls says "B to accept" |
| right button (BTN_EAST; joystick button 2) | the other one of A / B |
| top / left button (BTN_NORTH / BTN_WEST; joystick buttons 1 / 4) | X / Y |
| D-pad buttons, hat (ABS_HAT0X/Y), left stick (ABS_X/Y, past half way) | D-pad |
| BTN_TL / BTN_TR / BTN_TL2 / BTN_TR2 (joystick buttons 5-8) | L1 / R1 / L2 / R2 |
| BTN_SELECT / BTN_START (joystick buttons 9 / 10) | SELECT / START |

So the Deck (`open_buttons` finds the virtual device like the real ones),
full-screen programs, the Web app's button helper and Retro Games (hedgeg0d's
emulators open the devices named r36s-keys, serializer-keys and
r36s-power-button, at most 4: the console has 3, the virtual one is the 4th)
all get a controller's buttons with no change of their own, also while a
full-screen program has the screen and the Deck only waits. The Deck keeps
each device's held buttons apart, so letting go on one does not let go of the
same button held on the other. Up to 4 controllers at once; their names are in
`/tmp/nzeus-gamepads.txt` (Settings > Controls shows them). The helper reads
Settings > Controls > Confirm button again whenever `settings.ini` changes. It
ends with the Deck (stopped on exit and before "Restart NZEUS"; the kernel
stops it if the Deck dies: PR_SET_PDEATHSIG). No `/dev/uinput`: the log says
`GAMEPADS off` and the console's own buttons work as before.

## What works and what doesn't (be honest)

Tested **on the PC only** (2026-10-09): built with Ubuntu's MIPS cross
compiler, run under `qemu-mipsel` with `--selftest`: the home screen draws
(`reports/gui/modern-home.png`), Right/Left through the same button path move
the selection, every pixel has alpha 0xff, and an idle screen copies under one
row a picture. The battery/charger/backlight file reading is tested on the PC
with fake files. **Nothing has run on the console yet.**

Works (expected, once tried on the console):
- the home screen, desktop mode, the built-in apps that need no network or
  sound: Terminal (BusyBox `sh`), Files, Editor, Notes, Calculator, Clock,
  Images, Task manager, Settings...
- battery % and charging sign, brightness and power-off **only on a kernel
  with the power driver** (`gma-native-power`, not yet proven). On today's
  kernel (`gma-native-keys`) the battery shows nothing, the brightness slider
  says "no backlight device here" and Power off says "not possible here" -
  nothing breaks.

Doesn't work yet:
- **sound** (no sound driver on the new kernel; music plays silently, volume
  says "no sound device here")
- **Wi-Fi, Bluetooth, internet**: no drivers yet. Web and Claude say
  "No network: the new Linux has no Wi-Fi driver yet". Wi-Fi/Bluetooth/USB
  sections in Settings find nothing.
- the game menu (TreeFrogUI / stock menu) and "Reboot" (not tried on the new
  kernel: it might just stop with the screen on, so it is switched off)
- Python, Arduino, Car and other apps that need tools from the card's
  `nzeus/bin`: that folder is not there (the card is never used read-write)
- everything NZEUS saves (settings, notes, screenshots, clock.txt) is in RAM
  and **gone after a power-off**. The Files app still calls the top folder
  "SD card" - it is `/tmp/nzeus-data`.

## Files and the SD card

- `NZ_DATA=/some/folder`: keep NZEUS's files there instead (a link
  `/tmp/nzeus-data` -> that folder). Refused on a FAT file system (that would
  be the card) or a folder that can't be written.
- The factory FAT partition only holds boot files and is not shown inside
  NZEUS (an old `sdcard-ro` link from earlier versions is removed at start).

## Build (my PC, WSL)

```
wsl -d Ubuntu -- bash scripts/build_nzeus_modern.sh
```
-> `apps/frontend-modern/mips/nzeus-modern` (static, stripped; uses the
buildroot toolchain `~/r36s/mipsel-buildroot-linux-gnu_sdk-buildroot` and
LVGL 8.3.1 in `~/r36s/src/lvgl`, like `scripts/build_nzeus_gui.sh`). Flags:
`-O2 -march=mips32r2 -mtune=74kc -mhard-float -EL -static`.
The script checks that the file is static and under 4 MiB (the most
`rescue-upload.py` takes).

Other compilers: `CC=mipsel-linux-gnu-gcc bash scripts/build_nzeus_modern.sh` (Ubuntu's
cross compiler) -> `mips/nzeus-modern-cloud`. Add `test` at the end to also
run the PC tests (hw_modern.c with fake files, and the qemu self-test that
saves `reports/gui/modern-home.ppm`/`.png`).

`mips/nzeus-modern-cloud` in git was built in the cloud with the Ubuntu cross
compiler (gcc 12, glibc 2.39) **for testing only**. For the console, build
`nzeus-modern` with the buildroot toolchain on the PC.

The RK3326 console (`ports/r36s-rk3326`): `NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh`
-> `arm64/nzeus-modern` (Ubuntu's `aarch64-linux-gnu-gcc`, `-mcpu=cortex-a35`,
static). With `test`, the self-test runs under `qemu-aarch64` and saves
`reports/gui/modern-home-arm64.ppm`.

## Other consoles: `/etc/nzeus/console.conf`

One program for every console port: the device names come from
`/etc/nzeus/console.conf` (`apps/nzeus-gui/console_conf.c`). **No file = the
HiChip names above, exactly as before.** A port's Debian overlay ships its own
file, e.g. `ports/r36s-rk3326/rootfs/debian/overlay/etc/nzeus/console.conf`:

| Key | Meaning |
|---|---|
| `fb_name`, `fb_format` | the framebuffer's name; `argb8888` (alpha at bit 24) or `xrgb8888` |
| `button_devices` | the console's own input devices, comma separated |
| `capacity_file`, `charger_file`, `levels_file`, `power_driver`, `backlight_file`, `ctl_dev`, `pcm_dev`, `headphones_file` | the `hw_modern.c` paths; `none` = not on this console |

The buttons also understand the standard gamepad codes mainline handhelds send
(`BTN_DPAD_*`, `BTN_SOUTH/EAST/NORTH/WEST`, `BTN_TL/TR/TL2/TR2`, `BTN_SELECT`,
`BTN_START`, `BTN_MODE` = FN, `BTN_THUMBL/R`). The volume is written to every
channel of the "Master Playback Volume" control (stereo codecs need both).
`NZ_CONSOLE_CONF=FILE` uses another file (tests).

## Run on the console

Only on a `7.2.0-rc5-nzeus-gma-native-*` kernel (the scripts refuse
anything else), and with nothing else using the screen (box-demo,
fb-pattern...). Everything is in RAM: no card, flash or raw-device writes.

1. Upload (once per boot; the upload tool refuses a name that already exists):
   ```
   python ports/r36s-hichip/diagnostics/rescue-upload.py apps/frontend-modern/mips/nzeus-modern --name nzeus-modern
   ```
   -> `/tmp/nzeus-tools/nzeus-modern`. `/tmp` is RAM: the file takes about
   3 MB of the ~39 MB, plus what NZEUS uses while running (about 3.5 MB of
   code and fixed data, plus LVGL's and the apps' memory - not measured on the
   console yet: `check-modern.sh` shows `MemAvailable`).
2. Start (in the background, 600 s by default - edit `LIMIT` in the script
   for longer, at most 3600):
   ```
   python ports/r36s-hichip/diagnostics/rescue-command.py apps/frontend-modern/run-modern.sh --seconds 20
   ```
   The log is `/tmp/nzeus-modern.log`: `DATA ...`, `GAMEPADS ready ...`,
   `BUTTONS ...` (should list r36s-keys, serializer-keys and the virtual
   "r36s-keys (virtual: game controllers)"), `NZEUS_MODERN_ACTIVE`, then `KEY ...` for
   each press and `ALIVE` every minute.
3. While it runs: `check-modern.sh` (read-only: running?, log, memory, AVP
   blank count). Stop early: `stop-modern.sh` (SIGTERM; NZEUS closes and the
   screen goes back to the firmware: `FIRMWARE_LAYER_RESTORE_REQUESTED`).
   At the time limit it stops the same way by itself.

Without a screen: `/tmp/nzeus-tools/nzeus-modern --selftest /tmp/m.ppm` runs
NZEUS in memory only (no fb, no buttons) and prints PASS/FAIL lines.

Things to look at on the first console run: the home screen in the right
colours (photo), every button (the log's `KEY` lines), the clock ticking,
that the picture survives the AVP blanks (`check-modern.sh`), the Terminal,
memory (`MemAvailable`), and that `stop-modern.sh` gives the screen back.

The power menu is available while Deck is running, including its built-in
apps. Press Power again within 350 ms of releasing it to open the menu;
the kernel uses the same delay before single-press sleep.
Full-screen programs that take over the display handle their own input;
the kernel still provides hold-to-power-off there, and single-press sleep
when `sleep_on_short_press` is enabled. The wake press is consumed by the
power driver: two fresh presses are needed to open the menu after waking.
The menu refuses to open while an App Store install, removal or repair, or
a Deck update install is running. It also checks again before a power action.
It preserves an open dialog beneath it when cancelled; a new dialog replaces
both layers. Its A/B hints follow the Controls setting. Shutdown and Reboot
use the same hardware paths as Settings. Sleep is offered by default when
the power driver, its wake IRQ and suspend-to-idle are available. Set
`power_sleep=off` in `settings.ini` to hide it. This does not enable the
kernel's separate `sleep_on_short_press` setting.
