#!/usr/bin/env bash
# Converter test: Ship of Harkinian's factories vs the PS3 resource bridge, on every resource of an
# oot.o2r. Usage: tools/convtest/run.sh <oot.o2r> [work dir]   (report: <work dir>/report.txt)
set -e
O2R="$(readlink -f "$1")"; W="${2:-/tmp/convtest-work}"
HERE="$(cd "$(dirname "$0")" && pwd)"
[ -f "$O2R" ] || { echo "usage: $0 <oot.o2r> [work dir]"; exit 2; }
"$HERE/build.sh"
mkdir -p "$W/o2r" "$W/convtest_usrdir"
ln -sf "$O2R" "$W/convtest_usrdir/oot.o2r"
if [ ! -f "$W/o2r/.extracted" ] || [ "$O2R" -nt "$W/o2r/.extracted" ]; then
    python3 -I -c 'import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$O2R" "$W/o2r"
    touch "$W/o2r/.extracted"
fi
(cd "$W/o2r" && find . -type f ! -name .extracted | sed 's#^\./##' | sort) > "$W/entries.txt"
cd "$W" && "$HERE/build/convtest" "$W/o2r" entries.txt report.txt
cat report.txt
