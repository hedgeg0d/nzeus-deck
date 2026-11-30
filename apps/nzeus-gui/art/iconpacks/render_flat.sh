#!/bin/bash
# Renders the flat pack's sources: each SVG in flat-sources.tsv -> flat/KEY.png, 144 x 144,
# transparent background. Needs rsvg-convert (Debian/Ubuntu: librsvg2-bin). Run from anywhere:
#   bash apps/nzeus-gui/art/iconpacks/render_flat.sh
set -e
cd "$(dirname "$0")"
mkdir -p flat
grep -v '^#' flat-sources.tsv | while IFS=$'\t' read -r key svg; do
    [ -n "$key" ] || continue
    rsvg-convert -w 144 -h 144 -a -o "flat/$key.png" "$svg"
done
echo "flat: $(ls flat/*.png | wc -l) pictures"
