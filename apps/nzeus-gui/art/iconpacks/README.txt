Icon packs (Settings > Appearance > Icons). See docs/specs/2026-11-29-icon-packs-design.md.

glossy/        NZEUS LAB's own glossy icons, 144 x 144 (NZEUS Deck's licence, GPL-3.0).
flat/          the flat icons, 144 x 144, rendered by render_flat.sh from:
  papirus-svg/   icons from the Papirus icon theme
                 (https://github.com/PapirusDevelopmentTeam/papirus-icon-theme),
                 GPL-3.0: see papirus-svg/COPYING
  flat-own/      icons drawn for NZEUS Deck in the same flat style (GPL-3.0)
flat-sources.tsv  which SVG each flat picture comes from

After changing a picture: bash render_flat.sh (flat only, needs rsvg-convert),
then python apps/nzeus-gui/tools/make_icon_packs.py (makes core/deck-modern/icons/).
