#!/usr/bin/env bash
# PC mod test: builds a test mod from <oot.o2r> (scripts/make_test_mod.py), puts it in
# convtest_usrdir/mods next to a dummy .otr, and runs the PS3 bridge on it twice
# (alternate assets on, then off). Usage: tools/convtest/modtest.sh <oot.o2r> [work dir]
set -e
O2R="$(readlink -f "$1")"; W="${2:-/tmp/convtest-modtest}"
HERE="$(cd "$(dirname "$0")" && pwd)"; R="$(cd "$HERE/../.." && pwd)"
[ -f "$O2R" ] || { echo "usage: $0 <oot.o2r> [work dir]"; exit 2; }
"$HERE/build.sh" >/dev/null
B="$HERE/build"
g++ -std=gnu++17 -O1 -c "$HERE/modtest.cpp" -o "$B/modtest.o"
g++ -o "$B/modtest" "$B/modtest.o" "$B/host_bridge.o" "$B/ship_hash.o" "$B/stb_zlib.o" "$B/host_stubs.o" \
    $B/soh_globals.o -Wl,--unresolved-symbols=ignore-all
rm -rf "$W/convtest_usrdir"; mkdir -p "$W/convtest_usrdir/mods" "$W/o2r"
ln -sf "$O2R" "$W/convtest_usrdir/oot.o2r"
python3 -I "$R/scripts/make_test_mod.py" "$O2R" "$W/convtest_usrdir/mods/ps3-test-mod.o2r"
echo "not an mpq" > "$W/convtest_usrdir/mods/old-mod.otr"
python3 -I -c 'import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); z.extract("textures/nintendo_rogo_static/nintendo_rogo_static_Tex_000000", sys.argv[2])' "$O2R" "$W/o2r"
cd "$W"
echo "== alternate assets on"; CONVTEST_TRACE=1 "$B/modtest" "$W/o2r" 1 2> >(grep "mods:" >&2)
touch "$W/convtest_usrdir/alt_assets_off"
echo "== alternate assets off"; "$B/modtest" "$W/o2r" 0
