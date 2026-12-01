#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

if [[ $# != 1 ]]; then
    echo "Usage: $0 OUTPUT_DIR" >&2
    exit 2
fi

here=$(cd -- "$(dirname -- "$0")" && pwd)
out=$(mkdir -p -- "$1" && cd -- "$1" && pwd)
work=${NZ_RK3326_LOADER_WORK:-$(mktemp -d /var/tmp/nzeus-rk3326-loader.XXXXXX)}
work=$(cd -- "$work" && pwd)
cross=${CROSS_COMPILE:-aarch64-linux-gnu-}
jobs=${JOBS:-$(nproc)}

uboot_commit=07d0dd0c5dfeab8bf05723bb4d6a7af454cd53ab
tfa_commit=4ec2948fe3f65dba2f19e691e702f7de2949179c
export SOURCE_DATE_EPOCH=1793683113 LC_ALL=C TZ=UTC
# Build only from U-Boot's TPL and TF-A's BL31, irrespective of the caller's build environment.
unset ROCKCHIP_TPL ROCKCHIP_BL31 TPL BL31 BL32 BL32_EXTRA1 BL32_EXTRA2

get_source() {
    local name=$1 url=$2 commit=$3
    local source=$work/$name
    if [[ -d "$here/sources/$name" ]]; then
        if [[ ! -d "$source" ]]; then
            cp -a -- "$here/sources/$name" "$source"
        fi
    else
        if [[ ! -d "$source/.git" ]]; then
            git init -q -- "$source"
            git -C "$source" fetch -q --depth=1 "$url" "$commit"
            git -C "$source" checkout -q --detach FETCH_HEAD
        fi
        if [[ $(git -C "$source" rev-parse HEAD) != "$commit" ||
            -n $(git -C "$source" status --porcelain --untracked-files=no) ]]; then
            echo "$name must be the clean pinned commit $commit" >&2
            exit 1
        fi
    fi
}

echo "Build directory: $work"
get_source u-boot https://github.com/AndreRenaud/u-boot-r36s.git "$uboot_commit"
get_source trusted-firmware-a https://github.com/ARM-software/arm-trusted-firmware.git "$tfa_commit"

compile=$(mktemp -d "$work/compile.XXXXXX")
make -C "$work/trusted-firmware-a" -j"$jobs" PLAT=px30 CROSS_COMPILE="$cross" \
    BUILD_BASE="$compile/tf-a-out" BUILD_STRING="NZEUS TF-A v2.12.0" bl31
bl31=$compile/tf-a-out/px30/release/bl31/bl31.elf
test -s "$bl31"

uboot=$work/u-boot
build=$compile/u-boot-out
mkdir -p -- "$build"
cp -- "$here/r36s-nzeus.config" "$work/r36s-nzeus.config"
make -C "$uboot" O="$build" CROSS_COMPILE="$cross" r36s_defconfig
(
    cd -- "$work"
    "$uboot/scripts/kconfig/merge_config.sh" -m -O "$build" "$build/.config" "$work/r36s-nzeus.config"
)
make -C "$uboot" O="$build" CROSS_COMPILE="$cross" olddefconfig
while IFS= read -r setting; do
    if ! grep -qxF -- "$setting" "$build/.config"; then
        echo "Required U-Boot setting was not applied: $setting" >&2
        exit 1
    fi
done < <(grep -E '^CONFIG_|^# CONFIG_' "$work/r36s-nzeus.config")

make -C "$uboot" -j"$jobs" O="$build" CROSS_COMPILE="$cross" \
    LOCALVERSION= BL31="$bl31" BINMAN_ALLOW_MISSING=0 all

image=$build/u-boot-rockchip.bin
size=$(stat -c %s -- "$image")
# The image starts at LBA 64. NZEUS' first partition starts at LBA 32768.
if ((size <= 0 || size > (32768 - 64) * 512)); then
    echo "The bootloader image does not fit before the BOOT partition: $size bytes" >&2
    exit 1
fi
# Confirm both boot stages are present at their on-card addresses.
test -s "$build/tpl/u-boot-tpl.bin"
python3 - "$build" <<'PY'
import pathlib
import sys

build = pathlib.Path(sys.argv[1])
image = (build / "u-boot-rockchip.bin").read_bytes()
idbloader = (build / "idbloader.img").read_bytes()
fit = (build / "u-boot.itb").read_bytes()
# Binman starts at LBA 64 and places the FIT at the absolute LBA 16384.
fit_offset = (16384 - 64) * 512
if not idbloader or not fit or len(idbloader) > fit_offset:
    sys.exit("The loader components are empty or overlap each other")
if not image.startswith(idbloader) or image[fit_offset:] != fit:
    sys.exit("The packed image does not match its ID block and FIT")
PY
"$build/tools/dumpimage" -l "$build/u-boot.itb" > "$work/bootloader-image.txt"
grep -q "Firmware: *atf-1" "$work/bootloader-image.txt"
strings "$build/u-boot.bin" > "$work/bootloader-strings.txt"
grep -qxF 'bootcmd=sysboot mmc 1:1 fat ${scriptaddr} /extlinux/extlinux.conf' "$work/bootloader-strings.txt"

# Include complete corresponding sources and the exact instructions used to build them.
bundle=$(mktemp -d "$work/source-bundle.XXXXXX")
folder=$bundle/NZEUS-RK3326-bootloader-source
mkdir -p -- "$folder/sources"
for name in u-boot trusted-firmware-a; do
    if [[ -d "$work/$name/.git" ]]; then
        git -C "$work/$name" archive --prefix="$name/" HEAD | tar -x -C "$folder/sources"
    else
        cp -a -- "$here/sources/$name" "$folder/sources/$name"
    fi
done
cp -- "$here/build-standalone-loader.sh" "$here/r36s-nzeus.config" "$here/README.md" "$folder/"
cp -- "$build/.config" "$folder/u-boot-build.config"
printf 'U-Boot %s\nTF-A %s\nCross-compiler %s\n' \
    "$uboot_commit" "$tfa_commit" "$("$cross"gcc -dumpfullversion)" > "$folder/BUILD-INFO.txt"

tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner \
    -C "$bundle" -cf - NZEUS-RK3326-bootloader-source | gzip -n > "$bundle/bootloader-source.tar.gz"
install -m 0644 -- "$image" "$out/u-boot-rockchip.bin"
install -m 0644 -- "$bundle/bootloader-source.tar.gz" "$out/bootloader-source.tar.gz"
sha256sum -- "$out/u-boot-rockchip.bin" "$out/bootloader-source.tar.gz"
