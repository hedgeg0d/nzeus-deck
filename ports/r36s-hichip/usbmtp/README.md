# File transfer over the USB cable (MTP)

Written 2026-11-29. **PC-tested only (QEMU, fake configfs). Nothing here has
run on the console yet.** Nothing here writes an SD card, flashes, uploads or
reboots anything.

## What this is, in plain words

With the console in **PC connection** mode and plugged into a PC, Windows shows
a portable device **NZEUS Deck** under This PC, the way it shows a phone or a
camera. It has two drives:

| Drive | Folder on the console | Can the PC change it? |
|---|---|---|
| **Games** | `/sdcard/nzeus/games` (`roms/<system>`, `bios`) | yes: copy, rename, delete |
| **SD card** | `/sdcard` (the whole card) | **no, read-only** |

"SD card" is read-only on purpose: the same card holds the running system
(`nzeus/nzroot.img` = `/`, `nzeus/nzdata.img` = `/data`). Deleting or
overwriting those from the PC while the console runs would break it.

This is **MTP** (Media Transfer Protocol). The PC never gets the card itself; it
asks the console "give me this file", "store this file", and the console does
the reading and writing. That is why the console can stay on and keep using the
card. The other way, "USB drive" mode (USB mass storage), hands the whole card
to the PC as a disk while the console also uses it, which corrupts it; it is
never used here.

## The pieces

| File | What |
|---|---|
| `build-umtprd.sh` | builds `umtprd-mipsel` (static MIPS) from the pinned uMTP-Responder 1.8.1 source, runs the tests, writes `SHA256SUMS` + `build-info.txt` |
| `umtprd-nzeus.patch` | our two changes to uMTP-Responder (below) |
| `umtprd-mipsel` | the program (git-ignored, like the other built programs; checked against `SHA256SUMS` when the image is made) |
| `usb-mtp.sh` | `on`, `off`, `status`, `config`: puts the file transfer into the USB gadget and takes it out again |
| `tests/test-usbmtp-pc.sh` | PC test of `usb-mtp.sh` and its callers on fake configfs folders |
| `tests/test-umtprd-build.sh`, `tests/name_test.c` | run by `build-umtprd.sh`: the program under QEMU, the "no message queue" path, the file-name rule |

In the image (`rootfs/debian/apply-overlay.sh`):
`/usr/local/sbin/umtprd`, `/usr/local/lib/nzeus/usbmtp/usb-mtp.sh`,
`/usr/local/bin/usb-mtp` (shortcut), `/etc/nzeus/mtp-at-boot` (the on switch).

