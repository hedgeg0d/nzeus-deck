# Icon packs: Glossy, Flat and Classic

2026-11-29. Status: being built (branch retro-tile, together with the Retro Games tile).

## What and why

The Deck's icons are one-colour line drawings that every theme paints in its
accent colour. They are clean but all alike: on Home nothing stands out, and the
App Store has no icons at all. Icon packs give each app and category its own
coloured picture, and let the owner choose the look.

**Settings > Appearance > Icons** (settings.ini `icons=`):

| Value | Look |
|---|---|
| `glossy` (default) | Glossy rounded-square app icons, each its own colour (like a phone). Home tiles have no box behind them; the selected tile is highlighted. |
| `flat` | Flat icons in the Papirus style (a Linux desktop look), on Home's usual tiles. |
| `classic` | Today's line icons in the theme's colour (nothing changes). |

## Where the pictures are used (version 1)

- Home, page 1: the 12 tiles, bigger (72 px) in Glossy and Flat.
- Home, program pages: a program's own icon if the pack has one, else its
  category's icon. The App Store tile too.
- App Store: an icon in front of each category (24 px) and each program row
  (32 px): the program's own, else its category's.
- Not in version 1: the desktop mode, the Tools menu, Settings' own lists. They
  keep the line icons.

## Files

- Sources (checked in): `apps/nzeus-gui/art/iconpacks/glossy/<key>.png` and
  `.../flat/<key>.png`, 144 x 144 with transparency. Flat ones are rendered from
  Papirus SVGs (`art/iconpacks/papirus-svg/`, GPL-3.0, see its COPYING) or drawn
  for NZEUS in the same style (`art/iconpacks/flat-own/*.svg`).
- `apps/nzeus-gui/tools/make_icon_packs.py` (Pillow) makes the sizes the console
  uses: `core/deck-modern/icons/<pack>/<size>/<key>.png`, size 72, 32 and 24.
  The PC tests check that the made files match the sources.
- On the console: `/usr/local/lib/nzeus/icons/<pack>/<size>/<key>.png` (copied by
  the rootfs overlay). `NZ_ICON_DIR` points elsewhere (PC tests).

## Keys

- Apps: `terminal files editor python car web electronics arduino claude media
  settings appstore wifi retro-games taskmanager calculator notes clock
  screenshot about power keyboard bluetooth images music themes`
- Categories: `cat-installed cat-tested cat-nzeus cat-games cat-tools
  cat-internet cat-programming cat-python cat-electronics cat-science cat-sound`
- Programs: `prog-<name>` for the store's name, e.g. `prog-2048`, `prog-btop`.

## The program side

`iconpack.c`: reads the setting, loads a key's PNG for a size once (lodepng),
keeps it as RGB565 + alpha (LV_IMG_CF_TRUE_COLOR_ALPHA) in a small cache, and
frees the cache when the pack changes. A missing file returns NULL and the
caller falls back to the line icon, so a damaged or partial pack never breaks a
screen. Colour pictures are drawn without the theme's recolour.

## Rules

- No picture copies a trademarked character or logo (greed and ninvaders have
  their own original characters).
- Papirus is GPL-3.0 like the Deck; its licence travels with the files.
