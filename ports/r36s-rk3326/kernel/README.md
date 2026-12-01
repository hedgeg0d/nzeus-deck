# Kernel patches: R36S (board R36S-V12)

Apply to mainline Linux **v7.2** (see `../upstream-manifest.json`):

```sh
git clone --depth 1 --branch v7.2 https://github.com/torvalds/linux.git
cd linux
git apply ../ports/r36s-rk3326/kernel/0001-drm-panel-nv3051d-add-R36S-V12-panel.patch
git apply ../ports/r36s-rk3326/kernel/0002-arm64-dts-rockchip-add-R36S-V12-board.patch
git apply ../ports/r36s-rk3326/kernel/0003-phy-rockchip-inno-usb2-keep-OTG-port-on-without-VBUS.patch
```

| Patch | What it does |
|---|---|
| `0001-drm-panel-nv3051d-add-R36S-V12-panel.patch` | Lets each NV3051D panel entry have its own start-up routine, and adds the R36S panel (149 start-up commands, 640x480, 4 lanes) |
| `0002-arm64-dts-rockchip-add-R36S-V12-board.patch` | Adds `rk3326-r36s-v12.dts`: screen, backlight, 17 buttons, analog sticks, volume keys, LEDs, sound, battery/charger, SD card, debug serial, USB-C OTG port both ways (5 V switch GPIO3_A4) |
| `0003-phy-rockchip-inno-usb2-keep-OTG-port-on-without-VBUS.patch` | New board property `nzeus,vbus-not-wired` on the PHY's otg-port: this board never feeds VBUS to the SoC, so the PHY must not suspend the port for "no cable" (without it, dr_mode "otg" hangs dwc2 at the first gadget restart) |

`r36s-rk3326.config` lists the kernel options this board needs on top of the
arm64 `defconfig`: the release name `-nzeus-rk3326` (the NZEUS start-up scripts
refuse other kernels), the drivers the first boot needs built in, the screen,
sound, battery and stick drivers as modules, and the USB gadget functions for the
serial shell and USB network. Merge it from a path without spaces
(`scripts/kconfig/merge_config.sh` breaks on "nzeus lab").

## Where the values come from

- Pins, regulator voltages, battery curve, screen timing and start-up commands:
  the board's own shipped device tree (read from a backup, not kept in this repo).
- Button map and stick wiring: cross-checked against ROCKNIX's
  `rk3326-gameconsole-eeclone.dts`, whose 17 button pins all appear in the board's
  own tree.
- Every RK817 regulator voltage in the board file equals the shipped tree's value
  (checked by program, 14 of 14).

## Checked on the PC (2026-11-28)

- Both patches apply cleanly to an untouched v7.2.
- `rockchip/rk3326-r36s-v12.dtb` builds with `W=1`: 0 warnings (same as the
  mainline `rk3326-odroid-go3.dtb`).
- `panel-newvision-nv3051d.o` builds with `W=1`: 0 warnings; `checkpatch.pl` clean.
- Full build with `r36s-rk3326.config` (arm64 defconfig + fragment): `Image`, all
  modules and the dtb build with 0 warnings or errors; the panel, Rockchip DRM,
  RK817 charger and codec, adc-joystick, iio-mux and Panfrost modules are all produced.

**Not hardware tested.** Nothing here has booted on a console yet.

## Still to check on the hardware

- Analog sticks: described like `rk3326-odroid-go3.dts` (`gpio-mux` + `io-channel-mux`
  + `adc-joystick`), switch select GPIO2_C0/B7 and enable GPIO2_B4. Measured on test
  card 16 (2026-11-30): left stick = mux 3 (left/right, left = high) + mux 1 (up/down,
  up = high), right stick = mux 0 (left = low) + mux 2 (up = low); the board file now
  maps ABS_X/ABS_Y = mux 3/1 with reversed ranges, ABS_RX/ABS_RY = mux 0/2. Which pair
  belongs to which stick comes from the L3/R3 presses in the test log (each nudged its
  own stick); the ranges (0..1023) are still the ADC's full scale, not measured ends.
- Two extra pins in the shipped tree's button list (GPIO3_D2, GPIO3_D3): purpose unknown.
- USB host power switching: no switch pin in the shipped tree; the OTG port starts
  as a USB device.
- The `gameconsole,` prefix is not a registered vendor prefix, so these patches are
  not ready to send upstream as they are.
