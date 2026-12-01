# NZEUS Deck

Turn a cheap R36S handheld into a pocket Linux computer. NZEUS Deck runs Linux 7.2 and Debian 12 from an SD card. It gives the console a desktop, a terminal, and tools you can use with its buttons.

## Which console do you have?

**Check the marking on the board first.** Each console has its own download:

| Printed on the board | Chip | Download | Install guide |
|---|---|---|---|
| **HC16E3100V20** (R36S V2.7 clone) | HiChip E3100 (MIPS) | [**Latest release**](https://github.com/nzeuslab/nzeus-deck/releases/latest) | [INSTALL.md](INSTALL.md) |
| **R36S-V12** (e.g. XRetro Engine XRE3326W) | Rockchip RK3326 (64-bit ARM) | [**v1.0-beta.5-rk3326**](https://github.com/nzeuslab/nzeus-deck/releases/tag/v1.0-beta.5-rk3326) | [RK3326 guide](ports/r36s-rk3326/STATUS.md#install) |

The older V2.6 clone is unsupported, and other Rockchip R36S boards have not been tried. On the RK3326, Wi-Fi (RTL8821CU dongle) and the App Store work; Retro Games is not ready for it yet: [what works there](ports/r36s-rk3326/STATUS.md).

[Report a bug](https://github.com/nzeuslab/nzeus-deck/issues/new/choose)

<p align="center"><img src="docs/images/banner.jpg" alt="NZEUS Deck: a photo of the R36S clone starting NZEUS Deck, next to its home screen with the Flat and Glossy icon packs and the Retro Blue desktop"></p>

## Install in 3 steps (Windows, HiChip E3100)

For the RK3326, follow the [RK3326 guide](ports/r36s-rk3326/STATUS.md#install) instead (spare card of 16 GB or more).

Use a **spare SD card (8 GB or larger)**. **The installer erases the spare card**, so back it up first if it contains anything you want to keep.

1. Download and unzip NZEUS Deck. Run **install-new-card.bat**.
2. Insert the console’s original card when asked. The installer reads its board file and leaves the original card as it was.
3. Swap in the spare card when asked and follow the erase prompt. Put the finished card in the console and turn it on.

[Lost your original card?](INSTALL.md#lost-your-original-card) · [Install on the original card instead](INSTALL.md#on-your-original-sd-card) · [Mac and Linux](INSTALL.md#mac--linux-by-hand)

## What you can do

- Use Debian with a terminal, Python, and a desktop. Pair a keyboard or mouse if you want.
- Install programs and retro emulators. Copy your own games using **add-games.bat**.
- Use it on the bench with tools for electronics and OBD-II. The oscilloscope feature needs the NZEUS Probe board.

### App Store

Each console has its own catalog, checked on a PC build: **9,900+ entries** for the HiChip E3100 and **10,273** for the RK3326. The **Tested** shelf lists the smaller set tried on actual Deck hardware. Other entries say **Should run** and may need work on the console’s screen or buttons. See the [test report](docs/TEST-REPORT-2026-11.md) and the [App Store guide](docs/USER-GUIDE.md#app-store).

## Gallery

<p align="center"><img src="docs/images/console-photos.jpg" alt="Three photos of the green console running NZEUS Deck: the home screen, the resistor colour code helper and the tools menu"></p>

<br>

<p align="center">
  <img src="docs/images/shot-home-flat.png" width="380" hspace="8" alt="Home screen with the Flat icon pack: Terminal, Files, Editor, Python, Car, Web, Electronics, Arduino, Claude, Media, Retro Games and Settings">
  <img src="docs/images/shot-home-glossy.png" width="380" hspace="8" alt="The same home screen with the Glossy icon pack">
</p>
<p align="center"><b>Pick your look:</b> the Flat and Glossy icon packs (Settings > Appearance > Icons), with Retro Games on the first page<br><br></p>

<p align="center">
  <img src="docs/images/shot-appstore-games.png" width="380" hspace="8" alt="App Store, Games: 138 programs, each with its own icon, Retro Games first, then 2048, bastet, greed, moon-buggy, ninvaders and nsnake">
  <img src="docs/images/shot-appstore-nzeus-apps.png" width="380" hspace="8" alt="App Store, NZEUS apps: Retro Games and its emulators for PlayStation, Game Boy, NES, SNES and Mega Drive">
</p>
<p align="center"><b>Add programs with the buttons:</b> the App Store and Retro Games on the NZEUS apps shelf<br><br></p>

<p align="center">
  <img src="docs/images/shot-car.png" width="380" hspace="8" alt="Car app: live gauges for engine speed, road speed, coolant temperature and engine load from an OBD-II adapter">
  <img src="docs/images/shot-scope.png" width="380" hspace="8" alt="Probe app: oscilloscope showing a triangle wave from 0.3 to 3.0 volts">
</p>
<p align="center"><b>Bench and car tools:</b> live engine data from an OBD-II car adapter, and an oscilloscope with the NZEUS Probe board (PC preview, test data)<br><br></p>

<p align="center">
  <img src="docs/images/shot-arabic-home.png" width="380" hspace="8" alt="Home screen in Arabic: the tiles start at the top right, with Arabic names such as Terminal, Files, Retro Games and Settings">
  <img src="docs/images/shot-arabic-settings.png" width="380" hspace="8" alt="Settings in Arabic: the sections list on the right, the Controls page on its left">
</p>
<p align="center"><b>In Arabic too:</b> Settings > Appearance > Language mirrors the menus right to left, like an Arabic phone</p>

<details>
<summary>More screenshots</summary>
<br>

<p align="center">
  <img src="docs/images/shot-retro-blue.png" width="380" hspace="8" alt="Desktop mode in the Retro Blue theme: a green hill wallpaper, glossy app icons and a blue taskbar">
  <img src="docs/images/shot-terminal.png" width="380" hspace="8" alt="Terminal app: a Linux shell prompt with its help text">
</p>
<p align="center"><b>A real computer:</b> desktop mode (Retro Blue theme) and a Linux terminal (PC preview)<br><br></p>

<p align="center">
  <img src="docs/images/shot-home-programs.png" width="380" hspace="8" alt="Home page 2 with a tile for each installed program, each with its own icon or its category's">
  <img src="docs/images/shot-bastet.png" width="380" hspace="8" alt="bastet, a Tetris game from the App Store, running full screen">
</p>
<p align="center">Each installed program gets its own Home tile; terminal games such as bastet come from the App Store<br><br></p>

<p align="center">
  <img src="docs/images/shot-car-report.png" width="380" hspace="8" alt="Car health report: no active faults, vehicle details and check-engine self-tests">
  <img src="docs/images/shot-bluetooth-id.png" width="380" hspace="8" alt="Bluetooth ID card: name, address, maker, signal and distance of a nearby device">
</p>
<p align="center">Car health report, saved as a PDF (PC preview, test data), and the Bluetooth scanner's ID card for a nearby device<br><br></p>

<p align="center">
  <img src="docs/images/shot-bluetooth-controller.png" width="380" hspace="8" alt="Settings, Bluetooth, My devices: two keyboards and an SN30 Pro game controller, all connected">
</p>
<p align="center">Bluetooth keyboards and game controllers in My devices; a paired controller works as the console's buttons</p>

</details>

## More

- [User guide](docs/USER-GUIDE.md) for the App Store, controls, apps and current limits
- [How it works](docs/WRITEUP.md) and [build and test](docs/BUILD.md)
- [Test report](docs/TEST-REPORT-2026-11.md) with PC and console results
- [Support NZEUS Lab on Ko-fi](https://ko-fi.com/nzeuslab)

## Credits

- **Siarhei Volkau** (sf3k-hacking, linux-hichip): the HiChip HC16xx Linux work
  this port builds on
- **hedgeg0d**: Retro Games and its emulators, the 2D graphics engine driver, the power
  menu and other contributions
- **Papirus icon theme** (GPL-3.0): most of the Flat icon pack
- **ozkaoz** (r36sx-hclinux): early HiChip console research
- Third-party code and fonts: [THIRD_PARTY.md](THIRD_PARTY.md)

## License

GPL-3.0-or-later for the Deck ([LICENSE](LICENSE)). Kernel and driver code is
GPL-2.0, like Linux. See [NOTICE](NOTICE).
Security issues: [SECURITY.md](SECURITY.md).
