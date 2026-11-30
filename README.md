<p align="center"><img src="docs/images/banner.jpg" alt="NZEUS Deck: a photo of the R36S clone starting NZEUS Deck, next to its home screen with the Flat and Glossy icon packs and the Retro Blue desktop"></p>

<p align="center">
  <a href="#install-in-3-steps-windows"><img src="https://img.shields.io/badge/console-R36S%20V2.7%20%C2%B7%20HiChip%20E3100-166534?style=flat-square&labelColor=1c2420" alt="console: R36S V2.7, HiChip E3100"></a>
  <a href="docs/WRITEUP.md"><img src="https://img.shields.io/badge/Linux%207.2-Debian%2012-166534?style=flat-square&labelColor=1c2420&logo=linux&logoColor=4ade80" alt="Linux 7.2, Debian 12"></a>
  <a href="#install-in-3-steps-windows"><img src="https://img.shields.io/badge/install-copy%20to%20SD%20card-166534?style=flat-square&labelColor=1c2420" alt="install: copy to SD card"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-166534?style=flat-square&labelColor=1c2420" alt="license: GPL-3.0"></a>
</p>

# NZEUS Deck

**Turn the cheap R36S clone into a real Linux computer.** Linux 7.2 and Debian 12,
with a small desktop made for the console's screen and buttons: a real terminal
and Python, Wi-Fi and Bluetooth, car and electronics tools, and retro games with
emulators made for this console.

This is the R36S that ArkOS and the other custom firmwares **can't** run on. Now it can.

## Install in 3 steps (Windows)

1. Download **[the latest release zip](../../releases/latest)** and unzip it.
2. Put the console's SD card in a card reader and double-click **`install.bat`**.
   Windows asks once for administrator rights.
3. Put the card back in the console and switch it on.

**Your games:** NZEUS needs about 5 GB free on the card. If the card is full,
`install.bat` offers to delete the games to make room. It asks first, and deleted
games don't come back, so copy them to your PC first if you want to keep them.

**Retro Games:** to play your own games in NZEUS, put them in the release's `games`
folder (`games\psx`, `games\snes`, ...) and double-click **`add-games.bat`**: it
copies them onto the card. NZEUS never comes with games or BIOS files.

