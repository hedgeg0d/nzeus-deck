# Installing NZEUS Deck

**This guide is for the R36S V2.7 clone with the HiChip E3100 chip** (board
HC16E3100V20, any colour). Tested on real consoles.

**Rockchip RK3326 board marked R36S-V12** (for example the XRetro Engine XRE3326W)?
It has its own download and a different install: see the
[RK3326 install guide](ports/r36s-rk3326/STATUS.md#install). Other Rockchip R36S
boards have not been tried.

Deck boots from the SD card. It does not write the console’s internal flash. Use a spare card (8 GB or larger) if possible. The new-card installer erases that card. Keep both your original card and a backup of any spare-card data you want.

**Windows shows the console's card as RAW (or offers to format it): that is normal, never format it.** The HiChip console only starts from a card whose first sector is scrambled in its own way; Windows can't read that, so it calls the card RAW. This is true for the console's original card too, before and after NZEUS. A card formatted in Windows (FAT32, exFAT) no longer starts, with NZEUS or with the console's own system: then put back a backup image of the card, or make an NZEUS card with install-new-card.bat ([lost your original card?](#lost-your-original-card)).

## Windows

### On a new, empty SD card

This is the recommended setup. Use a second card (8 GB or larger). Everything
on the second card is erased.

1. Unzip the release, then double-click **install-new-card.bat**. Windows asks for administrator rights.
2. Step 1: put the console's **original** card in the card reader. One small file
   is copied off it (`cubegm/Bubbles.scr`, the console's own board file, which
   NZEUS can't include). That card is only read, never changed.
3. Step 2: put the **new** card in, type ERASE. The card is set up the way the
   console's start-up expects, then NZEUS is copied and checked.
4. Put the new card in the console and switch it on.

Keep the original card: it still has the console's own system. Later releases
update the new card with install.bat as usual; uninstall.bat has nothing to put
back on it.

### On your original SD card

Use this option if you need to run Deck from your original card. Back it up first and leave about 5 GB free. If the card is full, **install.bat** may offer to delete all games to make room. Recovery from uninstall does not restore deleted games.

1. Unzip the download into a folder.
2. Take the SD card out of the console and put it in the card reader.
3. Double-click **install.bat**. Windows asks once for administrator rights
   (the card's first sector has to be written). Follow the text: type Y.
   Copying takes a few minutes.
4. Put the card back in the console and switch it on. NZEUS starts in about
   30 seconds.

### Lost your original card?

The console won't start from a card without its board file. If the original card
is gone, NZEUS can use its own small board file instead (`rescue-board.scr`: only
the console's RAM layout, none of the maker's files):

1. Double-click **install-new-card.bat**.
2. Step 1: type **2** ("I don't have the original card"), read the warnings, type Y.
3. Step 2: put the **new** card in and type ERASE, as above.

Before you do:

- **R36S V2.7 with the HiChip E3100 chip only** (board marked HC16E3100V20). Check the
  marking on the board first. Older V2.6 boards start differently and are not supported.
- **A rescued console can't go back to stock.** The console's own system (its games menu)
  isn't on the card and NZEUS can't give it back: those files belong to the maker. The card
  is NZEUS only; `uninstall.bat` says so and changes nothing.

Nothing inside the console is changed. If it doesn't start, take the card out:
the console is as it was.

If the screen shows a message starting "NZEUS could not start", follow its
instructions. If the spare card stays black for two minutes, switch off and
put your original card back. If you installed on the original card, run
**uninstall.bat** to restore its original startup files.

**Reporting a problem:** card in the PC, double-click **collect-logs.bat**. It copies
NZEUS's logs off the card into a new `nzeus-logs-...` folder next to it (nothing on the
card changes). Review the files before attaching them to a public bug report. Remove private paths, network names and device addresses.

**Going back:** card in the PC, double-click **uninstall.bat**. Your NZEUS files
(`nzeus/nzdata.img`) are kept unless you type DELETE.

**A newer NZEUS:** run the new release's install.bat on the same card. The
system is replaced; your NZEUS files are kept.

## Mac / Linux (by hand)

The card's first sector is scrambled, so the PC sees an empty disk. Unscramble
it, copy, then scramble it again. `r36s_card.py` checks that the disk really is
an R36S card before it writes anything.

```bash
diskutil list                                  # Mac: find the card, e.g. /dev/disk4 (Linux: lsblk -> /dev/sdX)
sudo python3 more/r36s_card.py open /dev/disk4      # Mac may need: diskutil unmountDisk /dev/disk4 first
# the card now mounts as a normal drive (e.g. /Volumes/NO NAME). Then:
C="/Volumes/NO NAME"
# FIRST INSTALL ONLY: save the console's own three files. If nzeus/backup already
# exists, skip these 3 lines - never overwrite the backup, it can't be replaced.
mkdir "$C/nzeus" "$C/nzeus/backup"
cp -n "$C/cubegm/advapi32.dll" "$C/cubegm/ApplicationFrame.dll" "$C/cubegm/xgame-logo.bmp" "$C/nzeus/backup/"
(cd "$C/nzeus/backup" && shasum -a 256 advapi32.dll ApplicationFrame.dll xgame-logo.bmp > SHA256SUMS)   # Linux: sha256sum
cp card/cubegm/* "$C/cubegm/"
cp card/nzeus/nzroot.img card/nzeus/VERSION "$C/nzeus/"
cp -n card/nzeus/nzdata.img "$C/nzeus/"          # -n: an update keeps your files
diskutil unmountDisk /dev/disk4                    # NOT eject: the card must stay attached. Linux: umount
sudo python3 more/r36s_card.py close /dev/disk4
```

Then check before you close (optional): `shasum -a 256 -c SHA256SUMS` in the
release folder compares your downloaded files.

To go back: `open`, copy the files from `nzeus/backup/` back into `cubegm/`, `close`.

## Copy games over the USB cable (switched off for now)

The file transfer over the USB cable (the PC shows **NZEUS Deck** with
**Games**, **Videos** and **SD card** drives, like a phone) is in the image but
**off**. On a real console it is not reliable yet: about one in 30 commands from
the PC is taken by the console's USB controller and never answered, so opening
the device takes 30-50 seconds and copying a file stalls. A USB capture showed
the same with Linux as the PC, so the fault is on the console side (the USB
gadget driver); it is being worked on.

Until then, copy games with `add-games.bat` (it puts the games from the
release's `games` folder on the card) or straight onto the card with a card
reader: `nzeus/games/roms/<system>` for games, `nzeus/games/bios` for BIOS files,
`nzeus/videos` for videos.

To try the file transfer anyway: `touch /etc/nzeus/mtp-at-boot` on the console
and turn it off and on with the PC cable in. How it works:
[ports/r36s-hichip/usbmtp](ports/r36s-hichip/usbmtp/README.md).

## What's on the card afterwards

| File | What |
|---|---|
| `cubegm/advapi32.dll` | the NZEUS kernel (the stock one is in `nzeus/backup/`) |
| `cubegm/ApplicationFrame.dll` | a tiny stand-in for the console's second processor, so Linux gets the memory |
| `cubegm/xgame-logo.bmp` | the NZEUS picture the console shows at power-on (the stock one is in `nzeus/backup/`) |
| `nzeus/nzroot.img` | the NZEUS system (Debian 12) |
| `nzeus/nzdata.img` | your NZEUS files and settings |
| `nzeus/install-log.txt` | what the installer did |
