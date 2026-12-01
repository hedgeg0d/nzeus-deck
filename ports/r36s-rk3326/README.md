# R36S (RK3326) port: plan

**What works today and how to install it: [STATUS.md](STATUS.md).** The plan below
is how the port was built.

How this port will be built, step by step. Each step ends in something that can be
checked. Nothing here writes to a console's original SD card: all tests use a
separate test card, and the original card is backed up first.

## Mainline Linux 7.2 support for each part

Checked against the `v7.2` tag on 2026-11-28 (source files present):

| Part | Mainline driver | Notes |
|---|---|---|
| Chip, clocks, pins, SD | `rk3326.dtsi` / `px30.dtsi` | Same base as the mainline RK3326 handhelds |
| Screen link | `drm/rockchip/dw-mipi-dsi-rockchip.c` | PX30/RK3326 DSI is supported |
| Screen controller | `drm/panel/panel-newvision-nv3051d.c` | Needs a new panel entry: this console's start-up commands differ |
| GPU | `drm/panfrost` | Mali-G31 (Bifrost) |
| Buttons | `gpio-keys` | 19 buttons, each on its own pin (pin list from the console's own device tree) |
| Analog sticks | `input/joystick/adc-joystick.c` | ADC channels 0-3 |
| Volume keys | `input/keyboard/adc-keys.c` | ADC |
| Battery + charger | `power/supply/rk817_charger.c` | RK817 |
| Sound | `sound/soc/codecs/rk817_codec.c` | RK817 codec + speaker amp |
| Backlight | `pwm-backlight` | |

Closest existing board file: `rk3326-anbernic-rg351m.dts` (same chip, screen size,
RAM type and power chip).

## Steps

1. **Serial console first.** Measure the voltage on the board's GND/RX/TX/VCC pads,
   then connect a matching USB-serial adapter (receive only to start). This shows
   boot messages even when the screen stays black.
2. **Device tree.** *Written, PC-checked:* [`kernel/`](kernel/README.md) patch 0002,
   `rk3326-r36s-v12.dts`. Builds with 0 warnings; analog sticks still to add.
3. **Screen driver patch.** *Written, PC-checked:* [`kernel/`](kernel/README.md)
   patch 0001, an R36S panel entry for the NV3051D driver (149 start-up commands,
   640x480, 4 lanes). Compiles with 0 warnings, `checkpatch.pl` clean.
4. **Kernel build.** Mainline v7.2 (see `upstream-manifest.json`), arm64, our config
   plus the patches above. Build on the PC only; build scripts never flash.
5. **First boot on a test card.** Bootloader + our kernel + a tiny rescue system.
   Pass = boot messages on the serial console, then a picture on the screen.
6. **Debian 12 arm64.** *Built on the PC:* [`rootfs/debian/`](rootfs/debian/README.md)
   makes `rootfs.ext4` (+ kernel modules) and the boot files; privacy scan clean.
   Moving the files both ports share into `../../core/` is planned separately:
   [`rootfs/SHARED-WITH-HICHIP.md`](rootfs/SHARED-WITH-HICHIP.md).
7. **NZEUS Deck.** *Done on the PC:* per-console settings (`/etc/nzeus/console.conf`,
   see `apps/frontend-modern/README.md`), gamepad button codes, an arm64 build whose
   self-test passes under qemu. Running it on the console is still to do.
8. **Card tools and installer.** Teach `installer/` and `tools/` to recognise this
   console's normal GPT card next to the HiChip one.

## Rules for this port

- The console's original card is never written. Use a separate test card.
- No maker firmware, keys, card images or the vendor device tree in this repo.
- No hardware claim without hardware evidence (serial log, photo, live readout).
