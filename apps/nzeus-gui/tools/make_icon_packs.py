# Makes the icon packs the console uses from their sources:
#   apps/nzeus-gui/art/iconpacks/<pack>/<key>.png  (144 x 144, see-through background)
#   -> core/deck-modern/icons/<pack>/<size>/<key>.png  for size 72 (Home), 32 and 24 (lists)
# Each picture is made smaller here on the PC (smooth, "premultiplied" so the see-through
# edge pixels leave no dark rim), so the console only has to read it.
#
# Packs: glossy, flat (see docs/specs/2026-11-29-icon-packs-design.md).
# The flat sources come from SVGs: run art/iconpacks/render_flat.sh first after changing one.
#
# Usage:  python make_icon_packs.py          (Windows Python with Pillow is enough)
import os
import shutil
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
APP_DIR = os.path.dirname(HERE)                                   # apps/nzeus-gui
REPO = os.path.dirname(os.path.dirname(APP_DIR))
SRC = os.path.join(APP_DIR, "art", "iconpacks")
OUT = os.path.join(REPO, "core", "deck-modern", "icons")
PACKS = ("glossy", "flat")
SIZES = (72, 32, 24)


def keys_of(pack):
    d = os.path.join(SRC, pack)
    return sorted(f[:-4] for f in os.listdir(d) if f.endswith(".png"))


def main():
    keys = keys_of(PACKS[0])
    for pack in PACKS[1:]:                       # every pack has the same keys
        if keys_of(pack) != keys:
            missing = set(keys) ^ set(keys_of(pack))
            raise SystemExit(f"the packs don't have the same pictures: {sorted(missing)}")
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)                       # (only the made files live here)
    for pack in PACKS:
        for size in SIZES:
            os.makedirs(os.path.join(OUT, pack, str(size)))
        for key in keys:
            im = Image.open(os.path.join(SRC, pack, key + ".png")).convert("RGBA")
            if im.size != (144, 144):
                raise SystemExit(f"{pack}/{key}.png is {im.size}, not 144 x 144")
            for size in SIZES:
                small = im.convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")
                small.save(os.path.join(OUT, pack, str(size), key + ".png"), optimize=True)
    print(f"{len(PACKS)} packs x {len(keys)} pictures x {len(SIZES)} sizes -> {OUT}")


if __name__ == "__main__":
    main()
