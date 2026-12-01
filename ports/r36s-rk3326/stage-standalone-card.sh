#!/bin/bash
# Stage the complete RK3326 boot partition and the reserved SD boot area.
set -euo pipefail

card=${1:?Usage: stage-standalone-card.sh CARD_DIRECTORY LOADER_DIRECTORY}
loader=${2:?Pass the directory produced by build-standalone-loader.sh}
binary=$loader/u-boot-rockchip.bin
sources=$loader/bootloader-source.tar.gz
if [[ ! -s $binary || ! -s $sources ]]; then
    echo "The standalone Rockchip loader or its corresponding source archive is missing." >&2
    exit 1
fi

# Keep the GPT in sectors 0–33 and partition 1 at LBA 32768. The Rockchip
# SD loader starts at LBA 64. Zero the rest of the reserved area.
sector=512
reserved_first=34
loader_first=64
partition_first=32768
boot_size=$((1024000 * sector))
loader_size=$(stat -c %s "$binary")
if (( loader_size < sector || loader_size > (partition_first - loader_first) * sector )); then
    echo "The standalone Rockchip loader does not fit in the reserved card region." >&2
    exit 1
fi

tmp=$(mktemp -d)
trap 'rm -f -- "$tmp/bootarea.bin" "$tmp/boot.img" "$tmp/readback"; rmdir -- "$tmp"' EXIT
truncate -s $(((partition_first - reserved_first) * sector)) "$tmp/bootarea.bin"
dd if="$binary" of="$tmp/bootarea.bin" bs="$sector" seek="$((loader_first - reserved_first))" conv=notrunc status=none

truncate -s "$boot_size" "$tmp/boot.img"
mkfs.fat -F 32 -n NZEUS_BOOT -i 4e5a4555 "$tmp/boot.img" >/dev/null
mmd -i "$tmp/boot.img" ::/nzeus ::/extlinux
for file in nzeus/Image nzeus/rk3326-r36s-v12.dtb nzeus/VERSION extlinux/extlinux.conf; do
    mcopy -i "$tmp/boot.img" "$card/boot/$file" "::/$file"
    mcopy -i "$tmp/boot.img" "::/$file" "$tmp/readback"
    cmp -- "$card/boot/$file" "$tmp/readback"
    rm -f -- "$tmp/readback"
done
fsck.fat -n "$tmp/boot.img" >/dev/null

mkdir -p "$card/standalone"
gzip -n -6 -c "$tmp/bootarea.bin" > "$card/standalone/bootarea.bin.gz"
gzip -n -6 -c "$tmp/boot.img" > "$card/standalone/boot.img.gz"
(cd "$tmp" && sha256sum bootarea.bin boot.img | sed 's#  #  card/standalone/#') >> "$card/SHA256SUMS"
