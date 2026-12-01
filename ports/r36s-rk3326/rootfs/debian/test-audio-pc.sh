#!/bin/bash
# test-audio-pc.sh [WORK_DIR] - PC test of nzeus-audio (speaker / headphones switch)
# with a FAKE amixer (records every call) and a FAKE headphone input device:
#   - start: SPK when the jack says off, HP when it says on
#   - plug in / unplug events -> HP / SPK, in order
#   - it only ever touches "Playback Mux"
#   - no jack device / amixer failing: no crash, says so
#   - init.d + build-debian enable it; the board file feeds the amp from SPKO
# Proves the PC side only, not the console's speaker.
#   bash ports/r36s-rk3326/rootfs/debian/test-audio-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
A=$HERE/overlay/usr/local/sbin/nzeus-audio
I=$HERE/overlay/etc/init.d/nzeus-audio
PATCH=$HERE/../../kernel/0002-arm64-dts-rockchip-add-R36S-V12-board.patch
T=${1:-$(mktemp -d /tmp/nzeus-audio-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "python3 compiles nzeus-audio" "python3 -m py_compile '$A' && rm -rf '$(dirname "$A")/__pycache__'"
ok "init.d: dash syntax, Provides nzeus-audio, runlevels 2-5" "dash -n '$I' && grep -q '^# Provides: *nzeus-audio\$' '$I' && grep -q '^# Default-Start: *2 3 4 5\$' '$I'"
ok "build-debian enables nzeus-audio (before the Deck)" "grep -q 'nzeus-audio nzeus-modern' '$HERE/build-debian.sh'"
ok "board file: speaker amp fed from SPKO (not HPOL/HPOR)" "grep -q '\"Speaker Amp INL\", \"SPKO\"' '$PATCH' && grep -q '\"Speaker Amp INR\", \"SPKO\"' '$PATCH' && ! grep -q '\"Speaker Amp INL\", \"HPOL\"' '$PATCH'"

F=$T/f
fake() {   # fake JACK(on|off) EVENTS...: a fake console with that jack state and headphone events
    rm -rf "$F"; mkdir -p "$F/dev/input" "$F/sys/class/input/event0/device" "$F/sys/class/input/event1/device"
    echo gpio-keys > "$F/sys/class/input/event0/device/name"
    echo "rk817_ext Headphones" > "$F/sys/class/input/event1/device/name"
    : > "$F/dev/input/event0"
    python3 - "$F/dev/input/event1" "${@:2}" <<'EOF'
import struct, sys
E = struct.Struct("qqHHi")
with open(sys.argv[1], "wb") as f:
    f.write(E.pack(0, 0, 1, 304, 1))                      # a key event: ignored
    for v in sys.argv[2:]:
        f.write(E.pack(0, 0, 5, 2, int(v)))               # SW_HEADPHONE_INSERT
EOF
    cat > "$F/amixer" <<EOF
#!/bin/sh
echo "\$*" >> "$F/calls"
case "\$*" in *"cget name=Headphones Jack"*) echo "numid=1,iface=CARD,name='Headphones Jack'"; echo "  : values=$1" ;; esac
exit \${FAKE_RC:-0}
EOF
    chmod 755 "$F/amixer"; : > "$F/calls"
}
run() { env NZ_SYS="$F/sys" NZ_DEV="$F/dev" NZ_AMIXER="$F/amixer" NZ_AUDIO_SECONDS=1.5 python3 "$A"; }

fake off 1 0 1; out=$(run); rc=$?
sets=$(grep -o 'Playback Mux [A-Z]*' "$F/calls" | awk '{print $3}' | tr '\n' ' ')
ok "jack off at start, then in/out/in -> SPK HP SPK HP" "test $rc = 0 && test \"$sets\" = 'SPK HP SPK HP '"
ok "says so in plain words" "echo \"\$out\" | grep -q 'speaker (start)' && echo \"\$out\" | grep -q 'headphones (plugged in)' && echo \"\$out\" | grep -q 'speaker (unplugged)'"
ok "only Playback Mux is ever set (cget for the jack, cset only for the mux)" "! grep 'cset' '$F/calls' | grep -qv 'name=Playback Mux'"
ok "the key event on the jack device is ignored" "test \$(grep -c cset '$F/calls') = 4"

fake on; out=$(run)
ok "jack on at start -> HP" "grep -q 'cset name=Playback Mux HP' '$F/calls' && ! grep -q 'Mux SPK' '$F/calls'"

fake off; rm "$F/sys/class/input/event1/device/name"; out=$(run); rc=$?
ok "no headphone input device: SPK set, says so, rc 0" "test $rc = 0 && grep -q 'Mux SPK' '$F/calls' && echo \"\$out\" | grep -q 'no .rk817_ext Headphones. input device'"

fake off 1; out=$(FAKE_RC=1 run); rc=$?
ok "amixer failing: no crash, says FAILED" "test $rc = 0 && echo \"\$out\" | grep -q FAILED"

echo "== $pass passed, $fail failed"
test $fail = 0
