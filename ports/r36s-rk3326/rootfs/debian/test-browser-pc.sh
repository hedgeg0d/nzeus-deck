#!/bin/bash
# test-browser-pc.sh [WORK_DIR] - PC test of the Web app pieces on this console:
#   - nzeus-browser starts NetSurf with console.conf's browser_bpp (32 here),
#     and still 16 when console.conf has none or a bad value (the HiChip)
#   - nzeus-browser-input.py grabs console.conf's browser_button_devices
#     (gpio-keys here), else the HiChip's r36s-keys / serializer-keys
#   - this console's gamepad buttons (BTN_*) become the keys the bridge acts
#     on; the HiChip's keyboard codes pass through unchanged
#   - the kernel fragment has uinput (the bridge's virtual keyboard)
# Uses a FAKE NetSurf and a fake bridge; proves the PC side only.
#   bash ports/r36s-rk3326/rootfs/debian/test-browser-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
DM=$REPO/core/deck-modern
T=${1:-$(mktemp -d /tmp/nzeus-browser-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "nzeus-browser: dash syntax" "dash -n '$DM/nzeus-browser'"
ok "nzeus-browser-input.py compiles" "python3 -m py_compile '$DM/nzeus-browser-input.py' && rm -rf '$DM/__pycache__'"
ok "no control characters in nzeus-browser" "! LC_ALL=C grep -q '[[:cntrl:]]' <(tr -d '\t\n' < '$DM/nzeus-browser')"

# --- nzeus-browser with a fake NetSurf (records its arguments) and a fake bridge (quits = exit 0)
F=$T/f
rm -rf "$F"; mkdir -p "$F/bin" "$F/root"
printf '#!/bin/sh\necho "$@" > "%s/netsurf.args"\nsleep 5\n' "$F" > "$F/netsurf"; chmod +x "$F/netsurf"
printf 'import time, sys\ntime.sleep(1)\nsys.exit(0)\n' > "$F/bin/nzeus-browser-input.py"
printf 'fb_name = rockchipdrmfb\nbrowser_bpp = 32\nbrowser_button_devices = gpio-keys\n' > "$F/rk.conf"
printf 'browser_bpp = abc\n' > "$F/bad.conf"
browse() { rm -f "$F/netsurf.args"; NZ_CONSOLE_CONF=$1 NZ_NETSURF=$F/netsurf NZ_BIN=$F/bin NZ_ROOT=$F/root \
           dash "$DM/nzeus-browser" home > "$F/out" 2>&1; echo $? > "$F/rc"; }
browse "$F/rk.conf"
ok "RK3326 conf: NetSurf gets -b 32" "grep -q -- '-b 32 ' '$F/netsurf.args'"
ok "RK3326 conf: quit gives exit 0" "test \"\$(cat '$F/rc')\" = 0"
browse "$F/none.conf"
ok "no console.conf (HiChip): NetSurf gets -b 16 as before" "grep -q -- '-b 16 ' '$F/netsurf.args'"
browse "$F/bad.conf"
ok "bad browser_bpp: falls back to 16" "grep -q -- '-b 16 ' '$F/netsurf.args'"
ok "start page written" "grep -q 'NZEUS Web' '$F/root/browser/start.html'"

# --- the bridge's pure parts (imported, main() not run)
py() { NZ_CONSOLE_CONF=$1 python3 - "$DM/nzeus-browser-input.py" "$2" <<'EOF'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("bridge", sys.argv[1])
b = importlib.util.module_from_spec(spec); spec.loader.exec_module(b)
print(eval(sys.argv[2], {"b": b}))
EOF
}
ok "bridge: RK3326 conf -> grabs gpio-keys" "test \"\$(py '$F/rk.conf' 'b.button_names()')\" = \"['gpio-keys']\""
ok "bridge: no conf -> the HiChip's devices" "test \"\$(py '$F/none.conf' 'b.button_names()')\" = \"['r36s-keys', 'serializer-keys']\""
ok "bridge: BTN_EAST -> A, BTN_SOUTH -> B" "test \"\$(py '$F/none.conf' '(b.GAMEPAD[305] == b.K_A, b.GAMEPAD[304] == b.K_B)')\" = '(True, True)'"
ok "bridge: BTN_NORTH -> X, BTN_WEST -> Y (Y = type an address)" "test \"\$(py '$F/none.conf' '(b.GAMEPAD[307] == b.K_X, b.GAMEPAD[308] == b.K_Y)')\" = '(True, True)'"
ok "bridge: D-pad, L1 R1 L2 R2, SELECT + START all mapped" "test \"\$(py '$F/none.conf' 'all(c in b.GAMEPAD for c in (544, 545, 546, 547, 310, 311, 312, 313, 314, 315))')\" = True"
ok "bridge: HiChip keyboard codes pass through unchanged" "test \"\$(py '$F/none.conf' 'all(b.GAMEPAD.get(c, c) == c for c in (b.K_A, b.K_B, b.K_X, b.K_Y, b.K_UP, b.K_SELECT, b.K_START, b.K_L1))')\" = True"
ok "bridge: the translation is used in the main loop" "grep -q 'code = GAMEPAD.get(code, code)' '$DM/nzeus-browser-input.py'"
ok "this console's console.conf sets browser_bpp 32 + gpio-keys + the controller helper's r36s-keys" "grep -qx 'browser_bpp = 32' '$HERE/overlay/etc/nzeus/console.conf' && grep -qx 'browser_button_devices = gpio-keys, r36s-keys' '$HERE/overlay/etc/nzeus/console.conf'"
ok "kernel fragment: CONFIG_INPUT_UINPUT=y" "grep -qx 'CONFIG_INPUT_UINPUT=y' '$REPO/ports/r36s-rk3326/kernel/r36s-rk3326.config'"

echo "browser PC test: $pass passed, $fail failed"
test "$fail" = 0
