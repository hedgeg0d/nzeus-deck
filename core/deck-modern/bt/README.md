# nzeus-bt: NZEUS Deck's Bluetooth program (SD Debian)

`nzeus-bt` finds, pairs and connects Bluetooth keyboards and mice (classic
HID and Bluetooth Low Energy), and plays sound on classic Bluetooth headphones
and speakers (A2DP, see "Sound" below), through the kernel's management socket
(game controllers are HID devices too and pair the same way; the Deck turns
their buttons into the console's, `apps/nzeus-gui/gamepad.c`),
and keeps the pairings in the Deck's folder on `/data`
(`/data/nzeus/deck/nzeus/bluetooth`). The Deck runs it through the small
wrapper `../nzeus-bt` (installed as `deck-bin/nzeus-bt`, the program itself as
`deck-bin/nzeus-bt.bin`); `../nzeus-bt-up.sh` is "Bluetooth on".

| What | Where |
| --- | --- |
| Source | `src/` (C, no libraries beyond libc) |
| Console program | `nzeus-bt-mipsel` (static MIPS32r2, stripped), hash in `SHA256SUMS` |
| PC tests | `tests/` (unit tests + every command against `fake_kernel.py`; `mutants.sh` = deliberate mistakes the tests must catch) |

Build and test (WSL, from the R36S folder; uses the HiChip SDK's MIPS compiler
in `~/r36s/mipsel-buildroot-linux-gnu_sdk-buildroot`):

    bash core/deck-modern/bt/build.sh

It writes `nzeus-bt-mipsel` + `SHA256SUMS` only after all tests pass.
`NZBT_OUT=FILE` writes a check build elsewhere. `NZBT_MUTANTS=1` adds the C
mutants (about 40 minutes).

The system image (`ports/r36s-hichip/rootfs/debian/apply-overlay.sh`) and the updater
(`tools/publish_update.py`) both refuse a `nzeus-bt-mipsel` that does not match
`SHA256SUMS`.

Moved here from `apps/bluetooth/src` on 2026-10-13. The program was rebuilt
from the moved source and came out byte-identical to the one running on the
console (`dd7d5250...`, `deck-bin/nzeus-bt.bin` in the 2026-10-12 live hashes);
unit tests 230/230 (x86 + MIPS), flow tests 112/112 (x86 + MIPS under qemu).
PC tests prove the PC side only; Bluetooth itself was proven on the console
(BLE mouse pairing, 2026-10-11).

## nzeus-bt commands (for people and for the Settings app)

Exit code 0 = success, 1 = failed, 2 = wrong usage. Problems are printed as a
line starting with `error ` (stop) or `warning ` (worked, but read this).

| Command | Output |
|---|---|
| `nzeus-bt on` | `on hci0 ADDRESS, N paired devices` |
| `nzeus-bt off` | `off` |
| `nzeus-bt status` | `key=value` lines: `loaded=yes/no`, `controller=hci0/none`, `address=`, `name=`, `powered=yes/no`, `le=yes/no`, `paired=N`, `connected=N`, `service=running/stopped` |
| `nzeus-bt scan [SECONDS]` | after SECONDS (default 10, 1-120): one line per device, strongest first:<br>`ADDRESS<TAB>NAME<TAB>KIND<TAB>TYPE<TAB>RSSI<TAB>SUPPORTED`<br>KIND: keyboard, mouse, keyboard+mouse, gamepad, joystick, remote, tablet, input, phone, computer, audio, watch, other...<br>TYPE: classic, le, dual. RSSI: signal in dBm (-40 strong, -90 weak; 127 or 0 = unknown). SUPPORTED: yes/no. Name `(no name)` if unknown. |
| `nzeus-bt pair ADDR [--pin NNNN]` | progress lines (below), ends with `connected` (classic) or `connecting - ...` (LE). Up to 90 s. |
| `nzeus-bt connect ADDR` | `connected` / `connected (already)` / `connecting - ...` (LE) |
| `nzeus-bt disconnect ADDR` | `disconnected` (stays paired) |
| `nzeus-bt list` | paired devices: `ADDRESS<TAB>NAME<TAB>KIND<TAB>TYPE<TAB>connected/not-connected` (TYPE classic/le) |
| `nzeus-bt remove ADDR` | `removed` (forgets the key) |
| `nzeus-bt daemon` | the background service (started by ../nzeus-bt-up.sh) |
| `nzeus-bt audio ADDR` | the sound service for paired headphones (runs until stopped; the Deck starts it): log lines `audio: STATE[ - why]` |
| `nzeus-bt audio-stop` | `stopped` / `not running` (the speaker plays again) |
| `nzeus-bt audio-status` | `key=value` lines: `state=` (stopped, waiting, connecting, connected, streaming, paused), `addr=`, `name=`, `pid=`, `why=` |
| `nzeus-bt feed` | reads 44.1 kHz 16-bit stereo on stdin and passes it to the sound service (never waits; drops it when no service runs) |

`pair` progress lines (one per line, first word = what happened):

| Line | Meaning / what the app shows |
|---|---|
| `pairing ADDR (classic)...` | started |
| `passkey 123456 - type it on the keyboard, then press Enter` | show the 6 digits big: "Type 123456 on the keyboard, then press Enter" |
| `typed 3` | the keyboard reports 3 digits typed so far (optional dots) |
| `confirm 123456 - accepted ...` / `confirm - accepting ...` | info only (accepted automatically) |
| `enter-passkey - type the number the device shows, then Enter` | the DEVICE shows a number: ask for it with a number pad and write it + newline to nzeus-bt's stdin |
| `pin 482913 - type it on the keyboard, then press Enter` | old keyboard: show the PIN like a passkey |
| `pin 0000 - using the usual PIN ...` | old mouse: info only |
| `paired` | keys saved |
| `audio - ready for sound: ...` | headphones/speaker paired (no keyboard part): the Deck chooses it as the sound output |
| `connected` / `connecting - ...` | done |
| `error ...` | failed: show the text |
| `warning ...` | worked, show the text small |

## Sound: Bluetooth headphones and speakers (A2DP)

No BlueZ, no PulseAudio/PipeWire, no bluez-alsa: those need D-Bus and
`bluetoothd`, which the SD Debian keeps out on purpose (RAM, and `bluetoothd`
would fight `nzeus-bt` over the dongle). `nzeus-bt` does A2DP itself, like it
does keyboards:

| Part | File | What it does |
| --- | --- | --- |
| SBC encoder | `src/sbc.c` | 8 subbands, 16 blocks, loudness, joint stereo/stereo, 44.1 or 48 kHz, whole-number maths. Bitpool 53 (about 330 kbit/s) unless the headphones want less. |
| AVDTP / A2DP | `src/a2dp.c` | PSM 25: DISCOVER, GET_CAPABILITIES, SET_CONFIGURATION, OPEN, START as the caller; answers the same commands (and SUSPEND, CLOSE, ABORT, DELAY_REPORT) when the headphones call. Media = RTP packets with as many SBC frames as fit the channel's MTU. |
| The service | `src/main.c` `cmd_audio` | calls the headphones (again after 3, 5, 10, 20, 30 s while they are away; after 10 minutes without them it only waits for their call), takes their calls on PSM 25, waits while Bluetooth is off. |

Where the sound comes from: a datagram socket, `/tmp/nzeus-bt-audio.sock`
(mode 0666), raw 44.1 kHz 16-bit stereo:

- the Deck sends a copy of its own sound (`apps/nzeus-gui/btaudio.c`, from `hw_pcm_write`);
- while headphones are chosen, the Deck writes `/etc/asound.conf`: ALSA's
  `default` device plays on the speaker as always and pipes a copy through
  `nzeus-bt feed` (ALSA's `file` plugin), so full-screen programs that use the
  default device are heard too. Choosing "Speaker" removes the file (only a file
  starting with the Deck's own first line is ever removed).

The speaker keeps the time (the copy goes out as fast as the speaker takes it);
the service switches the speaker off (the sound driver's `headphones` setting,
like Settings > Sound > Speaker) while the headphones play and on again when
they pause or disconnect. A speaker the user had switched off stays off. The
volume comes from `/tmp/nzeus-bt-audio.volume` (the Deck's 0..100, same curve
as the console's volume). State for the Deck: `/tmp/nzeus-bt-audio.state`.

Tested on the PC only (`tests/test_flows.py` section 12, x86 + MIPS): pairing,
both directions of AVDTP, RTP headers, volume, pause/resume, disconnect
fallback, Bluetooth off/on, `feed`; the sound is decoded with Debian's own
libsbc (not our code) and must come back as the same tone (SNR > 40 dB at
bitpool 53). Not known until a console test: how it sounds through real
headphones, the CPU load of the encoder at 900 MHz (estimated a few per cent),
and how well the RTL8821CU shares the radio between Wi-Fi and A2DP.

Limits: classic Bluetooth only (no LE Audio), SBC only (no AAC/aptX/LDAC),
44.1 kHz input. There is no SDP server, so headphones that only reconnect
after looking up the console's "audio source" record may not call by
themselves: the service calls them instead.
