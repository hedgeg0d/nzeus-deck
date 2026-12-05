# Games apps for NZEUS Deck: the contract

This is for developers of programs the App Store installs from a GitHub release:
the Games app, emulators ("players"), cores, and other apps that Debian 12
doesn't have. It says what a release must contain, where its files go, what
install and remove do, and how the Games tile and the Settings "Emulators" page
appear. The design behind it is section 13 of
`docs/specs/2026-11-28-app-store-design.md`.

Your program stays in your own repository. NZEUS Deck only lists it and
installs the exact release the owner tested.

## 1. How a release gets into the store

1. You publish a GitHub release with one file attached per processor type
   (section 2): `NAME-VERSION-mipsel.tar.gz` for the HiChip consoles,
   `NAME-VERSION-arm64.tar.gz` for the RK3326 ones. (A program that is only a
   script needs just one file for all of them.)
2. The owner tries each file on a console of that type.
3. The owner adds one row per file to `core/deck-modern/appstore/nzeus-apps.tsv`:
   the processor type, the version, the file's address and its SHA-256.

### Processor types

NZEUS Deck runs on more than one kind of console, and a program is built for
one kind of processor. The list's first line is `#nzeus-apps 2`, and its 2nd
column says which processor a row's download is for, the way Debian names it:

| `arch` | Consoles | Program |
|---|---|---|
| `mipsel` | HiChip R36S clones (V2.7, HiChip E3100) | MIPS32r2, little-endian, hard float (32-bit) |
| `arm64` | RK3326 consoles (XRE3326W, R36S-V12) | AArch64, little-endian (64-bit) |
| `all` | every console | no program file of its own (a shell script) |

An app has one row per processor type, all with the same name (and usually the
same version). A console shows and installs only its own row, so an app without
a row for that console simply isn't in its store. A name may not have both its
own row and an `all` row for the same console. Before installing, the console
also checks every program file in the download (the program, a core's
library): one made for another processor is refused, so a file pinned to the
wrong row never runs.

(The older first line `#nzeus-apps 1` has no `arch` column: every row in it is a
`mipsel` download.)

A row may have an 11th field, **parts**: the names of other rows that go with
this app, split by spaces (for the Games app: its emulators and cores). The
app's page in the store then lists them under the app itself, each saying
whether it is installed; the D-pad picks a row and the usual buttons install,
open, update or remove it. Parts are only offered: nothing is installed
without the user choosing it. A part with no row for a console is left off its
page there. A list that uses this field needs a NZEUS Deck that knows it (older ones
take a longer row as damaged and hide the NZEUS apps shelf).

There is no "latest": a new version reaches users only when the owner pins it
(a new row with the new address and checksum). The store then offers
"Update to version N". A download whose SHA-256 differs from the row is refused.

The address must be exactly
`https://github.com/OWNER/REPO/releases/download/TAG/FILE`. Branch archives and
`/releases/latest/` addresses are refused.

## 2. What the release file contains

One `.tar.gz`, at most 64 MB, at most 256 MB unpacked. The files sit at the top
level, with no folder around them:

| File | Needed | What |
|---|---|---|
| `nzeus-app.txt` | yes | the description (below) |
| the program | yes (not for a core) | a Linux program for the row's processor type (section 1): `mipsel` = MIPS32r2, little-endian, hard float; `arm64` = AArch64. Static is best: it may use only what the NZEUS system image has |
| the license | yes | its full text, for example `gpl.txt` |
| `README.txt` | recommended | how to use it, which game files it opens, which BIOS files it can use |
| `icon.png` | optional | 64 x 64 (kept for later store versions; not shown yet) |
| `screenshot.png` | optional | 640 x 480 from the console (kept for later; not shown yet) |

Only plain files and folders. No links, device files, absolute paths or `..`.
Set-user-ID bits are dropped. Everything is installed read-only (644), except
the program named in `run=`, which gets 755.

**Never** include game files (ROMs, disc images) or BIOS files. A release with
them is not listed.

### `nzeus-app.txt`

One `key=value` per line:

```
name=nzeus-ps1
version=1.0
title=PlayStation
type=player
run=nzeus-ps1 -iso {file}
files=.cue .iso .pbp
system=psx
license=gpl.txt
```

| Key | Needed | Meaning |
|---|---|---|
| `name` | yes | the same as in the store's list: `a-z 0-9 + . -`. Not `cores`, `saves`, `roms` or `bios` |
| `version` | yes | the same as in the store's list |
| `title` | recommended | the name people see |
| `type` | recommended | `hub` (the Games app), `player` (an emulator program), `core` (a part the Games app loads, not a program of its own), `app` (anything else; the default) |
| `run` | yes, except for a core | the program (a path inside the archive) and its options, split at spaces. `{file}` is replaced by the game the user picked |
| `settings` | the Games app | the options that open its own settings screen, for example `--settings` |
| `files` | players | the file endings it opens (big or small letters both match) |
| `system` | players and cores | the game system: `psx`, `megadrive`, `nes`, `snes`, `gb`, `gbc` or `gba` |
| `license` | yes | the license file's name inside the archive |

## 3. Where files go

These folders are on every console. They are set in two places, which change
together: the top of `core/deck-modern/nzeus-apps.sh` and the top of
`apps/nzeus-gui/nzapps.c`.

