# App Store for NZEUS Deck: design

Date: 2026-11-28. Status: **approved by the owner on 2026-11-28.** Nothing here is
built yet.

## 1. What it is and why

An **App Store** screen inside NZEUS Deck. It lists **every Debian 12 program that
really runs on the console, and nothing that doesn't**, sorted into friendly
categories. With the console's buttons you install a program, open it, or
remove it. Under the hood it is Debian's own `apt`, using Debian 12's official
mipsel servers.

Who it is for, in order:

1. **New users from GitHub who have never used Linux.** They should never need to
   know that `apt` exists. They see a list, press A, wait, and it is done. Every
   message is in plain words, never raw Debian error text.
2. **Tinkerers** who want to browse what this small console can really do. The
   list doubles as a menu of what's possible.

Why the list must be filtered: the console has no desktop graphics system (its
kernel has a plain framebuffer, `CONFIG_DRM` is off) and about 115 MiB of RAM.
Most of Debian's picture games and desktop programs would install and then fail
to open. A store full of programs that don't run is worse than no store.

## 2. Goals, non-goals, anti-goals

**Goals**
- Show only programs that pass an automatic "runs here" check (section 4).
- Programs the owner has tried on a real console carry a **Tested on the console**
  label and come first; everything else that passed is labelled **Should run**.
- Install, open and remove with buttons: A = install / open, Y = remove,
  X = search, B = back.
- Safe on a small machine: checks before installing, progress on screen, plain
  error messages, nothing half-installed, the Deck's own parts can't be removed.
- Testable on the PC like every other Deck app (`bash build_nzeus_gui.sh pc`).

**Non-goals (not in version 1)**
- Updating the list from nzeuslab.com (version 2, section 9).
- Programs that need a desktop screen (X11, Wayland, GTK, Qt, SDL video).
- Programs that install a background service (servers, daemons): they cost RAM
  all the time, even when not used. 733 of the passing programs do this.
- Updating already-installed Debian programs ("upgrade all"). Plain `apt upgrade`
  in the Terminal still works for tinkerers.
- Packages outside Debian 12 `main` (no `contrib`, no `non-free`, no other sources).

**Anti-goals (would make it a failure even if it "works")**
- A new user installs something from the store that then doesn't start.
- An install that fails half-way leaves the console broken or the Deck won't start.
- The store removes or replaces part of NZEUS Deck itself.
- The store offers game files (ROMs, disc images) or anything pirated. It offers
  programs from Debian `main` only, all of them free software.
- Long freezes: the Deck screen must stay responsive while apt works.

## 3. Facts this design rests on

- The Deck (`nzeus-modern`) is started by init and runs as **root**, so it can run
  `apt-get` directly. No password prompt and no `sudo`.
- `apt` already works on the console. `/etc/apt/apt.conf.d/90nzeus` turns off
  recommends, suggests and translations. `/etc/apt/preferences.d/90nzeus-no-systemd`
  blocks systemd, udev and dbus on purpose (RAM).
- The system image is built with **no apt package lists** (`build-debian.sh`
  deletes them), so the first install on a console must download Debian's list
  first (`apt-get update`).
- Debian 12 "bookworm" is the **last** Debian release for mipsel. Its program
  list will not grow, so the filtered list rarely needs rebuilding.
- **mipsel no longer gets Debian security updates** (checked 2026-11-28): the
  `bookworm-security` archive now lists only amd64, arm64, armhf, i386 and ppc64el
  (Debian's long-term support set). The main archive still serves mipsel at its
  final point release, 12.15 (July 2026). So what the store installs is frozen at
  that version. That is one more reason to leave out network servers (section 2).
- When Debian eventually moves bookworm from `deb.debian.org` to
  `archive.debian.org`, installs from the current `sources.list` stop working.
  `build-debian.sh` already knows the archive address (with
  `Check-Valid-Until "false"`).
- The Deck's own **Terminal app is line-based** (`terminal.c` runs `/bin/sh` through
  plain pipes, `process.c`). Programs that draw the whole screen (games, htop, mc,
  vim) don't work there. The Deck does have a real terminal screen, `vtwidget.c`
  (libvterm), with pseudo-terminal support (`vtw_spawn(..., use_pty=1)`), used
  today by the Claude app. The Linux 7.2 kernel has `CONFIG_UNIX98_PTYS=y` and
  the boot script mounts `/dev/pts`. (The comment in `vtwidget.c` saying "the
  console has no PTYs" dates from the old stock kernel.)
- Installed programs go into the **system image** (the 4 GB `nzroot` ext4 image on
  the card, mounted at `/`), not into `/data`. A Deck update (Update app) keeps
  them. Re-running `install.bat` writes a fresh system image, so they are gone
  after that (files in `/data` survive, and so do NZEUS apps, which live there).
  The store then offers to install them again (added 2026-11-30): `status`
  compares the image's `NZEUS_ROOTFS_BUILT=` line (`/etc/nzeus-rootfs-release`)
  with the one it noted in `/data/.../appstore/system-id.txt`. On a new system,
  store programs that are missing are moved from `installed.txt` to
  `reinstall.txt` (not forgotten, as a removal in the Terminal is) and reported
  as `LOST name`; the store asks "Install your N programs again?" once each
  time it opens (A = all of them in turn, B = not now, Y = `forget-lost`).
- The Update app (`app_update.c` + `core/deck-modern/nzeus-update.sh`) already shows
  how to run a long root job in the background, show progress and refuse to quit
  half-way. The App Store copies that pattern.
- The Update app gets updates **from the owner's own PC** only. GitHub users cannot
  use it, so they get a newer store list only with a new release (until version 2).

## 4. How big the list is (measured 2026-11-28)

Measured from Debian's own files for bookworm `main`, `binary-mipsel`
(`Packages.xz`, `Contents-mipsel.gz`, `Contents-all.gz`), on the PC:

| Step | Count |
|---|---|
| All Debian 12 packages for mipsel | 60,889 |
| ...that are programs (put a command in `bin/`, `games/` or `sbin/`; not `lib*`, `-dev`, `-doc`, `-dbg`, `fonts-*`, `-data`, `-common`) | 12,473 |
| ...that don't need a desktop screen and aren't blocked by the no-systemd rule | **7,555 (strict) to 9,133 (loose)** |
| ...minus programs that install a background service | about 6,800 (strict) |

"Strict" throws a program out if *anything* it pulls in needs X11. "Loose" only
throws it out if the program itself directly needs a desktop toolkit, X, Wayland,
SDL or OpenGL. Example: `mpg123` is out under strict (an audio library it uses
pulls in an X library) but runs fine in a terminal. The emulator test (section 5,
step 4) decides those edge cases, so expect roughly **6,500 to 8,000** in the end.

What's in there (loose count): about 200 terminal games (2048, NetHack, nInvaders,
Tetris clones, chess engines, Sudoku, text adventures), 666 Python packages, 75
electronics tools (avrdude, sigrok-cli), 53 ham-radio tools (direwolf), plus git,
vim, tmux, nmap, minicom, mc, btop, w3m and more.

