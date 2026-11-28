# Status: R36S (RK3326) port

Updated 2026-11-28.

**Stage: planning, first kernel parts written.** The board file and the screen
driver patch are written and build cleanly on the PC (see [kernel/](kernel/README.md)).
No kernel or system image has been booted on a console yet. Nothing below is a
hardware result.

## Known from the hardware investigation

- Board **R36S-V12** (dated 2023-08-18), chip RK3326, power chip RK817, 1 GB DDR3L.
- Ships with a vendor U-Boot 2017.09 and a vendor Linux 5.10 kernel (ArkOS based),
  started through `extlinux/extlinux.conf` on a GPT SD card: `boot` (FAT),
  `root` (ext4), games (exFAT).
- Screen: 640x480 MIPI DSI, 4 lanes. Its start-up commands use the NewVision
  NV3051D page-select pattern but differ from the three panels the mainline
  NV3051D driver already knows (rg351v, rg353p, rk2023).
- Buttons: 19 buttons on their own chip pins, two analog sticks on the chip's
  ADC, volume keys on the ADC, power key on the RK817.
- Two serial headers. The 3-hole RX/TX/GND header idles at 3.0 V (the live debug
  port candidate); the 4-pad GND/RX/TX/VCC header idles at 1.8 V (a separate
  low-voltage port). The shipped system's debug console is UART5 at 1,500,000 baud.
- No flash chip: the board's SPI-flash footprint is empty, so everything is on the SD card.
- No Wi-Fi chip was seen on the board.

## Built and checked on the PC (2026-11-28), not yet on the console

- Kernel 7.2 (`7.2.0-nzeus-rk3326`) with the board file and panel patch: Image,
  dtb and 1,657 modules, 0 build warnings.
- NZEUS Deck for arm64 (`apps/frontend-modern/arm64/nzeus-modern`, 2.9 MB static):
  all PC tests pass, self-test under qemu-aarch64 passes with this port's
  `console.conf`.
- Bluetooth helper for arm64 (`core/deck-modern/bt/nzeus-bt-arm64`): 230 unit and
  112 flow checks pass under qemu-aarch64.
- Debian 12 arm64 image (`rootfs/debian/`): builds, 15 image checks pass
  (arm64, modules, `/etc/modules`, console.conf, card layout, USB shell, no
  HiChip-only scripts, no private keys, Python runs), privacy scan clean.

## Still to do

- `usbnet/`: the scripts are generic (configfs, any USB controller) but untested
  on this console's dwc2 port; `usbnet-up.sh` now accepts the `-nzeus-rk3326` kernel.
- PC tests for this port's own scripts.
- Putting kernel + image on a test card, and the first boot with the serial log.