**uMTP-Responder** is by Viveris Technologies, GPL-3.0 (the same licence text
as this repository's `LICENSE`): <https://github.com/viveris/uMTP-Responder>.
Pinned: tag `umtprd-1.8.1`, commit `8f87f7b19034055e2665eaaf07f84a41aa5f25e0`,
tarball sha256 `6f57f61a1993059bcdd5f598d8c2a3888991497ef42ba3594947f00bd7746b1f`.

### Our two changes (`umtprd-nzeus.patch`)

1. **No POSIX message queues.** The console's kernel is built without them
   (`CONFIG_POSIX_MQUEUE` is off). Unchanged, umtprd stops at once. With the
   change it runs without its `-cmd:` remote control and uses a lock file
   (`/run/umtprd.lock`) so only one copy runs. No kernel change needed.
2. **Safe names.** A file or folder name sent by the PC never contains `/` and
   is never just `.` or `..` (they become `_`). So nothing can be written
   outside the two shared folders, whatever the PC sends.

## How it fits into PC connection mode

At power-on the console offers the PC a USB network card + a serial port
(`nzeus-usbnet-boot`, the RNDIS gadget `nzeus_rndis`). As soon as the PC uses
the network, `nzeus-usbnet-boot` runs `usb-mtp.sh on` (only if
`/etc/nzeus/mtp-at-boot` exists). That:

1. makes the `Games/roms/<system>` and `Games/bios` folders if they are missing,
2. writes `/run/nzeus-usbmtp/umtprd.conf` (exactly the two drives above),
3. adds a FunctionFS function `ffs.mtp`, mounts it on `/dev/ffs-mtp` with
   `no_disconnect=1`, starts `umtprd`,
4. unplugs the gadget for a moment, swaps the serial port for the file
   transfer, and plugs it in again. The PC sees the console come back with the
   network card and "NZEUS Deck".

**Why the serial port has to step aside:** the console's USB controller has 5
"IN" endpoints (one-way data channels to the PC). Network = 2, serial port = 2,
file transfer = 2. Six don't fit, so while the file transfer is on the gadget is
network + files. The network (SSH) keeps working. `usb-mtp off` puts the serial
port back. Adding a 6th endpoint would need a kernel change (the endpoint table
in `ports/r36s-hichip/usbhost/kernel/hc16xx.c`), not done here.

The plain rescue gadget (`nzeus_rescue`, COM9) is never touched.

- **Devices (host) mode:** `usb-host-trial.sh` runs `usb-mtp.sh off` right
  after it unplugs the gadgets. Coming back to PC connection runs
  `nzeus-usbnet-boot` again, which turns the file transfer back on.
- **If umtprd stops:** the network stays plugged in (`no_disconnect=1`); only
  the files stop. `usb-mtp on` starts it cleanly again.
- **If the USB port refuses the file transfer:** `usb-mtp.sh` puts the gadget
  back exactly as before (network + serial port) and says so.

By hand, over SSH (as root): `usb-mtp status`, `usb-mtp off`, `usb-mtp on`.
Settings > USB shows "files on" in its status line.

## Build and test (PC, WSL Ubuntu)

```
sudo apt install gcc-mipsel-linux-gnu qemu-user gcc dash     (once)
bash ports/r36s-hichip/usbmtp/build-umtprd.sh                (downloads once, builds, tests)
bash ports/r36s-hichip/usbmtp/tests/test-usbmtp-pc.sh
```

The image build (`apply-overlay.sh`) refuses to run without a `umtprd-mipsel`
that matches `SHA256SUMS`, so run `build-umtprd.sh` once before making an image.
The build is reproducible (fixed build date): the same source gives the same file.

## First test on the console (BLACK)

Needs an image made from this branch on a card. Do the steps in order and stop at
the first surprise.

1. Card in, **PC cable in, then power on.** Wait until Settings > USB says
   "PC: connected, network 192.168.77.1".
2. Within about 10 s more it should say "..., files on" and Windows should
   show **NZEUS Deck** under This PC. Over SSH: `usb-mtp status` (`mtp=on`),
   `cat /run/nzeus-usbnet-boot.log`, `cat /run/nzeus-usbmtp/umtprd.log`, `dmesg | tail -40`.
3. Device Manager: under "Portable Devices" **NZEUS Deck**; under "Network
   adapters" the NZEUS RNDIS card (still 192.168.77.2 on the PC side);
   `ssh nzeus-deck` still works.
4. Open NZEUS Deck > Games > roms > psx, drag in a small game, then a big one
   (a whole `.bin`). Check on the console that the files are there and the same
   size; start one in Retro Games.
5. Rename and delete a test file from Windows. Try to delete something in the
   **SD card** drive: Windows must refuse.
6. Settings > USB > Devices (cable out first), then back to PC connection with
   the cable in: the file transfer comes back by itself.
7. If something goes wrong: `usb-mtp off` over SSH gives back the serial port;
   powering off and on always starts clean. To switch the file transfer off for
   good: `rm /etc/nzeus/mtp-at-boot`.

## Known risks

- **Windows and the changing serial port.** The same USB device
  (NZEUS-RAM-RNDIS-01) first shows network + serial port (interface 2 = COM
  port), then, seconds later, network + MTP (interface 2 = portable device).
  Windows should switch the driver for interface 2 each time, but it may be slow
  or show "setting up a device" every start. If it misbehaves, the clean fix is
  to have `usbnet-up.sh` build the network gadget with MTP straight away (no
  swap), or the kernel endpoint change above.
- **Endpoint FIFO sizes:** network + MTP use 4 of the 5 IN endpoints; the
  console has never run this combination.
- **Speed:** unknown until measured; MTP on a USB 2.0 port with this CPU is
  expected to be a few MB/s.