| What | Where | Who writes it |
|---|---|---|
| the Games app, players | `/data/nzeus/deck/nzeus/games/NAME/` | the store (install, update, remove) |
| cores | `/data/nzeus/deck/nzeus/games/cores/NAME/` | the store |
| other apps | `/data/nzeus/nzapps/NAME/` | the store |
| saves | `/data/nzeus/deck/nzeus/games/saves/SYSTEM/` | your program |
| games (ROMs) | `/sdcard/nzeus/games/roms/SYSTEM/` | the user (from a PC, or the Files app) |
| BIOS files | `/sdcard/nzeus/games/bios/` | the user |

`/data` is an ext4 image on the card (about 1 GB, safe on power loss).
`/sdcard` is the card's big FAT32 partition, so users can copy games from any
PC. FAT doesn't keep Linux permissions or links, and file names with
non-English letters may not come through.

## 4. What install, update and remove do

**Install** (`nzeus-apps.sh install NAME`, run as root by the store):

1. It checks the internet and sets the clock if needed (HTTPS needs a right
   clock).
2. It downloads the pinned file into `/data/nzeus/nzapps/.download`.
3. It checks the size, the **SHA-256**, and that the archive holds only plain
   files and folders with safe names.
4. It unpacks into a temporary folder. It checks `nzeus-app.txt` (name and
   version match the row, a known type, a safe `system`) and that the program
   is there.
5. It fixes the permissions (section 2) and moves the folder to its place
   (section 3).
6. For `type=hub` or a `system`, it makes the user's folders if they are
   missing: `roms/SYSTEM` and `bios` (each with a short note file) and
   `saves/SYSTEM`.
7. It records the app in `/data/nzeus/deck/nzeus/appstore/installed.txt`.
8. `hub` and `app` types get a Home tile. Players and cores are opened from
   the Games app.

If any step fails, nothing is left behind and an older installed version is
kept.

**Update** is an install over the old version. The new version is moved into
place before the old folder is deleted.

**Remove** deletes the app's own folder and its Home tile, nothing else.
**Never** `roms`, `bios` or `saves`: those are the user's.

## 5. How your program is started

The Deck hands over the whole screen (`hw_fullscreen_run`) and waits until your
program ends. Then it takes the screen back and redraws. Your program draws on
`/dev/fb0` (or the GE) and reads the buttons from `/dev/input/event*`.
Button presses made while it runs are not passed on to the Deck.

Game controllers (USB or Bluetooth) need nothing extra: the Deck types their
buttons into a virtual device that is also named `r36s-keys` and sends the
console's own key codes (see `apps/frontend-modern/README.md`, "Game
controllers"). Open **every** device named `r36s-keys`, `serializer-keys` or
`r36s-power-button` (the console has 3, the virtual one makes 4; keep room for
at least 4, better 8) and treat their keys together.

It is started as
`env HOME=SAVES NZ_GAMES_ROMS=... NZ_GAMES_BIOS=... NZ_GAMES_SAVES=... NZ_GAMES_CORES=... PROGRAM OPTIONS`.

- `HOME` is `saves/SYSTEM` for an app with a `system`, otherwise `saves`.
  Keep settings and memory cards under `HOME`. (The Deck reaches
  `/data/nzeus/deck/nzeus` through a link, so the path may start
  `/tmp/nzeus-data/nzeus/games/saves`: the same folder.)
- `NZ_GAMES_ROMS`, `NZ_GAMES_BIOS`, `NZ_GAMES_SAVES` and `NZ_GAMES_CORES` are
  the folders in section 3. Use them, not fixed paths, so the layout can move.
- **Turbo mode.** On a console with `turbo = yes` (`docs/CONSOLE-CONF.md`), the Deck may be in
  Turbo mode. `/run/nzeus/mode.conf` then says `avp_force = yes`: a player that can draw on the
  console's second CPU (`avp` in console.conf) should do it, with its tested settings. If it
  cannot start it, it writes the reason to `/run/nzeus/avp-failed` and goes on without. A player
  without such support ignores all of this. It must not touch the second CPU's registers when it
  does not use it, and must put them back on exit (also after a crash it can catch).
- **The Games app** (`hub`) is started with the options in `run=`, from its
  Home tile (the Games tile) or from the store. Settings > Emulators >
  "Emulators app settings" starts it with the options in `settings=` instead.
- **A player** opened from the store (without the Games app) first gets a
  list of the user's games in `roms/SYSTEM` that end in one of its `files`
  endings (one folder level down, at most 32, A to Z). The chosen one goes into
  `{file}`. With no games, the user sees where to copy them.
- **A core** isn't started by the Deck. The Games app loads it from
  `NZ_GAMES_CORES/NAME/`.

## 6. The Games tile and the Settings "Emulators" page

Both exist **only while the Games app (`type=hub`) is installed**. A Deck
without it shows no games anywhere.

- **The Games tile** is the Games app's own Home tile. It sits on the extra
  Home pages (page 2 onward), never on the first page of 12 apps. Installing
  the Games app adds it; removing it takes it away. It shows `title=` (keep it
  short: about 12 letters fit, so `Games` is good).
- **The Settings "Emulators" page** shows the Games app's name and version, where
  games, BIOS files and saves go, and a **"Emulators app settings"** button that
  starts the Games app with its `settings=` options.
- **One check** decides both: `nzapps_games_app()` in `apps/nzeus-gui/nzapps.c`
  is 1 while a `type=hub` app is installed in `games/NAME/`. Deck code that
  shows anything about games must use it.

## 7. Try it

`tools/appstore/games-placeholder/` is a placeholder Games app in exactly this
shape. Its program only fills the screen for 3 seconds. `make_release.py` packs
it into a release file and prints the row for `nzeus-apps.tsv`. Installing it
proves the hook: the Games tile appears on the extra Home pages and Settings
gets its Emulators page. Removing it takes both away.
