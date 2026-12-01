# Standalone RK3326 bootloader

This build supplies the boot stages for the NZEUS Deck R36S-V12 / XRetro Engine
XRE3326W installer. U-Boot comes from
[André Renaud's R36S board port](https://github.com/AndreRenaud/u-boot-r36s/tree/07d0dd0c5dfeab8bf05723bb4d6a7af454cd53ab).
His [Buildroot configuration](https://github.com/AndreRenaud/buildroot-r36s/blob/r36s-2026.08/configs/r36s_defconfig)
pins the same commit and uses Rockchip's BL31 binary. NZEUS builds BL31 for
PX30 from [Trusted Firmware-A v2.12.0](https://github.com/ARM-software/arm-trusted-firmware/tree/v2.12.0).
U-Boot's own PX30 TPL initializes DDR3 and the build uses no Rockchip firmware blobs.

The NZEUS configuration makes U-Boot load `/extlinux/extlinux.conf` from the
first partition of its MMC 1 SD slot. It uses an in-memory environment and lets
the NZEUS kernel initialize the display with the V12 panel sequence.

## Build

Run this on Ubuntu or Debian as an ordinary user. Build dependencies include
`aarch64-linux-gnu-gcc`, GNU make, GCC, Git, Bison, Flex, python3-dev,
python3-setuptools, python3-pyelftools, python3-libfdt, Swig, libssl-dev,
libgnutls28-dev, libfdt-dev, gzip and GNU tar. Ubuntu packages include
`gcc-aarch64-linux-gnu` and `build-essential`.

```sh
bash build-standalone-loader.sh /path/to/output
```

The build fetches pinned source commits. A copy of this recipe from the
generated source archive uses its included source trees. The script uses a new WSL
temporary directory by default. To reuse the pinned source checkouts, set
`NZ_RK3326_LOADER_WORK` to an existing path without spaces. Each build compiles
in a fresh subdirectory. Output contains
`u-boot-rockchip.bin` and `bootloader-source.tar.gz`. The source archive includes
both complete source trees, their license files, and the build recipe.

The installer places the bootloader at sector 64 on the new card. The regular
NZEUS BOOT partition follows at sector 32768. Building checks image size and
the TPL and BL31 entries. The resulting loader needs a cold-boot test on the
supported physical board, including opening Home and rebooting. The author
tested his own R36S image with a different BL31 binary.
