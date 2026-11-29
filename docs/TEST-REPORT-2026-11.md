# Test report: NZEUS Deck copy-and-go release (November 2026)

## On real consoles

- **R36S V2.7 (HiChip E3100):** a stock SD card was set up with `install.bat`
  and the console starts to the NZEUS home screen.
- Sound, Wi-Fi, Bluetooth and power-off are the same Debian system and NZEUS
  Deck app as the earlier SD-card build, where they were tested on these consoles.
- Install, update, uninstall and recovery after a power cut (both images are
  checked with `e2fsck` at every start; a damaged data image still starts) are
  covered by the PC tests below.

## Problems found on real hardware, and fixed

1. **Stock cards can have start-up code in sector 0** and the FAT32 at sector 32.
   The card check now accepts that.
2. **Stock cards come almost full of games**, and Windows can't show a closed
   card, so "delete some games" was impossible for a user. `install.bat` now
   offers to delete the games (it asks first, and saves the console's two
   start-up files before anything is deleted).
3. **Debian froze right after the start-up RAM disk handed over.** The loop
   driver copies file data with the CPU and doesn't flush the cache afterwards;
   the E3100's MIPS 74K has an aliasing data cache, so programs run from
   `nzroot.img` got stale bytes (files still read fine). All three loop devices
   now use direct I/O (the data comes by DMA). Before handing over, the start-up
   RAM disk runs a program from `nzroot.img`; if that fails, the console stays
   in the rescue system with a message on screen instead of freezing.
4. **Windows sometimes refuses the write to sector 0** right after the card's
   layout changed. Each write is retried, and the card is read back to decide.

Also new: `nzeus/boot-log.txt` on the card (the start-up log and the first
3 minutes), so a start that goes wrong can be looked at on a PC.

## App Store on a real console (29 November 2026)

R36S V2.7 (HiChip E3100), fresh install of the release over a used card (the
data image kept), following [APP-STORE-CONSOLE-CHECKLIST.md](APP-STORE-CONSOLE-CHECKLIST.md).

**The first 10 Tested programs.** Each one: installed from the App Store, opened
from its Home tile, filled the screen, the buttons worked, START > Close went back.

| Program | Installs | Opens | Buttons | Notes |
|---|---|---|---|---|
| 2048 | yes | yes | yes | D-pad slides the tiles |
| bastet | yes | yes | yes | A starts, D-pad moves, Up turns, Down drops |
| ninvaders | yes | yes | yes | needs `A=space` (start and fire); set in `tested.txt` |
| nsnake | yes | yes | yes | A picks from its menu, D-pad steers |
| moon-buggy | yes | yes | yes | needs `A=space X=a Y=y` (jump, fire, new game); set in `tested.txt` |
| greed | yes | yes | yes | D-pad moves |
| btop | yes | yes | yes | its graphs show as boxes (the font has no Braille dots) |
| mc | yes | yes | yes | D-pad and A open folders |
| tmux | yes | yes | yes | X types (on-screen keyboard), A = Enter; nothing left running after Close |
| cmatrix | yes | yes | yes | Y (Ctrl+C) ends it |

Also: `python3-serial` (a library) installed, and `import serial` works (3.5).

**Checklist 7-10:**

- Remove (the Games placeholder app): its Home tile and Settings page go; the
  games, BIOS and saves folders are kept.
- Wi-Fi dongle pulled during a download: "Debian's server did not answer. Try
  again later." Nothing half-installed.
- Card full before an install: "Not enough space: needs 68 MB, 21 MB free."
- Card full during an install: "Not enough space on the card." **Found:** Repair
  then stopped at `dpkg --configure -a` (a package was unpacked without one it
  needs). Fixed: Repair goes on to `apt-get -f install`, which fetches it.
- Power pulled during an install: the store offers Repair; Repair finished the install.
- Speaker at volume 0: silent (the amp is off).

Known: after a hard power-off or a re-plug, the Wi-Fi dongle sometimes does not
join again until it is unplugged with the console off.

## PC test suites

All run on a PC (WSL Ubuntu + Windows PowerShell 5.1) for this release.

| Suite | Command | Result |
|---|---|---|
| Card open/close tool | `python3 tools/tests/test_r36s_card.py` | 10/10 |
| Boot helper (MIPS under qemu + real loop devices) | `python3 ports/r36s-hichip/fatroot/test-nz-fatroot.py` | 16/16 |
| Boot script (MIPS BusyBox under qemu) | `python3 ports/r36s-hichip/fatroot/test-fatroot-init.py --busybox …` | 13/13 |
| Public Debian images | `sudo bash ports/r36s-hichip/rootfs/debian/test-public-image.sh …` | 9/9 |
| Public kernel + AVP stand-in | `python3 ports/r36s-hichip/kernel-public/test-package.py …` | 7/7 |
| Release zip check (self-test + real zip) | `python3 tools/check-release.py …` | RELEASE OK (6/6) |
| Windows installer (fake card images + folders) | `installer/tests/test-installer.ps1` | 34/34 |
| Windows installer, full size (real 4.5 GB release files) | `installer/tests/test-installer-fullsize.ps1 ZIP` | 4/4 |
| End-to-end: real release on a 6 GiB fake card, install → boot helper mounts it → uninstall → card back exactly | `python3 tools/tests/test_e2e.py ZIP` | 4/4 |
| NZEUS Deck (PC build) | `bash build_nzeus_gui.sh pc` | all passed |
| SD region tool self-test | `nz_region.py selftest` | 70/70 |
| WhatsApp transport | `test_whatsapp_transport.py` | 14/14 |

## Known gaps

- `ports/r36s-hichip/sdroot/test-all.sh` and 44 checks of `test-debian-pc.sh` need
  files that are not in this repository (boot BusyBox, rescue tools).
- No emoji pictures in the release yet.
- 5 helper programs come pre-built (their sha256 is pinned in the repo).
- A power cut while the console updates an image file's date rewrites that
  file's FAT32 directory entry (review item, still open).