Known casualty: `i2c-tools` needs `udev`, which the Deck blocks. See section 10.

## 5. The approach: where the list is made

Considered:

- **A. Build the list on the PC, ship it inside the Deck.** A PC script does the
  filtering and testing and writes one list file, which goes into the system image
  and through the signed Update app. Works offline; the console does no heavy work.
- **B. Build the list on the console.** Always fresh, but filtering 60,000 packages
  in 115 MiB is very slow and the emulator test can't run there.
- **C. Download the list from nzeuslab.com.** Updates without a new release, but
  needs a hosted file and a signing key; little gain while Debian 12 is frozen.

**Chosen (owner, 2026-11-28): A for version 1, then add C in version 2** as an
extra: the list built into the Deck always works, and a newer signed list from
nzeuslab.com is used when the console is online (section 9).

## 6. Design

### 6.1 The list-building script (PC)

New: `tools/appstore/build_catalog.py` (Python 3, runs in WSL or Linux).

1. Downloads `Packages.xz`, `Contents-mipsel.gz` and `Contents-all.gz` for bookworm
   `main` mipsel (plus `bookworm-updates` and `bookworm-security` `Packages.xz`,
   so sizes and versions are current). It checks them against Debian's signed
   `InRelease` file with `gpgv` and `debian-archive-keyring`.
2. Keeps programs (the rule in section 4) **and Python libraries** (owner,
   2026-11-28): packages named `python3-*` with no command, not `-dbg`, `-doc` or
   `-dev`. 3,063 of them pass the screen and no-systemd filter (for example
   `python3-requests`, `python3-smbus`, `python3-spidev`, `python3-usb`,
   `python3-pil`, `python3-yaml`). In the catalog their `label` works the same,
   their `command` is empty and their `kind` is `lib` (see 6.2).
3. Drops programs that need a desktop screen (the loose rule: a direct dependency
   on X11, Wayland, GTK, Qt, SDL, OpenGL and similar, or a section of `x11`,
   `gnome`, `kde` or `xfce`), programs whose dependencies can only be met by
   systemd / udev / dbus, programs with missing dependencies, and programs that
   ship an `/etc/init.d/` script.
4. Drops heavy ones: a total install (with everything it pulls in) over 300 MB,
   or anything that pulls in Java, Node.js, Mono, GHC, databases or TeX.
