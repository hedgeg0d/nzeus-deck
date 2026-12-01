# Status: R36S (RK3326) port

Updated 2026-12-01. **Release: v1.0-beta.5-rk3326** (its own download, next to the
HiChip one).

Tested on an **XRetro Engine XRE3326W**: Rockchip RK3326, board marked
**R36S-V12** (dated 2023-08-18), power chip RK817, 1 GB RAM. Linux 7.2 + Debian 12
(arm64) from the SD card. Other RK3326 boards have not been tried: check the
board's marking before installing.

## Works (tested on the console)

- Screen, the NZEUS start-up picture, NZEUS Deck and its settings (kept on the card)
- All 19 buttons, both analog sticks (they move the selection like the D-pad),
  volume buttons
- Speaker, headphone-jack detection
- Battery level and charger, Power off, power button start
- USB Devices mode: USB sticks in Files
- Wi-Fi and Bluetooth with an **RTL8821CU** USB dongle (tested: LB-Link BL-WN650BT);
  Bluetooth mouse
- Web app (NetSurf), the clock set from the internet once Wi-Fi is on
- **App Store**: 10,273 Debian programs for 64-bit ARM, checked on a PC copy first;
  10 of them tried on the console (the **Tested** shelf): install, start, remove
- **New-user install** with `install-new-card.bat` on a 94 GB card, and updating
  with `install.bat` (your files kept)

## Not yet

- **Retro Games**: its emulators are built for the HiChip (MIPS) console. 64-bit ARM
  versions are being worked on with their author, hedgeg0d. Until then the Retro
  Games tile opens the App Store.
- **USB PC mode** (the console as a USB device for the PC) worked in earlier test
  builds but is not re-checked on this release.
- **USB and Bluetooth game controllers**: supported in the code, not tried on this
  console yet.
- **Headphone sound**: jack detection works; sound through headphones not tried.
- The battery level reads high until the battery has been charged full once.

## Blank-card test build

The local RK3326 test ZIP for board R36S-V12 includes its own U-Boot loader. On Windows, extract the ZIP, insert only the spare microSD (16 GB or more), then run `install-new-card.bat`. Choose **Start**, select the spare, type **ERASE**, and select **Write NZEUS**. Once **Done** appears, eject the card and boot it from TF1 / OS. Cancel any Windows format prompt.

The installer also has a **Use a working card instead** option for the original-card and ArkOS4Clone paths. The packaged-loader path requires a first cold-boot test on the R36S-V12 before release.

## Install the published beta 5 release

You need a Windows PC, the console's **original SD card** (only read, never
changed) and a **spare microSD card of 16 GB or more** (erased).

1. Download and unzip `NZEUS-Deck-v1.0-beta.5-rk3326-R36S-RK3326.zip`.
2. Double-click **install-new-card.bat** (Windows asks once for administrator rights).
   The installer window opens and walks you through it: pick the card from a list.
   (The same in a text window: `more\installer\new-card.ps1`.)
3. Put the console's **original** card in the card reader when asked. The installer
   copies the console's own start-up files off it (only reading), then asks you to
   take it out. Keep it safe: it is your way back to the console's own system.
4. Put the **spare** card in, type **ERASE** when asked. Writing and checking takes a
   few minutes.
5. Put the new card in the console's OS slot (TF1) and switch it on. The first start
   takes a little longer (it makes the data area fill the card).

Updating later: **install.bat** with the NZEUS card in the reader. Your files stay.

Back to the console's own system: put the original card back in.

Good to know:

- A USB card reader and a laptop's own card slot both work.
- When a card goes in, Windows may say **"You need to format the disk"**: click
  **Cancel**. Those parts of the card are Linux, which Windows can't read. Formatting
  would erase them.

### Original card lost, or written over? (test)

If the console's original card is gone but you have a card that starts the console
with another system made for these clones, such as **ArkOS4Clone**
(github.com/lcdyk0517/arkos4clone), the installer can borrow that card's start-up
loader instead. It only reads that card. In step 3 put that card in. The installer says
it is not the original and asks you to tick **I understand** (in the text window: type
**YES**). The new card then gets an empty boot
partition and a `boot.ini` that starts NZEUS.

This has been checked on a PC, **not yet on a console**. If the new card doesn't start,
take a photo of the screen and put your other card back: it was not changed.
