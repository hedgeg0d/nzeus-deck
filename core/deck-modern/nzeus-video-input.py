#!/usr/bin/python3
"""nzeus-video-input.py FIFO - the console's buttons for MPlayer (Media's videos).

MPlayer reads commands, one per line, from FIFO (its option -input file=FIFO).
This bridge GRABS the R36S button devices (nothing else sees their keys
meanwhile) and writes the command for each press:

  A              pause / play                    pause
  LEFT / RIGHT   10 seconds back / forward       seek -10 0 / seek 10 0
  L1 / R1        1 minute back / forward         seek -60 0 / seek 60 0
  UP / DOWN      volume up / down (Vol+ too)     volume 1 / volume -1
  X / Y          show the time and a bar         osd_show_progression
  B or START     stop: back to the Deck          quit  (and this bridge ends)

("pausing_keep" in front: a paused video stays paused while the volume
changes or the time is shown. A seek plays on from the new place.)
Held buttons do not repeat: one press, one command.

Started by nzeus-video. Plain Python, no extra modules.
NZ_VIDEO_KEYS=file1:file2 reads input events from those files instead of the
button devices, without grabbing (PC tests).
"""
import os
import select
import struct
import sys

EVENT = struct.Struct('llHHi')             # struct input_event: time (2 longs), type, code, value
EV_KEY = 1
# the R36S buttons send KEYBOARD codes (nzeus-modern.c keymap, apps/frontend-modern/README.md)
K_UP, K_DOWN, K_LEFT, K_RIGHT = 103, 108, 105, 106
K_A, K_B, K_X, K_Y = 29, 56, 57, 42                 # Left Ctrl, Left Alt, Space, Left Shift
K_L1, K_R1 = 15, 14                                  # Tab, Backspace
K_START = 28                                         # Enter
K_VOLUP, K_VOLDOWN = 115, 114

COMMANDS = {
    K_A: 'pause',
    K_LEFT: 'seek -10 0', K_RIGHT: 'seek 10 0',
    K_L1: 'seek -60 0', K_R1: 'seek 60 0',
    K_UP: 'pausing_keep volume 1', K_DOWN: 'pausing_keep volume -1',
    K_VOLUP: 'pausing_keep volume 1', K_VOLDOWN: 'pausing_keep volume -1',
    K_X: 'pausing_keep osd_show_progression', K_Y: 'pausing_keep osd_show_progression',
}
STOP = (K_B, K_START)


def ioc(direction, kind, nr, size):
    """Linux _IOC: MIPS puts the direction bits differently from x86/ARM"""
    if os.uname().machine.startswith('mips'):
        bits = {'none': 1, 'read': 2, 'write': 4}[direction]
        return bits << 29 | size << 16 | ord(kind) << 8 | nr
    bits = {'none': 0, 'write': 1, 'read': 2}[direction]
    return bits << 30 | size << 16 | ord(kind) << 8 | nr


EVIOCGRAB = ioc('write', 'E', 0x90, 4)


def button_devices():
    """the console's own button devices, grabbed (nothing else gets their keys now)"""
    test = os.environ.get('NZ_VIDEO_KEYS')
    if test:                                            # (PC tests: plain files, no grab)
        return [os.open(p, os.O_RDONLY | os.O_NONBLOCK) for p in test.split(':') if p]
    found = []
    for name in sorted(os.listdir('/dev/input')):
        if not name.startswith('event'):
            continue
        try:
            with open('/sys/class/input/%s/device/name' % name) as f:
                dev = f.read().strip()
        except OSError:
            continue
        if dev in ('r36s-keys', 'serializer-keys'):
            fd = os.open('/dev/input/' + name, os.O_RDONLY | os.O_NONBLOCK)
            try:
                import fcntl
                fcntl.ioctl(fd, EVIOCGRAB, 1)
            except OSError:
                pass                                    # (still works; the keys may also reach the text console)
            found.append(fd)
    return found


def main():
    # read+write: opening a FIFO this way never waits for MPlayer to open it
    out = os.open(sys.argv[1], os.O_RDWR)

    def send(command):
        os.write(out, (command + '\n').encode())

    devices = button_devices()
    while True:
        if not devices:                                 # (no buttons: the video just plays to its end)
            select.select([], [], [], 1.0)
            continue
        ready, _, _ = select.select(devices, [], [], 1.0)
        for fd in ready:
            data = os.read(fd, EVENT.size * 32)
            if not data:                                # (a test file read to its end)
                devices.remove(fd)
                os.close(fd)
                continue
            for i in range(0, len(data) - EVENT.size + 1, EVENT.size):
                _, _, kind, code, value = EVENT.unpack_from(data, i)
                if kind != EV_KEY or value != 1:        # presses only (not releases, not repeats)
                    continue
                if code in STOP:
                    send('quit')
                    return 0
                if code in COMMANDS:
                    send(COMMANDS[code])


if __name__ == '__main__':
    sys.exit(main())
