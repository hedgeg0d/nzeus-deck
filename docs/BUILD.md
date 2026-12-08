# Build and test NZEUS Deck

## Building (PC side)

Use WSL Ubuntu on Windows or a Linux PC. The emoji fixture generator needs Python 3 and Pillow.

```bash
bash setup_lvgl.sh               # downloads LVGL 8.3.1
bash setup_test_tools.sh         # builds a PC copy of Dropbear for the tests
python3 tools/make_emoji.py --out apps/nzeus-gui/tests/emoji \
    --only 2764,1f389,1f44d,1f4f7,1f525,1f600,1f602,1f60d
bash build_nzeus_gui.sh pc       # builds the Deck for the PC and runs the GUI tests
bash build_nzeus_modern.sh       # cross-builds the console program (mipsel)
bash ports/r36s-hichip/validate-board.sh
NZEUS_KERNEL_TREE=/path/to/linux-hichip bash ports/r36s-hichip/build-experimental.sh
```

The kernel is [Siarhei Volkau's linux-hichip](https://github.com/SiarheiVolkau/linux-hichip)
(branch `hc16xx-7.2`, pinned in `ports/r36s-hichip/upstream-manifest.json`) plus the
board and driver work in `ports/r36s-hichip/`.

The factory bootloader only starts kernels wrapped with a key from the console's own
flash. That key **isn't in this repo**: the packaging tools read it from a NOR
backup of your own console. `ports/r36s-hichip/boot-analysis/` still needs adapting for a
backup other than the one it was developed with.

### Repo layout

The Deck is split into **shared parts** (the same on every console) and **ports**
(one folder per console's hardware). See [ports/README.md](../ports/README.md) for how
to add a new console.

| Folder | What it is |
|---|---|
| `apps/nzeus-gui/` | Shared: the Deck's apps (LVGL 8) and their PC tests |
| `apps/frontend-modern/` | The console program: screen, buttons, sound, battery |
| `apps/probe/`, `apps/bootlogo/` | NZEUS Probe board code, the power-on picture |
| `core/deck-modern/` | Shared: helper programs the Deck calls (Wi-Fi join, Bluetooth, updates) |
| `ports/r36s-hichip/` | The R36S V2.7 (HiChip E3100) port: device tree, drivers, USB networking, rescue shell, SD-card boot ([PORT.md](../ports/r36s-hichip/PORT.md)) |
| `ports/r36s-hichip/rootfs/debian/` | Builds the Debian 12 (mipsel) system image, with a privacy scan |
| `installer/`, `tools/` | `install.bat` / `uninstall.bat`, signed app updates, release checks |

## Focused GUI tests

Individual checks for the PDF report, electronics tools, pictures and terminal are under [tools/gui/](../tools/gui/). The main GUI build commands above are still the entry points for the full PC suite and console build.

### Rerunning part of the GUI tests

The full PC suite (`bash build_nzeus_gui.sh pc tests`) takes about ten minutes, most of it the 16 ms pause
of every frame. To try one change quickly:

```sh
bash build_nzeus_gui.sh pc fake      # only the fake-frontend tests: no theme previews, no small test programs
```

and, in the same command, any of these variables (they are read by `tests/fake_frontend.c`, see `check()`):

| Variable | What it does |
|---|---|
| `NZ_TEST_NUMBERS=1` | prints `[n]` before every check, so you can name one by its number |
| `NZ_TEST_FROM=n or text` | the checks before it are not printed and its frames run faster (2 ms instead of 16 ms; `NZ_TEST_SKIP_US` changes that); normal speed from it on. The code before it still runs: the later checks need what it set up |
| `NZ_TEST_UNTIL=n or text` | stops after that check and prints how many failed so far |
| `NZ_TEST_MATCH=text` | prints only the checks with that text in them (a failed check is always printed) |
| `NZ_TEST_FRAME_US=us` | the pause of every frame for the whole run (default 16000) |

For example, `NZ_TEST_FROM="Power: Sleep is hidden" NZ_TEST_UNTIL="Power: wake support also requires" bash build_nzeus_gui.sh pc fake`
runs only the Power menu checks (add `NZ_TEST_NUMBERS=1` first to see every check's number).

Short frames are a speed-up for development, not a replacement for the full run: the clock the timers use runs
faster by the same factor, and a frame still takes 16 ms while a helper program started by the core is running,
but a few timing-dependent checks (Car, App Store, terminal history) can fail only in the fast prefix.
