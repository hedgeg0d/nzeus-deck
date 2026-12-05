# NZEUS Deck user guide

[Back to the README](../README.md) · [Install guide](../INSTALL.md)

## Apps and system features

### Apps

- **Everyday:** Terminal (on-screen keyboard, sessions, copy and paste), Files,
  Editor, Python 3, Notes, a web browser, Media (music, and videos full screen:
  small ones play best), Images, Calculator, Clock
  (calendar, stopwatch, timer)
- **Connect:** Wi-Fi and Bluetooth (join networks, pair keyboards, mice, game controllers and headphones, and
  scanners that show an "ID card" for each network or device), Claude and WhatsApp
  through your own PC or phone. The host setup scripts are outside this public
  repository. See the [Claude connection notes](../core/deck-modern/CLAUDE-SSH.md).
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
- **Top bar:** **Settings > Top bar** sets what the bar at the top of Home shows. The name "NZEUS Deck" can be
  on the left, in the middle, on the right, or hidden. The clock, the Wi-Fi sign, the USB sign (while a PC is
  connected), the battery and the Turbo rocket each have a row: choose how they look (24-hour or 12-hour clock,
  a date before it, the battery as bars or with its percent, the Turbo rocket in the theme's colour or
  coloured by the second CPU's state, or off) and move them: **X** moves the chosen item up and **Y** down the
  list, and the higher in the list, the further to the right on the bar
- **Retro Blue desktop:** desktop mode (SELECT, or plug in a mouse) has its own theme
  and starts as a classic early-2000s desktop with its own green-hill wallpaper.
  Change it with **Settings > Appearance > Theme** while on the desktop; Home keeps
  its own theme. To start straight on the desktop, **Settings > Startup > Start in:
  Desktop**. Your own wallpaper and icons can replace them: see
  [CUSTOM-ICONS.md](../apps/nzeus-gui/CUSTOM-ICONS.md)

### App Store

The App Store is a list of free programs you can add to the console, a bit like the
store on a phone. Open it from **Home page 2** (it is the first tile there). Pick a
category, pick a program, press **A**, confirm the question, and when it is done press **A** again to open it.
You never need to type a Linux command.

- **Since 1.0 beta 4.** A release needs at least 10 programs tried on a real
  console (the image build refuses fewer).
- **Tested or Should run:** programs on the **Tested** shelf (shown first) were
  tried on a real console: 2048, bastet, ninvaders, nsnake, moon-buggy, greed,
  btop, mc, tmux and cmatrix (see the [test report](../docs/TEST-REPORT-2026-11.md)).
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
- **Update all:** when updates are available, open **Installed**, press **Y**
  and confirm. The store updates installed programs and parts one at a time;
  it stops if one fails.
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

How the list is made: [design](../docs/specs/2026-11-28-app-store-design.md) and
[test report](../reports/appstore/emulator-report.md). To try it on your own console,
follow [the checklist](../docs/APP-STORE-CONSOLE-CHECKLIST.md).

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
  ([details](../INSTALL.md#copy-games-over-the-usb-cable-switched-off-for-now)).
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
- The upper 128 MiB of RAM ([how it works](../docs/WRITEUP.md) explains why)
