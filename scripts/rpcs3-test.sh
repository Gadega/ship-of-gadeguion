#!/usr/bin/env bash
# Runs the test run of the current build in RPCS3 on this PC, without a controller.
# Usage: scripts/rpcs3-test.sh [test slugs...]   (none = all tests; e.g. "mods bluewarp")
# Env: WIN_USER_DIR (default /mnt/c/Users/$USER), RPCS3_DIR (default <WIN_USER_DIR>/Desktop/RPCS3), MODS="a.o2r:b.o2r" (":"-separated, copied into
#      USRDIR/mods; MODS=none empties the folder), TIMEOUT_S (default 1800).
# Result: <project>/Logs/RPCS3/autotest-<time>/ (report.txt, screenshots, latest.txt, RPCS3.log)
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WIN_USER_DIR="${WIN_USER_DIR:-/mnt/c/Users/$USER}"
RPCS3_DIR="${RPCS3_DIR:-$WIN_USER_DIR/Desktop/RPCS3}"
PROJECT="$WIN_USER_DIR/Desktop/Ship of Gadeguion"
G="$RPCS3_DIR/dev_hdd0/game/OOTP30048"
U="$G/USRDIR"
PKG="$ROOT/build-real-native-pkg/pkg"
TIMEOUT_S="${TIMEOUT_S:-1800}"

[ -x "$RPCS3_DIR/rpcs3.exe" ] || { echo "RPCS3 not found in $RPCS3_DIR"; exit 2; }
[ -f "$PKG/USRDIR/EBOOT.BIN" ] || { echo "no packaged build (run package-real-native.sh)"; exit 2; }
if /mnt/c/Windows/System32/tasklist.exe 2>/dev/null | grep -qi rpcs3.exe; then
    echo "RPCS3 is already running: close it first"; exit 2
fi
mkdir -p "$U/mods"
cp "$PKG/PARAM.SFO" "$PKG/ICON0.PNG" "$G/"
cp "$PKG/USRDIR/EBOOT.BIN" "$U/EBOOT.BIN"
[ -f "$U/oot.o2r" ] || cp "$PROJECT/Game data/oot.o2r" "$U/oot.o2r"
if [ "${MODS:-}" = none ]; then rm -f "$U/mods/"*
elif [ -n "${MODS:-}" ]; then rm -f "$U/mods/"*; IFS=: read -r -a modlist <<< "$MODS"; for m in "${modlist[@]}"; do cp "$m" "$U/mods/"; done; fi
echo "mods folder: $(ls "$U/mods" | tr '\n' ' ')"
echo "$*" > "$U/autotest"
rm -f "$U/tests/autotest_done"
touch "$U/autotest.started"

echo "starting RPCS3 ($(date +%H:%M:%S)), tests: ${*:-all}"
WIN_EBOOT="$(wslpath -w "$U/EBOOT.BIN")"
# Own config for test runs: the user's config with "Write Color Buffers" on, so the game's
# screenshots / pixel checks see the real picture (otherwise RPCS3 hands back stale memory).
CFG="$RPCS3_DIR/config/autotest_OOTP30048.yml"
sed 's/^  Write Color Buffers: false/  Write Color Buffers: true/' "$RPCS3_DIR/config/config.yml" > "$CFG"
(cd "$RPCS3_DIR" && ./rpcs3.exe --no-gui --config "$(wslpath -w "$CFG")" "$WIN_EBOOT" >/dev/null 2>&1) &
t0=$(date +%s); status=timeout
while [ $(( $(date +%s) - t0 )) -lt "$TIMEOUT_S" ]; do
    if [ -f "$U/tests/autotest_done" ]; then status=done; break; fi
    if ! /mnt/c/Windows/System32/tasklist.exe 2>/dev/null | grep -qi rpcs3.exe && [ $(( $(date +%s) - t0 )) -gt 20 ]; then
        status=rpcs3-exited; break
    fi
    timeout 5 tail -f /dev/null 2>/dev/null # wait 5 s
done
timeout 4 tail -f /dev/null 2>/dev/null # let the game quit by itself
/mnt/c/Windows/System32/taskkill.exe /IM rpcs3.exe /F >/dev/null 2>&1
rm -f "$U/autotest"

OUT="$PROJECT/Logs/RPCS3/autotest-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"
run=""
[ -f "$U/tests/autotest_done" ] && run="$(basename "$(tr -d '\r\n' < "$U/tests/autotest_done")")"
# No done file: only a run folder newer than this start counts (never an older report).
[ -z "$run" ] && run="$(find "$U/tests" -maxdepth 1 -name 'run_*' -newer "$U/autotest.started" -printf '%f\n' 2>/dev/null | sort | tail -1)"
[ -n "$run" ] && [ -d "$U/tests/$run" ] && cp -r "$U/tests/$run/." "$OUT/"
cp "$U/logs/latest.txt" "$OUT/latest.txt" 2>/dev/null
cp "$RPCS3_DIR/log/RPCS3.log" "$OUT/RPCS3.log" 2>/dev/null || cp "$RPCS3_DIR/RPCS3.log" "$OUT/RPCS3.log" 2>/dev/null
echo "status: $status after $(( $(date +%s) - t0 )) s -> $OUT"
[ -f "$OUT/report.txt" ] && sed -n '/=== SUMMARY/,$p' "$OUT/report.txt"
[ "$status" = done ]
