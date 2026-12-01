# Port: R36S with a Rockchip RK3326 (board R36S-V12)

| | |
|---|---|
| Console | R36S-style handhelds on board **R36S-V12**, e.g. ASLI "XRetro Engine" XRE3326W |
| Chip | Rockchip **RK3326**: 4x ARM Cortex-A35, 64-bit (arm64), Mali-G31 GPU |
| Power chip | Rockchip **RK817**: battery, charger and sound in one chip |
| RAM | 1 GB DDR3L (2x Samsung K4B4G1646E) |
| Screen | 3.5" 640x480 IPS, MIPI DSI, 4 lanes; NewVision NV3051D family controller |
| Controls | D-pad, A/B/X/Y, L1/L2/R1/R2, Select, Start, FN, two analog sticks, volume, power |
| Not this port | R36S clones with a HiChip chip: see [`../r36s-hichip/`](../r36s-hichip/PORT.md) |
| Kernel | Mainline Linux **7.2** (arm64), pinned in [`upstream-manifest.json`](upstream-manifest.json) |
| System | Debian 12 (arm64) on the SD card, same NZEUS Deck apps as every port |
| Status | **Planning.** Nothing boots yet. |

## Why mainline Linux

The kernel these consoles ship with is a vendor build without published source, so it
cannot be fixed, extended or shipped here. Mainline Linux already has a driver for
almost every part of this board (see [README.md](README.md)), and several RK3326
handhelds already have mainline board files to start from.

## How it starts (no special boot method needed)

The console boots the normal Rockchip way: the chip's boot ROM loads a bootloader
from the start of the SD card, which reads `extlinux/extlinux.conf` from the first
partition and starts Linux. So this port needs none of the HiChip port's
`fatroot/`, AVP or flash-chip work.

## What works

Nothing yet: this port is at the planning stage.

## Not done yet

Everything. The plan, in order, is in [README.md](README.md).

## Hardware-specific parts in the shared folders

These live outside this folder and still assume the HiChip console. Each needs a
per-console setting (never a copied file) before this port can run the Deck:

- `../../apps/frontend-modern/nzeus-modern.c`: screen id `hc16xx-gma-argb`, button
  devices `r36s-keys` / `serializer-keys` / `r36s-power-button`, sound card `R36S`,
  and a MIPS-only build
- `../../installer/` and `../../tools/r36s_card.py`: recognise the HiChip card and its
  scrambled boot sector, not this console's normal GPT card
