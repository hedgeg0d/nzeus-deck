"""PC-only tests for Media's video player: nzeus-video + nzeus-video-input.py.

Run: python3 core/deck-modern/tests/test_video.py
A FAKE MPlayer (a small Python program) records how it was started and every
command the button bridge sends it; FAKE buttons are input events in a file
(NZ_VIDEO_KEYS). Nothing touches the screen, the sound card or real buttons.
"""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import time
import unittest

HELPERS = Path(__file__).resolve().parents[1]
EVENT = struct.Struct('llHHi')             # struct input_event, as the bridge reads it
A, B, X, Y, UP, DOWN, LEFT, RIGHT, L1, R1, START = 29, 56, 57, 42, 103, 108, 105, 106, 15, 14, 28

# The fake MPlayer: writes its arguments and $HOME to args.txt, says "Starting
# playback..." (unless FAKE_MP_FAIL is set, like a file MPlayer can't read),
# then logs each command from its -input file= pipe to commands.txt until
# "quit" or FAKE_MP_SECONDS (default 1) have gone by: the video's end.
FAKE_MPLAYER = r'''#!/usr/bin/env python3
import os, select, sys, time
d = os.environ["FAKE_MP_DIR"]
with open(d + "/args.txt", "w") as f:
    f.write("\n".join(sys.argv[1:]) + "\nHOME=" + os.environ.get("HOME", "") + "\n")
if os.environ.get("FAKE_MP_FAIL"):
    print("Exiting... (End of file)")
    sys.exit(0)
if not os.environ.get("FAKE_MP_STILL_STARTING"):   # (still loading: not playing yet)
    print("Starting playback...", flush=True)
fifo = [a[5:] for a in sys.argv if a.startswith("file=")][0]
fd = os.open(fifo, os.O_RDWR)
end = time.time() + float(os.environ.get("FAKE_MP_SECONDS", "1"))
buf = b""
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 0.05)
    if r:
        buf += os.read(fd, 4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            with open(d + "/commands.txt", "a") as f:
                f.write(line.decode() + "\n")
            if line == b"quit":
                sys.exit(0)
print("Exiting... (End of file)")
'''


def presses(*codes, value=1):
    """input events: each button pressed (value 1) and let go (value 0)"""
    data = b""
    for c in codes:
        data += EVENT.pack(0, 0, 1, c, value) + EVENT.pack(0, 0, 1, c, 0)
    return data


class Video(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="deck-video-test-")
        self.root = Path(self.temp.name)
        self.mp = self.root / "mplayer"
        self.mp.write_text(FAKE_MPLAYER)
        self.mp.chmod(0o755)
        self.video = self.root / "my video.mp4"            # (a space in the name, as people write them)
        self.video.write_bytes(b"not really a video")
        self.keys = self.root / "keys"
        self.keys.write_bytes(b"")
        self.env = dict(os.environ, NZ_MPLAYER=str(self.mp), NZ_FB=str(self.root / "fb0"),
                        NZ_BIN=str(HELPERS), NZ_ROOT=str(self.root / "deck"),
                        NZ_VIDEO_TMP=str(self.root), NZ_VIDEO_KEYS=str(self.keys),
                        FAKE_MP_DIR=str(self.root))

    def tearDown(self):
        self.temp.cleanup()

    def play(self, path=None, **env):
        e = dict(self.env, **env)
        return subprocess.run(["dash", str(HELPERS / "nzeus-video"), str(path or self.video)],
                              env=e, capture_output=True, text=True, timeout=30)

    def commands(self):
        p = self.root / "commands.txt"
        return p.read_text().splitlines() if p.exists() else []

    def test_not_installed(self):
        r = self.play(NZ_MPLAYER=str(self.root / "no-mplayer"))
        self.assertEqual(r.returncode, 3)
        self.assertIn("MPlayer is not installed", r.stdout)
        self.assertFalse((self.root / "args.txt").exists())

    def test_missing_file(self):
        r = self.play(self.root / "gone.mp4")
        self.assertEqual(r.returncode, 5)
        self.assertFalse((self.root / "args.txt").exists())

    def test_plays_to_the_end_full_screen(self):
        r = self.play()
        self.assertEqual(r.returncode, 0, r.stdout)
        args = (self.root / "args.txt").read_text().splitlines()
        # straight into the (fake) screen, sound to the ALSA card, fitted into 640 x 480
        self.assertIn("fbdev2:" + str(self.root / "fb0"), args)
        self.assertIn("alsa", args)
        self.assertIn("dsize=640:480:0,scale=0:0,expand=640:480", args)
        self.assertIn("-framedrop", args)
        self.assertIn("-noconsolecontrols", args)
        self.assertEqual(args[-2], str(self.video))       # the file: one argument, spaces kept
        self.assertEqual(args[-1], "HOME=" + str(self.root / "deck/video"))
        self.assertTrue((self.root / "deck/video").is_dir())
        self.assertEqual(list(self.root.glob("nzeus-video-ctl.*")), [])   # the pipe is gone
        self.assertEqual(self.commands(), [])

    def test_buttons_become_commands(self):
        self.keys.write_bytes(presses(A, RIGHT, LEFT, R1, L1, UP, DOWN, X, Y, A, B))
        start = time.time()
        r = self.play(FAKE_MP_SECONDS="20")
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertLess(time.time() - start, 10)          # B stopped it (not the 20 s end)
        self.assertEqual(self.commands(), [
            "pause", "seek 10 0", "seek -10 0", "seek 60 0", "seek -60 0",
            "pausing_keep volume 1", "pausing_keep volume -1",
            "pausing_keep osd_show_progression", "pausing_keep osd_show_progression",
            "pause", "quit"])

    def test_start_stops_too(self):
        self.keys.write_bytes(presses(START))
        r = self.play(FAKE_MP_SECONDS="20")
        self.assertEqual(r.returncode, 0)
        self.assertEqual(self.commands(), ["quit"])

    def test_held_buttons_do_not_repeat(self):
        # value 2 = the kernel's auto-repeat while a button is held: ignored
        data = EVENT.pack(0, 0, 1, RIGHT, 1) + EVENT.pack(0, 0, 1, RIGHT, 2) * 5 + EVENT.pack(0, 0, 1, RIGHT, 0)
        self.keys.write_bytes(data + presses(1) + presses(B))   # (1 = SELECT: does nothing here)
        r = self.play(FAKE_MP_SECONDS="20")
        self.assertEqual(r.returncode, 0)
        self.assertEqual(self.commands(), ["seek 10 0", "quit"])

    def test_stopped_while_still_starting_is_no_error(self):
        # B before MPlayer said "Starting playback...": the owner's choice, not a bad file
        self.keys.write_bytes(presses(B))
        r = self.play(FAKE_MP_SECONDS="20", FAKE_MP_STILL_STARTING="1")
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(self.commands(), ["quit"])

    def test_a_file_mplayer_cannot_read(self):
        r = self.play(FAKE_MP_FAIL="1")
        self.assertEqual(r.returncode, 4)
        self.assertIn("could not play", r.stdout)


if __name__ == "__main__":
    unittest.main()