**Keep your original card as it is:** `install-new-card.bat` puts NZEUS on a second,
empty SD card instead (see [INSTALL.md](INSTALL.md#on-a-new-empty-sd-card)).

**Going back:** `uninstall.bat` brings the console's own system back. The console's
flash chip is never touched.

**Which console?** The R36S V2.7 clone with the HiChip E3100 chip (board marked
HC16E3100V20), in any colour. Most R36S consoles use a Rockchip chip and aren't
supported. Not sure? Run `install.bat` anyway: it only offers SD cards it
recognises as this console's, and changes nothing otherwise.

**Like it?** NZEUS Deck is free and open source. If it helped you, you can
support the lab on [Ko-fi](https://ko-fi.com/nzeuslab).

Mac and Linux steps, and what to do if the screen stays black:
[INSTALL.md](INSTALL.md).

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
<p align="center"><b>Add programs with the buttons:</b> the App Store (9,900+ free programs, one-button install), with Retro Games and its emulators on the NZEUS apps shelf<br><br></p>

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
<summary>More screenshots (7)</summary>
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

## Features

### Apps

- **Everyday:** Terminal (on-screen keyboard, sessions, copy and paste), Files,
  Editor, Python 3, Notes, a web browser, Media (music, and videos full screen:
  small ones play best), Images, Calculator, Clock
  (calendar, stopwatch, timer)
- **Connect:** Wi-Fi and Bluetooth (join networks, pair keyboards, mice, game controllers and headphones, and
  scanners that show an "ID card" for each network or device), Claude and WhatsApp
  through your own PC or phone
- **Bench and car:** Car (live engine data, fault codes and readiness over an OBD-II
  adapter, and a PDF health report in English and Arabic), Electronics (resistor
  colour codes and other bench helpers), Arduino (USB serial), Probe (voltmeter,
  oscilloscope and I2C scanner with the NZEUS Probe board)
- **App Store:** more than 9,900 free Debian programs and Python libraries that have
  passed an automatic check on a PC copy of the system, installed and opened with the buttons
  ([how it works](#app-store))
- **Retro Games (new in beta 5):** PlayStation, NES, Game Boy, SNES and Mega Drive
  emulators made for this console by [hedgeg0d](https://github.com/hedgeg0d)
  ([nzeus-emulators](https://github.com/hedgeg0d/nzeus-emulators)). Its tile is on
  Home page 1: the first press installs it from the App Store, where **Install all**
  adds every emulator. Copy your own games with `add-games.bat`
- **System:** a desktop mode with movable windows, 6 colour themes, mouse and
  keyboard support, Arabic text, Task manager, System health, Developer toolbox,
  screenshots, signed app updates, and a power menu (press Power twice quickly)
- **Icon packs (new in beta 5):** **Settings > Appearance > Icons** picks Flat (the
  default, in the style of the Papirus icon theme), Glossy, or Classic (the line icons).
  Home, the App Store and the Tools menu use them
- **Retro Blue desktop:** desktop mode (SELECT, or plug in a mouse) has its own theme
  and starts as a classic early-2000s desktop with its own green-hill wallpaper.
  Change it with **Settings > Appearance > Theme** while on the desktop; Home keeps
  its own theme. To start straight on the desktop, **Settings > Startup > Start in:
  Desktop**. Your own wallpaper and icons can replace them: see
  [CUSTOM-ICONS.md](apps/nzeus-gui/CUSTOM-ICONS.md)

### App Store

The App Store is a list of free programs you can add to the console, a bit like the
store on a phone. Open it from **Home page 2** (it is the first tile there). Pick a
category, pick a program, press **A**, confirm the question, and when it is done press **A** again to open it.
You never need to type a Linux command.

- **Since 1.0 beta 4.** A release needs at least 10 programs tried on a real
  console (the image build refuses fewer).
- **Tested or Should run:** programs on the **Tested** shelf (shown first) were
  tried on a real console: 2048, bastet, ninvaders, nsnake, moon-buggy, greed,
  btop, mc, tmux and cmatrix (see the [test report](docs/TEST-REPORT-2026-11.md)).
  All the others are marked **Should run**: they passed an automatic check on a PC
  copy of the system, but nobody has tried them on a console yet, so a few may not
  behave well on a small screen. Tried programs are listed in `tools/appstore/tested.txt`.
- **It needs Wi-Fi.** Programs are downloaded from Debian's own servers. Join a
  network in the Wi-Fi app first.
- **The first install takes about a minute longer**, because the console also
  downloads Debian's list of programs. Later installs are quicker.
- **Programs open full screen.** The buttons work like a keyboard: A = Enter,
  B = Esc, Y = Ctrl+C, the D-pad = arrow keys, L1 and R1 = Page Up and Page Down.
  **START** opens a menu where you can close the program.
- **Each program (not Python libraries) gets a tile** on Home page 2 (and 3, and so on). You can hide a
  tile from the store's details page.
- **Removing:** only programs you installed from the App Store can be removed,
  and only by the App Store (details page, **Y = Remove**). It asks first and names
  anything else that would go with it. NZEUS Deck itself and the programs that come
  with it can't be removed there. A program you remove some other way (apt in the
  Terminal) also loses its tile the next time the store opens.
- **After `install.bat`, the store puts them back.** Debian programs live in the
  system image, which `install.bat` replaces, so running it again removes them.
  The list of what you installed is kept, so the next time you open the App
  Store it asks **Install your N programs again?**: **A** installs them all, one
  after the other (Wi-Fi needed), **B** = not now (it asks again next time), **Y**
  = don't ask again. Retro Games, its emulators, your games, BIOS files, saves and
  settings are kept by `install.bat` and need nothing.
- **Debian 12 on this console gets no security updates.** Debian's security
  servers no longer list the mipsel kind of console processor, so programs you
  install are never patched. Keep that in mind for programs that talk to the internet.

How the list is made: [design](docs/specs/2026-11-28-app-store-design.md) and
[test report](reports/appstore/emulator-report.md). To try it on your own console,
follow [the checklist](docs/APP-STORE-CONSOLE-CHECKLIST.md).

### Console and system

- **Boot:** Linux 7.2 starts from the SD card through the factory bootloader. The
  flash chip is never written.
- **Memory:** Debian 12 with about 117 MiB of usable RAM (the stock system sees
  about 42 MiB).
- **Hardware:** the console's own screen with correct colours, buttons, brightness,
  battery and charger readings, power-off and restart.
- **Sound:** speaker and headphones.
- **Bluetooth sound:** classic Bluetooth headphones and speakers (A2DP with SBC,
  the codec every Bluetooth headphone has). Pair them in Settings > Bluetooth and
  choose them in Settings > Sound > Output; Media, the Deck's other sounds and
  full-screen programs that use ALSA's default device play on them. The speaker
  plays again as soon as they disconnect. New: tested on the PC (the sound is
  checked with Debian's own SBC decoder); the first console test is still to come.
- **Connections:** USB networking and SSH from a PC, USB host mode (keyboards,
  sticks, game controllers), and Wi-Fi with an RTL8821CU dongle.
- **Game controllers (new, experimental):** a USB controller (Settings > USB >
  Devices) or a Bluetooth one (Settings > Bluetooth > Find devices) works as the
  console's own buttons everywhere: Home, the apps, full-screen programs and
  Retro Games. The bottom button confirms (it follows Settings > Controls >
  Confirm button), the right one goes back, top and left are X and Y; the D-pad,
  hat or left stick is the D-pad; L1, R1, L2, R2, SELECT (Back, Share, -) and
  START (Menu, Options, +) are the console's. Up to 4 at once; Settings >
  Controls lists the connected ones.
- **Copy games over the USB cable (in the image, switched off for now):** the
  PC can show a portable device **NZEUS Deck** with **Games** and **Videos**
  drives, but on a real console it is not reliable yet, so it stays off until
  the console's USB driver is fixed
  ([details](INSTALL.md#copy-games-over-the-usb-cable-switched-off-for-now)).
- **Install:** `install.bat` puts the system on the console's own SD card as two
  image files, and `uninstall.bat` takes it off again.

### Not done yet

- Bluetooth LE Audio and other codecs than SBC (AAC, aptX, LDAC)
- Game controllers: changing which button does what; rumble, motion and light
  bars; Xbox controllers on USB (they need the kernel's xpad driver, which this
  kernel does not have yet). Some controllers name their buttons differently
  from Linux's standard layout, so X and Y (or A and B) can sit the other way round
- HDMI and sleep (both researched; sleep works but the USB port doesn't come back
  after waking yet, so it is not in the power menu)
- The upper 128 MiB of RAM ([how it works](docs/WRITEUP.md) explains why)

## More

- [How it works](docs/WRITEUP.md): the boot chain, the kernel port and the reverse
  engineering behind it
- [Test report](docs/TEST-REPORT-2026-11.md): what was tested, on the PC and on real
  consoles
- [Install guide](INSTALL.md): Windows, Mac and Linux steps, and what ends up on the
  card

Questions, or a console it doesn't recognise? [Open an issue](../../issues).

## Building (PC side)

Everything builds on a Windows PC in WSL Ubuntu, or on any Linux PC.

```bash
bash setup_lvgl.sh               # downloads LVGL 8.3.1
bash setup_test_tools.sh         # builds a PC copy of Dropbear for the tests
bash build_nzeus_gui.sh pc       # builds the Deck for the PC and runs its 854 checks
bash build_nzeus_modern.sh       # cross-builds the console program (mipsel)
bash ports/r36s-hichip/validate-board.sh
bash ports/r36s-hichip/build-experimental.sh   # kernel; needs the linux-hichip tree (below)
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
(one folder per console's hardware). See [ports/README.md](ports/README.md) for how
to add a new console.

| Folder | What it is |
|---|---|
| `apps/nzeus-gui/` | Shared: the Deck's apps (LVGL 8) and their PC tests |
| `apps/frontend-modern/` | The console program: screen, buttons, sound, battery |
| `apps/probe/`, `apps/bootlogo/` | NZEUS Probe board code, the power-on picture |
| `core/deck-modern/` | Shared: helper programs the Deck calls (Wi-Fi join, Bluetooth, updates) |
| `ports/r36s-hichip/` | The R36S V2.7 (HiChip E3100) port: device tree, drivers, USB networking, rescue shell, SD-card boot ([PORT.md](ports/r36s-hichip/PORT.md)) |
| `ports/r36s-hichip/rootfs/debian/` | Builds the Debian 12 (mipsel) system image, with a privacy scan |
| `installer/`, `tools/` | `install.bat` / `uninstall.bat`, signed app updates, release checks |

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