5. **Emulator test** (the real judge): installs each survivor into a copy of the
   real NZEUS system image under `qemu-mipsel` (the same chroot method
   `build-debian.sh` already uses, with the same apt settings and pins). It checks:
   apt succeeds, and the main command starts and exits without crashing within
   10 seconds, trying `--version`, then `--help`, then `-h` (any exit code is
   fine; a crash, a missing library or a hang is a fail). For a Python library
   the check is `python3 -c "import MODULE"` (the module name comes from the
   package's files under `usr/lib/python3/dist-packages/`). Programs are tested in
   batches; a full run takes many hours, so the script keeps a results cache and
   only re-tests what changed.
6. Merges the hand-kept file `tools/appstore/tested.txt` (see 6.2).
7. Writes `catalog.tsv` and a short report (counts per step, the list of what failed
   and why) to `reports/appstore/`.

Sizes shown in the store are "about" sizes: the package plus everything it pulls
in **that is not already in the NZEUS system image** (the image's package list is
`ports/r36s-hichip/rootfs/debian/manifest/debian-rootfs-manifest.txt`). The exact
size comes from apt at install time (6.4).

### 6.2 The list files

**`catalog.tsv`**: one line per program, tab-separated, UTF-8, sorted by name:

```
name             category  kind  label  size_kb  version  command  keys   summary
2048             games     prog  T      180      0.20...  2048     A=up   Slide tiles to reach 2048
python3-serial   python    lib   T      420      3.5...   serial          Serial port access for Python
```

The first line is `#nzeus-appstore 1 built=YYYY-MM-DD debian=12.15`. Category keys, in screen
order: `games tools internet programming python electronics science media`.

- `kind`: `prog` = a program you open; `lib` = a Python library (then `command`
  holds the module name to `import`).
- `keys` (added in the build plan, between `command` and `summary`): the button
  overrides from `tested.txt` (6.6), for example `A=space Y=q`; empty for most rows.
- `category`: one of the store's categories (6.3), mapped from Debian's section.
- `label`: `T` = tested on the console, `S` = should run.
- `command`: what "Open" runs (for tested ones, written by hand in `tested.txt`;
  for others, the command matching the package name, else its first command).
- `summary`: Debian's one-line description, cut to 60 characters.

The first line is a header with the list's date and the Debian snapshot date.
About 10,000 lines (programs plus Python libraries), roughly 1 MB.

**`tools/appstore/tested.txt`** (hand-kept by the owner): one line per program tried
on a real console: name, the command to open it, an optional nicer description,
and the date tested. This file is how the "Tested" shelf grows.

**On the console:** `/usr/local/lib/nzeus/appstore/catalog.tsv` (mode 644). It ships
in the system image. To let the Update app deliver a newer one, `nzeus-update.sh`
and `tools/publish_update.py` get one new allowed kind, `appstore/catalog.tsv`
(mode 644), with the same signing, checks and rollback as the other kinds.

### 6.3 The screens

Opened from its own tile, the first tile on Home page 2 (6.7), and from the Tools
list (Home, then Y) as **App Store**. It follows the Deck's
existing look (themes, `nzlist`, hint bar, `nz_confirm`, `nz_prompt`).

```
 App Store                              7,012 programs
 ┌────────────────┬─────────────────────────────────┐
 │ Installed      │ 2048        Games    installed  │
 │ ★ Tested       │ NetHack     Games       6 MB    │
 │ Games          │ nInvaders   Games     0.2 MB    │
 │ Tools          │ ...                             │
 │ Internet       │                                 │
 │ Programming    │                                 │
 │ Python         │                                 │
 │ Electronics    │                                 │
 │   & Radio      │                                 │
 │ Science & Math │                                 │
 │ Sound & Video  │                                 │
 └────────────────┴─────────────────────────────────┘
  A Open   X Search   Y Remove   B Back
```

- **Left:** categories. **Installed** (what you installed from the store) and
  **★ Tested** come first. The rest are mapped from Debian sections: Games
  (`games`); Tools (`utils`, `admin`, `misc`, `text`, `shells`, `editors`,
  `otherosfs`); Internet (`net`, `web`, `mail`, `comm`, `news`, `httpd`);
  Programming (`devel`, `vcs`, `interpreters`, `golang`, `ruby`, `perl`, `php`,
  `haskell`, `ocaml`, `lisp`, `rust`, `javascript`); Python (`python`);
  Electronics & Radio (`electronics`, `hamradio`); Science & Math (`science`,
  `math`); Sound & Video (`sound`, `video`, `graphics`). Anything else goes to Tools.
- **Right:** the programs in that category, Tested ones first, then A to Z. Each
  row shows name, category, and either "installed" or the size.
- **A on a program** opens its details page: name, the summary, Tested or Should
  run (with a one-line explanation of what that means), size, version, and the
  buttons: **A = Install** (or **A = Open** if installed), **Y = Remove** (if
  installed from the store), **B = Back**.
- **X = Search:** the Deck's on-screen keyboard (`nz_prompt`); matches name and
  summary across all categories.
- **Big categories:** Tools has over 1,000 programs. `nzlist` creates real objects
  per row, so the store fills the list a page at a time (for example 100 rows,
  with L1/R1 or "More..." to go on) instead of creating thousands of rows.

**Where an installed program goes, and how you find it again:**
- On the card it goes where Debian puts it: the system image (`/usr/bin`,
  `/usr/games`, ...). It is a normal Linux command from then on.
- In the Deck: as a **tile on the Home screen's extra pages** (6.7), and in the
  store's **Installed** category. A on the tile, or **A = Open** in the store,
  starts it (6.6). Python libraries get no tile (there is nothing to open); they
  show in Installed only.
- The store keeps its own record in `/data/nzeus/appstore/installed.txt` (on `/data`,
  so it survives a reinstall; see 9).

### 6.4 Installing and removing safely

New helper: `core/deck-modern/nzeus-apps.sh` (POSIX sh, like `nzeus-update.sh`),
listed in `required-files.txt`. The app never builds apt command lines itself; it
calls the helper with one package name that must be in `catalog.tsv` (the helper
checks this too, and checks the name is only `[a-z0-9+.-]`).

Commands, and the lines it prints for the app to read:

| Command | Does | Prints |
|---|---|---|
| `status` | which catalog programs are installed; is apt in a broken state; when no job runs, forgets programs removed some other way (Terminal); after a new system image keeps them for the offer instead | `INSTALLED name`..., `LOST name`... (a new system took it away; still in the lists), `BROKEN` if `dpkg --audit` finds an interrupted install or dpkg left journal files in `/var/lib/dpkg/updates` |
| `plan NAME` | checks, then `apt-get -s install` (a dry run) | `DOWNLOAD kb`, `SPACE kb`, `EXTRA n` (packages pulled in), or `error <plain reason>` |
| `install NAME` | the real install | `STEP lists/download/install`, `PROGRESS percent`, `DONE` or `error <reason>` |
| `plan-remove NAME` | the remove dry run only (for the question) | `EXTRA n`, `ALSO name ...` (what else would go), or `error <reason>` |
| `remove NAME` | `apt-get remove` then `apt-get autoremove` | `DONE` or `error <reason>` |
| `forget-lost` | the owner said "Don't ask again": empties `reinstall.txt` | `DONE` |
| `repair` | `dpkg --configure -a`, a dry run of `apt-get -f install` (refused if it would remove an image package), then the real one | `DONE` or `error <reason>` |

Safety rules:

- **Only store programs can be removed:** `remove` refuses any package not in
  `/data/nzeus/appstore/installed.txt`. A dry run first (`apt-get -s remove`) must
  not remove any package from the NZEUS system image list; if it would, it
  refuses.
- **The install must not remove anything:** if the `plan` dry run shows any package
  being removed or anything blocked by the no-systemd pin, the helper refuses
  with a plain message.
- **No internet:** before downloading, the helper checks that Debian's server
  answers (a short `curl` to the mirror in `sources.list`). Message: "No internet.
  Connect to Wi-Fi in Settings, then try again."
- **Full card:** it reads free space on `/` (`df`). It needs the size apt reports
  plus 50 MB spare, plus room for Debian's list on the first install (about
  52 MB, measured). Message: "Not enough space: needs X MB, Y MB free."
