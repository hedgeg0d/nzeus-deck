# Debian 12 (arm64) for the R36S with a Rockchip RK3326

Builds the NZEUS SD Linux for this console on the PC (WSL Ubuntu). Adapted from
`../../../r36s-hichip/rootfs/debian/`; nothing here touches the HiChip build.

## Build

1. The kernel (see `../../kernel/README.md`): Linux v7.2 + this port's patches,
   built in `~/src/linux-v7.2` with output in `~/src/build-r36s-v12`.
2. The Deck for 64-bit ARM: `NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh test`
3. The Bluetooth helper for 64-bit ARM: `NZBT_ARCH=arm64 bash core/deck-modern/bt/build.sh`
4. This image:

```sh
wsl -d Ubuntu -- bash ports/r36s-rk3326/rootfs/debian/build-debian.sh
```

Output (in `~/nzeus-rootfs-rk3326/out/`, never in the repo):

| File | Goes to |
|---|---|
| `rootfs.ext4` | partition 2, label `nzroot` (4 GiB) |
| `boot/Image`, `boot/rk3326-r36s-v12.dtb`, `boot/extlinux/extlinux.conf` | partition 1 (FAT) |

The card keeps the console's own Rockchip boot area (idbloader, U-Boot, trust)
before partition 1. Partition 3 (`nzdata`, ext4) is `/data`.

Then run the privacy scan on the root folder (lab rule: every build):

```sh
wsl -d Ubuntu -u root -- env NZ_PRIVATE_WORDS_DIR=<folder with the private lists> \
    bash ports/r36s-rk3326/rootfs/debian/privacy-scan-image.sh ~/nzeus-rootfs-rk3326/rootfs
```

## What differs from the HiChip image

- arm64 packages, plus `kmod` (drivers are modules, loaded from `/etc/modules`)
  and `openssh-client` (scp for the PC)
- the kernel's modules in `/lib/modules/<release>`; the release name must contain
  `-nzeus` (the USB scripts refuse other kernels)
- `/etc/nzeus/console.conf`: this console's screen, buttons, battery and sound
  names for NZEUS Deck
- `/etc/nzeus/sdroot.conf` + `/etc/fstab`: p1 boot (locked read-only by
  nzeus-rootcheck), p2 root, p3 data
- left out: the HiChip RAM release, Vol-/serial pin switch, zram, battery log,
  USB host-mode tools, the static MIPS Dropbear and the FAT-root installer image

## Not done yet

- PC tests for this port's scripts (the HiChip `test-debian-pc.sh` checks HiChip files)
- an emoji pack (`python tools/make_emoji.py`): without it text shows no emoji pictures
- putting the files on a card: a separate, reviewed step (never automatic)
- nothing here has run on the console yet
