# console.conf: what this console is

Every NZEUS Deck console has a small text file, `/etc/nzeus/console.conf`, that says
what the console is and where its hardware is. The Deck reads it at start
(`apps/nzeus-gui/console_conf.c`), and any app can read it too, for example to pick
an emulator build, scale its screen or warn that a console is too small for it.

One file per console port, in the port's system overlay:

| Console | File |
|---|---|
| R36S V2.7 clone, HiChip E3100 | `ports/r36s-hichip/rootfs/debian/overlay/etc/nzeus/console.conf` |
| R36S, Rockchip RK3326 (board R36S-V12) | `ports/r36s-rk3326/rootfs/debian/overlay/etc/nzeus/console.conf` |

## Format

```
# a comment (also after a value)
key = value
list_key = one, two, three
```

One `key = value` per line, spaces around `=` and the commas are ignored, the last
line with a key wins. Keys are lower case, values at most 159 characters. A key a
console doesn't set is simply missing: read it with a default.

From C inside the Deck: `console_conf_get("cpu_cores", "1")`. From a shell:

```sh
cores=$(sed -n 's/^[[:space:]]*cpu_cores[[:space:]]*=[[:space:]]*\([^#[:space:]]*\).*/\1/p' /etc/nzeus/console.conf | tail -n 1)
```

## What the console is (for apps)

| Key | Meaning | HiChip E3100 | RK3326 |
|---|---|---|---|
| `arch` | Debian's processor type (`dpkg --print-architecture`): which build to run | `mipsel` | `arm64` |
| `soc` | the chip | `hichip-e3100` | `rk3326` |
| `cpu` | the processor core | `mips-74kc` | `cortex-a35` |
| `cpu_cores` | how many cores | `1` | `4` |
| `ram_mb` | memory Linux can use, in MB | `128` | `1024` |
| `board` | the marking on the board | `hc16e3100v20` | `r36s-v12` |
| `gpu` | 3D graphics: `none` (draw in software) or the GPU's name | `none` | `mali-g31` |
| `screen_width`, `screen_height` | the screen in pixels (the aspect ratio follows from these) | `640`, `480` | `640`, `480` |
| `buttons` | the buttons it has, from: `up down left right a b x y l1 l2 r1 r2 l3 r3 select start fn volume_up volume_down power` | no `l3`/`r3` | all |
| `analog_sticks` | how many real analog sticks | `0` (its sticks are wired to the D-pad and the face buttons) | `2` |
| `battery_display` | `percent`, or `bars` on a console without a fuel gauge (its percent is a guess) | `bars` | `percent` |
| `turbo` | `yes` if the console has a Turbo mode (see below), `no` if not | `yes` | `no` |
| `avp` | the second CPU emulators can draw on, or `none` | `hc16xx-scpu` | `none` |

Use them for minimum requirements too: an app that needs 256 MB can check `ram_mb`,
one that needs the right stick can check `analog_sticks` and `buttons`.

## Where the hardware is (for the Deck)

The HiChip console uses the Deck's built-in defaults for these, so its file leaves them out.

| Key | Meaning |
|---|---|
| `fb_name` | the screen's framebuffer name (`/sys/class/graphics/fb0/name`) |
| `fb_format` | `argb8888` (alpha byte) or `xrgb8888` (none) |
| `button_devices` | the console's own input devices, comma separated |
| `stick_devices`, `stick_swap_xy`, `stick_invert_x`, `stick_invert_y` | the analog sticks' input device and directions |
| `capacity_file`, `charger_file`, `levels_file`, `power_driver` | battery and charger (`none` = not on this console) |
| `backlight_file`, `ctl_dev`, `pcm_dev`, `headphones_file` | screen light and sound |
| `cpu_name` | the processor line in Settings > About |
| `version_file` | where the release's VERSION file is |
| `turbo_tool` | the port's Turbo tool (default `/usr/local/sbin/nzeus-turbo`; `none` = no Turbo here) |
| `usb_role_switch` | the USB controller's role switch (Settings > USB) |

## Turbo mode (for apps and ports)

A console with `turbo = yes` can run in two modes, which the user changes in the Deck's power
menu ("Reboot to Turbo" / "Reboot to Normal"). On the HiChip console Normal is 900 MHz with the
FPU, Turbo is 1188 MHz without the FPU and with the second CPU (AVP) drawing for emulators.
The mode is fixed when the kernel starts, so it only changes with a restart.

The mode changes at runtime, so it is not in console.conf. The console's own tool writes it to
`/run/nzeus/mode.conf` at every boot (same `key = value` format, read it like console.conf):

| Key | Meaning |
|---|---|
| `mode` | `normal` or `turbo` |
| `avp_force` | `yes` in Turbo: an emulator that can use the console's `avp` should use it, with its tested settings, without asking |
| `avp` | the last probe: `ready`, `stuck` (the second CPU does not answer: only a reboot helps) or `off` (Normal mode) |

An emulator that cannot start the second CPU writes one line (why) to `/run/nzeus/avp-failed`.
The Deck then shows the rocket in red. The file is gone after a reboot.

The Deck talks to the console only through the port's Turbo tool (`turbo_tool`, three commands):

```
nzeus-turbo status            prints mode=... and avp=... and refreshes mode.conf
nzeus-turbo set normal|turbo  chooses the mode for the next start (no reboot); non-zero exit = failed, nothing changed
nzeus-turbo boot              run once at power-on: writes mode.conf
```

A port that adds Turbo sets `turbo = yes` and ships its own tool with these commands. The Deck
needs no change. The HiChip port: `ports/r36s-hichip/README.md`, "Turbo mode".

## Adding a key

Add it to every console's file in the same change, with a line in the tables above.
Keep names short, lower case, with `_` between words.