- **The clock first:** the console has no clock battery and no network-time
  program (Debian's BusyBox has no `ntpd` applet). `nzeus-clock` only restores the
  last saved time, and on a fresh card the clock says 1970. Then apt refuses every
  download ("Release file ... is not valid yet"). This was seen in step 0. Before
  any apt work, if the year is older than the catalog's date, the helper sets the
  clock from the `Date:` header of Debian's own mirror (`curl -sI`), then runs
  `nzeus-clock save`. This needs no new package. apt still checks every signature,
  so the date only has to be roughly right.
- **Debian's list (first time and when old):** `apt-get update` runs only if the
  lists are missing or more than 7 days old. The source cache is turned off
  (`Dir::Cache::srcpkgcache ""`, added to `90nzeus`). apt already keeps the lists
  compressed (`.lz4`) by itself. Measured: about 1 minute, and about 52 MB on the
  card (18 MB of lists plus a 34 MB package cache). The screen says "Getting
  Debian's list of programs. First time only, about a minute."
- **Checking takes time:** working out what an install needs (the `plan` step: a
  dry run of 15 to 20 seconds on the console, then `apt-cache show` for the exact
  versions it lists, whose `Size` and `Installed-Size` give the sizes; never a real
  `apt-get install`, which with nothing to ask would simply install) takes about 30
  seconds (the `apt-cache` part is not measured yet), so the screen shows
  "Checking..." with a spinner during that time. The install that follows reuses
  the plan's sizes and only repeats the dry run (the safety checks).
- **RAM:** the helper makes sure zram swap is on (the existing `nzeus-zram`
  service) before running apt, and runs apt at low priority (`nice`), so the
  Deck stays responsive.
- **Battery:** below 30 % and not charging, it asks first: "Battery is low. Plug in
  the charger before installing."
- **One at a time:** a lock file `/run/nzeus-apps.lock` (like the Update app's);
  apt's own lock also protects it. The store refuses to start while the Update
  app is installing, and the other way round.
- **Not stopped half-way:** the job runs in its own session (`setsid`), so closing
  the store or a Deck restart doesn't kill apt. Pressing B during an install shows
  "Installing. Please wait until it's done" (as the Update app does). Reopening the
  store picks up the running job and its progress.
- **Progress:** `apt-get -o APT::Status-Fd=3` gives machine-readable progress; the
  helper turns it into `PROGRESS` lines. Its log goes to
  `/data/nzeus/appstore/last.log` (on the card, readable after a restart).
- **Failed install:** apt either completes or leaves an "interrupted" state. On any
  error the helper prints one plain reason (no internet, card full, Debian server
  didn't answer, download corrupted, not enough memory, "something went wrong,
  details in nzeus/appstore/last.log"). The store then runs `status`; if it shows
  `BROKEN`, the next screen offers **A = Repair**.
- **Power lost during an install:** on next open, `status` reports `BROKEN` and the
  store shows "An install was interrupted. Press A to repair." before anything
  else.
- **Debian's signatures:** apt only accepts packages signed by Debian's archive key
  (already on the image). The store never adds other sources and never turns off
  signature checks.
- **When Debian moves bookworm to the archive** (design call): if `apt-get update`
  reports the bookworm suite missing on `deb.debian.org`, the helper switches
  `sources.list` to `archive.debian.org` with `Check-Valid-Until "false"`, exactly
  as `build-debian.sh` does. That is the same Debian, signed with the same keys,
  so trust doesn't change. It never switches anywhere else. The
  `bookworm-security` line stays; apt just skips it for mipsel (a notice, not an
  error), and the helper must not report that notice as a failure.
- **No services started:** catalog programs don't ship init scripts (6.1 step 3),
  so nothing new starts in the background.

### 6.5 The app

New: `apps/nzeus-gui/app_appstore.c`, a new Tools entry (`APP_APPSTORE` in `home.h`,
added to the Tools list in `home.c`). States like the Update app: list, details,
checking (plan), confirm, installing (with progress), done, error, broken/repair.
It reads `catalog.tsv` once when opened (about 0.7 MB, freed on close) and runs
`nzeus-apps.sh` through `bgjob`. Test hooks like `app_update_state()` let the PC
tests read its state and texts.

### 6.6 Opening a program: the full-screen runner (design call)

The line-based Terminal app can't show full-screen programs, so the store gets
its own **program screen**: a full-screen `vtwidget` (80x24 or the largest grid
that fits 640x480 with the Deck's mono font) that starts the program on a
pseudo-terminal (`vtw_spawn(argv, 1)`), with `TERM=xterm-256color`.

Buttons, the same as the Claude app's terminal so the Deck stays consistent:
**A = Enter, B = Esc, Y = Ctrl+C, D-pad = arrow keys, X = on-screen keyboard**,
L1/R1 = Page Up/Down. **START** opens a small menu: "Send Ctrl+C", "Close the
program" (SIGTERM, then SIGKILL after 3 s), "Keyboard help". A USB keyboard works
fully. When the program ends, the screen says "Program ended (press B)" and B goes
back to the store.

Tested programs can override buttons in `tested.txt` (for example a game that
wants Space on A), so the Tested shelf feels right with the console's buttons.
"Should run" programs open with the default map and a one-line tip at the top
("START = menu, close the program").

Programs whose main command needs options to do anything (for example
`ffmpeg`) are still opened with no options: they print their own help, and the
screen stays open until B. For a tinkerer, the line-based Terminal app remains
the place for typing full commands.

**Python libraries** (owner: yes): no program screen. Their details page says
"Use it in Python: `import NAME`" and **A = Open Python** opens the Deck's Python
app.

### 6.7 Home screen pages (owner's idea, 2026-11-28)

Today Home is one page of 12 tiles (4 x 3, `home.c`). It becomes several pages:

```
 Page 1 (as today)          Page 2                      Page 3 (appears when needed)
 Terminal Files Editor Py   [App Store] 2048 NetHack mc  btop  vim  ...
 Car Web Electronics Ard    htop  nInvaders  tmux  git   ...
 Claude Media Tools Sett    w3m  minicom  ...  (more)
              ● ○ ○                     ○ ● ○                        ○ ○ ●
```

- **Page 1** stays exactly as it is today.
- **Page 2** starts with the **App Store** tile, then every program installed from
  the store, in the order they were installed.
- **More pages appear by themselves** when one fills up (11 programs fit on page 2,
  12 on each page after). When programs are removed, empty pages go away again.
  A brand-new console has two pages: page 1, and page 2 with only the App Store tile.
- **Moving between pages:** the D-pad going right from the right-hand column moves
  to the next page (left from the left column goes back); **L1/R1** jump a page.
  Dots at the bottom show which page you're on. (L1/R1 aren't used on Home today.)
- **Tiles for programs** show the program's name and an icon for its category
  (a game pad for Games, the Python icon for Python, a chip for Electronics &
  Radio, and so on), drawn in the Deck's icon style. Debian's own icons aren't
  used: most terminal programs don't have one.
- **Removing** a program in the store removes its tile. The details page in the
  store also has "Hide from Home / Show on Home", for people who install many.
- The list of Home tiles is kept in `/data/nzeus/appstore/home.txt` (one program per
  line, in order), so it survives Deck updates.
- **Not in version 1:** the desktop mode (Retro Blue) icons, and moving tiles around
  by hand.

## 7. Testing

**On the PC (part of `bash build_nzeus_gui.sh pc`)**, in `tests/fake_frontend.c`,
using a small `catalog.tsv` fixture and a pretend `nzeus-apps.sh` (the Update app's
tests work the same way). Checks:
- the store opens on Installed / Tested, categories show the right programs,
  Tested ones first, sizes and "installed" right;
- search finds by name and summary; an empty result says so;
- large categories page correctly (a fixture category with 1,000 rows);
- install flow: plan shows the size, the confirm question, progress, done,
  "Installed" updated; Open hands the right command to the Terminal;
- every error message (no internet, card full, server, broken) appears in plain
  words; B during install is refused; reopening during an install shows progress;
- remove only offered for store-installed programs;
- BROKEN at open shows the repair screen first;
- the program screen: Open starts the right command on a pseudo-terminal (the PC
  has PTYs), a fake full-screen program draws and receives the mapped buttons
  (A = Enter, D-pad = arrows, Y = Ctrl+C), START > Close ends it, B after the
  end returns to the store, and per-program button overrides from `tested.txt`
  apply;
- Home pages: page 1 unchanged; installing adds a tile to page 2; the 12th
  program makes page 3 appear; removing the last program on page 3 makes it go
  away; D-pad right from the right column and L1/R1 change page; the page dots are
  right; a Python library adds no tile; Hide from Home works; `home.txt` is read
  again after a restart. The theme previews (`pc_preview.c`) get page 2 in every
  theme.

**The helper (`core/deck-modern/tests/test_apps.py`, Linux/WSL)** with a fake
`apt-get`, `dpkg`, `df` and `curl` on `PATH`, like `test_helpers.py`: refuses names
not in the catalog or with odd characters, refuses removing Deck packages,
refuses an install that would remove something, space and network checks, lock
held, progress lines, interrupted state, repair.

**The list builder (`tools/tests/test_build_catalog.py`)** on a tiny fake
`Packages`/`Contents`: each filter rule keeps and drops the right packages,
Provides and "a | b" alternatives, loops in dependencies, tested.txt merge,
category mapping, TSV format.

**Emulator test** (section 6.1 step 5): run by hand on the PC when the list is
rebuilt; its report goes to `reports/appstore/`.

**On a real console (by the owner, before release):** first install on a fresh
card (with `apt-get update`, timing it and watching free RAM in Health), install
and open each Tested program, remove one, pull the Wi-Fi dongle during a download,
fill the card on purpose, pull the power during an install and then Repair.

## 8. First small version (version 1)

**Step 0 result (2026-11-28, GREEN console over Wi-Fi, Linux 7.2.0-rc5, Debian
12.15): both checks PASSED.** See section 11 for the numbers.

**Step 0, before any other build work (a gate):** two checks on the real console,
by hand over SSH: (1) `apt-get update` with the settings from 6.4 completes, with
its time and the peak memory written down; (2) a full-screen program runs on a
pseudo-terminal (for example `script -qc htop /dev/null` after installing htop).
If (1) runs out of memory even with zram, stop and bring it back to the owner
before building on it (the options are in section 10). If (2) fails, the program
screen needs a different design.

Release order (design call): the store can be built and PC-tested with
fixtures before any programs are tested, but **it is not released with fewer than
10 Tested programs**. An empty Tested shelf is hidden rather than shown empty.
`apply-overlay.sh` enforces this: it refuses a list with fewer than 10 `T` rows
unless `NZ_APPSTORE_UNTESTED=1` is set (a test image).

- The list builder with all filters and the emulator test.
- `catalog.tsv` in the system image and as an Update app kind.
- About **20 Tested programs** that the owner tries on the console first. Starting
  suggestions: 2048, nethack-console, ninvaders, moon-buggy, bastet, nudoku,
  tty-solitaire, cmatrix, sl, htop, btop, mc, ncdu, tmux, vim, git, w3m, nmap,
  minicom, avrdude, python3-serial, python3-numpy, mpg123.
- The App Store app: categories, Installed, Tested, search, details, install,
  open on the program screen, remove, repair.
- Python libraries in the catalog (Python category, Open goes to the Python app).
- Home screen pages with the App Store tile and a tile per installed program.
- The helper with every safety rule in 6.4.
- PC tests in all three places; the console checklist in section 7.
- README: one line under Apps, and a short "App Store" section.

## 9. Version 2 and later

- **Newer list from nzeuslab.com:** when online, the store checks for a newer
  signed `catalog.tsv` on the website. It's signed with its own key (the same
  method the Car app's guides already use: a public key in the helper, the private
  key never in Git or on the console). If the download or the signature fails, it
  keeps the list it has.
- **A web page of the list** on nzeuslab.com ("programs that run on NZEUS Deck"),
  made from the same `catalog.tsv`.
- ~~**"Reinstall my programs"** after a fresh `install.bat`~~: done 2026-11-30
  (see section 3: "Install your N programs again?").
- **Servers** as their own category (programs with background services), clearly
  marked as using RAM all the time.
- **Updates** for installed programs (Debian security updates).

## 10. Open questions

**Decide later (not blocking version 1):**

- **udev and `i2c-tools`:** `i2c-tools` (useful for the Probe and electronics) needs
  `udev`, which the Deck blocks to save RAM. Options: keep it blocked; ship a tiny
  stand-in package that satisfies the dependency without running udev; or
  measure what udev really costs here.
- **The strict/loose edge cases** (`mpg123`, `ffmpeg` and similar): the emulator
  test decides whether they start. Whether they are *useful* without a screen is
  a Tested-shelf question.
- **apt on 115 MiB:** settled by step 0 (section 11). The full bookworm list fits
  easily; no smaller list is needed.

## 11. Step 0 measurements (2026-11-28)

On the GREEN console over Wi-Fi (SSH), with the Deck running: Linux
7.2.0-rc5, Debian 12.15, 114 MB RAM (97 MB available at idle), 17 MB zram swap,
3.1 GB free on `/`. apt ran at `nice 10`. A small script on `/data` recorded,
once a second, the largest apt process (VmHWM), the lowest MemAvailable and the
lowest free swap.

| Job | Time | Biggest apt process | Lowest free RAM | Result |
|---|---|---|---|---|
| `apt-get update` (11.7 MB download at 427 kB/s) | 57 s | 43 MB | 60 MB | OK |
| dry run `install ninvaders` (2 packages) | 18 s | 67 MB | 68 MB | OK |
| dry run `install git` (9 packages) | 20 s | 68 MB | 80 MB | OK |
| dry run `install python3-serial` (1 package) | 15 s | 59 MB | 80 MB | OK |

The biggest-process number counts apt's 34 MB package cache file, which is read
from the card and doesn't really use up RAM. Free RAM never went below 60 MB, and
swap was hardly touched.

Full-screen check: `htop`, which is already in the system image, ran on a
pseudo-terminal (`script -qfc htop /dev/null`, `TERM=xterm-256color`, 80x24). It
drew its screen (CPU, Mem, Swp meters and the F10 Quit bar; 4.8 KB of terminal
output in 4 s), so pseudo-terminals work on the console. Showing that output in
the Deck's own `vtwidget` on the real screen is still to be checked during the
build.

Found on the way: the clock was at 1970 on this card, and apt refused to download
until it was set (now handled in 6.4). The console keeps Debian's lists (18 MB)
and package cache (34 MB) from this test. They're harmless, and the store would
download them anyway. The test logs are in `/data/nzeus/appstore-step0/`.

## 12. What's left to the builder

File and function names beyond those above, the exact paging size, the exact
wording of messages (plain words, sentence case, like the rest of the Deck),
the TSV header format, and how the emulator test batches and caches its runs.

## 13. NZEUS apps: programs that are not in Debian (added 2026-11-28)

Status: **asked for by the owner on 2026-11-28** (the rules below are his).
First user: a community PlayStation emulator, `github.com/hedgeg0d/nzeus-pcsx4all`
(GPL v3). More emulators by the same developer may follow (Mega Drive, NES, SNES,
Game Boy).

### 13.1 What it is

A shelf in the App Store, **NZEUS apps**, for programs made for this console
that Debian 12 doesn't have. The program stays in its developer's own GitHub
repository; the Deck only **lists** it. It is not built into the system image.
To a new user it works like the rest of the store: the same list, A = Install,
A = Open, Y = Remove. Its page says plainly that it comes from a community
developer, not from Debian or from NZEUS Deck, and shows its license.

### 13.2 The owner's rules

- **Only an exact release the owner tested is listed.** Its list row pins the
  version, the download address and the file's SHA-256. The helper refuses a
  download whose SHA-256 differs. There is no "latest": an app changes only when
  the owner pins a new version and checksum, and the store then offers
  "Update to version N".
- **No game files and no BIOS** are ever shipped, listed or downloaded by the
  store. Users add their own. A release that contains game or BIOS files must not
  be listed.
- **Simple for new users:** the same flow as Debian programs; clearly marked as
  from a community developer; the license shown.
- **A Games tile or a Settings "Games" page appears only when the Games app is
  installed**, so a Deck without games stays clean (13.7).

### 13.3 The list: `nzeus-apps.tsv` (hand-kept by the owner)

`core/deck-modern/appstore/nzeus-apps.tsv`, shipped next to `catalog.tsv` as
`/usr/local/lib/nzeus/appstore/nzeus-apps.tsv` (mode 644). First line
`#nzeus-apps 1`, then one tab-separated row per app (9 fields):

```
name       category version size_kb url              sha256   author    license  summary
nzeus-ps1  games    1.0     2600    https://github.com/hedgeg0d/nzeus-pcsx4all/releases/download/v1.0/nzeus-ps1-1.0.tar.gz
                                                     (64 hex) hedgeg0d  GPL-3.0  PlayStation emulator (PCSX4ALL)
```

- `name`: like a Debian name (`a-z 0-9 + . -`), and not the name of a Debian
  program in `catalog.tsv`.
- `url`: only `https://github.com/OWNER/REPO/releases/download/TAG/FILE`. Never a
  branch, never `latest`.
- `sha256`: 64 lower-case hex digits, of the file at that address.
- `size_kb`: the download's size (shown in the store, used for the space check).
- `parts` (optional 10th field, added 2026-11-29): other rows' names, split by
  spaces, that go with this app (the Games app's emulators and cores). Its page
  lists them under the app itself, each installed or not; the D-pad picks the
  row the buttons act on (install, open, update, remove).
  Only offered, never installed without the user's choice. The helper ignores
  it. A Deck older than this field takes a 10-field row as damaged.
- A damaged row hides the whole shelf (never a half list), like `catalog.tsv`.
- **Processor types (version 2, added 2026-11-30).** The first line became
  `#nzeus-apps 2` and every row got a 2nd column, `arch`: the processor type its
  download is made for, as Debian names it (`mipsel` for the HiChip consoles,
  `arm64` for the RK3326 ones), or `all` for a download that runs on every
  console (a script). An app has one row per processor type, with the same
  name; each console lists and installs only its own row (`nzeus-apps.sh` asks
  `dpkg --print-architecture`, the Deck knows what it was built for). A name with
  two rows that fit one console (its own and `all`) is damage. A version 1 list
  still works: every row in it is a `mipsel` download. A Deck older than
  version 2 shows no NZEUS apps with a version 2 list (it only ever gets one
  together with a new Deck: a new image, or an update). The installer also
  refuses any program file in a download that is made for another processor
  (the ELF header), so a release pinned to the wrong row never runs.
  `catalog.tsv` is per processor type too: its first line ends `arch=arm64` (none
  = `mipsel`), and the Deck refuses a list made for another type.

Why a separate file and not rows in `catalog.tsv`: `catalog.tsv` is made by a
script from Debian's files and has thousands of rows; this one is a handful of
rows written and checked by hand, and it carries the address and checksum.

### 13.4 What a release contains, where it goes, how it starts

The contract for developers is **`docs/GAMES-APPS.md`**: the release file and
its `nzeus-app.txt`, the folders, what install, update and remove do, how a
program is started, and how the Games tile and Settings page appear. In short:

- One `NAME-VERSION.tar.gz` (at most 64 MB, 256 MB unpacked): `nzeus-app.txt`,
  the program (a mipsel program for this console; static is best), the license
  text, a `README.txt`; `icon.png` and `screenshot.png` optional (kept for later
  store versions). Only plain files and folders. No games, no BIOS.
- `nzeus-app.txt` keys: `name`, `version` (both must match the list row),
  `title`, `type` (`hub` = the Games app, `player` = an emulator program,
  `core` = a part the Games app loads, `app` = anything else), `run`
  (`{file}` = the chosen game), `settings` (the Games app's settings options),
  `files` (endings), `system` (`psx megadrive nes snes gb gbc gba`), `license`.
- **Why not a `.deb`:** a `.deb` runs its own install scripts as root and goes
  into dpkg's database, which section 6.4 keeps for Debian's own signed
  packages. A plain archive in its own folder can't touch the system and is
  removed by deleting that folder.

**The folder layout** (agreed by the owner and hedgeg0d, 2026-11-28). All of it
is set in two places that change together: the top of `nzeus-apps.sh` and the
top of `nzapps.c`.

| What | Where |
|---|---|
| the Games app, players (the store installs, updates, removes) | `/data/nzeus/deck/nzeus/games/NAME/` |
| cores (the store) | `/data/nzeus/deck/nzeus/games/cores/NAME/` |
| other apps (the store) | `/data/nzeus/nzapps/NAME/` |
| saves (the programs) | `/data/nzeus/deck/nzeus/games/saves/SYSTEM/` (ext4: safe on power loss) |
| games, ROMs (the user) | `/sdcard/nzeus/games/roms/SYSTEM/` (the card's big FAT32 partition) |
| BIOS files (the user) | `/sdcard/nzeus/games/bios/` |

Remove and update touch the app's own folder only, never `roms`, `bios` or
`saves`. The names `cores`, `saves`, `roms` and `bios` can't be app names.

### 13.5 Installing, opening, updating, removing

The same helper and the same commands (`plan`, `install`, `plan-remove`,
`remove`, `status`); the helper sees from `nzeus-apps.tsv` that the name is an
NZEUS app. Steps in `docs/GAMES-APPS.md` section 4.

- **plan:** the clock check (HTTPS needs it), GitHub must answer, space on
  `/data` for twice the download plus 50 MB. Prints `DOWNLOAD kb`, `SPACE kb`,
  `EXTRA 0`.
- **install:** download, size, **SHA-256** ("The download is not the version
  that was tested, so it was not installed."), archive check, unpack into a
  temporary folder, description check, permissions (only the program runs),
  then the move into place; the user's folders are made when missing (with a
  note file); a Home tile for `hub` and `app` types only.
- **status:** `INSTALLED name`; also `NEWER name` when the owner pinned another
  version (the store offers **A = Update**); `OLD name` when the list no longer
  has it (it can still be removed).
- **open (the Deck, `nzapps.c`):** the Games app and apps start full screen
  through the Deck's existing hand-over (`hw_fullscreen_run`, as the Web app
  does with NetSurf), as `env HOME=SAVES NZ_GAMES_ROMS=... NZ_GAMES_BIOS=...
  NZ_GAMES_SAVES=... NZ_GAMES_CORES=... PROGRAM OPTIONS`. A player opened from
  the store first lists the user's games in `roms/SYSTEM` (its endings, one
  folder level down, at most 32); with none: "No games yet" and where to copy
  them. A core is opened from the Games app.
- **remove:** the app's own folder and its Home tile; the question says the
  user's games are kept.

### 13.6 In the store

- NZEUS apps have a shelf of their own, **NZEUS apps**, after Tested (hidden
  while the list has none). Rows say "community app". In every category,
  Installed, Tested and search, entries named as parts of another NZEUS app
  follow ordinary apps. Within each group the existing list order and search
  relevance apply. An unknown name and a reference to a Debian entry are ignored.
- The details page: the summary; "From a community developer: AUTHOR. Not part
  of Debian or NZEUS Deck."; "License: LICENSE (the full text is installed with
  it)."; "Tested on the console: version N." For games, the page shows the
  games, optional BIOS and saves folders;
  for an installed player or core it uses `system=` from its manifest. Before
  installation it shows the root folders and refers to the app's instructions.
  Then A = Install / Open / Update, Y = Remove, B = Back.

### 13.7 The Games tile and the Settings "Emulators" page

Both exist only while the Games app (`type=hub`) is installed. The check is
`nzapps_games_app()` in `apps/nzeus-gui/nzapps.c`.

- **The Games tile** is the Games app's own Home tile on the extra Home pages
  (never the first page of 12 apps). Installing adds it, removing takes it away.
- **Settings > Emulators** (the last section, hidden without the Games app): the
  Games app's name and version, where games, BIOS files and saves go, and a
  **Emulators app settings** button that starts the Games app with its `settings=`
  options.
- **Who builds what (agreed 2026-11-28):** NZEUS Deck builds the store side
  (this section), the hook, and a **placeholder Games app**
  (`tools/appstore/games-placeholder/`, with `make_release.py`) that proves it.
  hedgeg0d builds the real Games app, the emulators and per-game presets
  (settings only, matched by game serial), and plugs them into the hook.

### 13.8 Tests

- Helper (`test_apps.py`): a fake `curl` serves made-up releases. A good install
  lands in its folder with the right files and a Home tile; a wrong SHA-256, a
  list address that isn't a GitHub release (or uses `latest`), an archive with a
  link, `..`, an absolute path or no program, a too-big file, a description with
  the wrong name or version: each refused, with nothing left behind; `status`
  gives `INSTALLED`, `NEWER`, `OLD`; remove keeps the games folder; a Debian name
  in `nzeus-apps.tsv` is refused.
- Store (`fake_frontend.c`): the shelf and its marking, the details text with
  author and license, install through the fake helper, Open with no games (the
  message), Open with a game (the fake full-screen program gets the right
  program, file and `HOME`), Update offered for `NEWER`, the Games check.
- Console: the placeholder Games app and a stand-in emulator (the real one has
  no release yet) installed, opened and removed; a real GitHub download checked
  against its SHA-256.

### 13.9 Open

- **Many games:** the game list shows at most 32 (A to Z). The real Games app
  replaces it; a bigger list in the store is for later if needed.
- `icon.png` and `screenshot.png` are in the release format now so that later
  store versions can show them without asking developers again.
