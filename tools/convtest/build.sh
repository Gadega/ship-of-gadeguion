#!/usr/bin/env bash
# Builds tools/convtest/build/convtest (x86-64): SoH factories vs PS3 bridge.
set -e
cd "$(dirname "$0")"
. ./flags.sh
B=build; mkdir -p $B/soh
X=(-std=gnu++20 "${COMMON[@]}" -include unordered_map -include cstring -include future -include thread -include mutex -I$R/tools/convtest/shim "${INC[@]}")
# 1. SoH + LUS factories (compiled once)
F=$U/soh/soh/resource/importer/AudioSampleFactory.cpp
{ sed -n 1,12p $F; echo '#include <tinyxml2.h>'; sed -n 196,244p $F; echo '} // namespace SOH'; } > $B/AudioSampleFactory_binary.cpp
# SoH's cutscene factory, instrumented: notes the kind of every word it reads (W/BBBB/BBH/HBB/HH)
# so the test can build the bytes a big-endian host would hold (compare.cpp).
python3 - $U/soh/soh/resource/importer/CutsceneFactory.cpp $B/CutsceneFactory_kinds.cpp <<'PY'
import sys
s = open(sys.argv[1]).read()
head = '#include <map>\n#include <string>\n#include <vector>\n#include "ship/utils/binarytools/BinaryReader.h"\n' \
       'std::map<std::string, std::vector<unsigned char>> gCsKindsByPath;\nstatic std::vector<unsigned char>* sCsKinds;\n' \
       'static void CsKindNote(Ship::BinaryReader* r, unsigned char k) { if (!sCsKinds) return; size_t w = (r->GetBaseAddress() - 64) / 4; /* position counts the 64-byte OTR header */' \
       ' if (w >= sCsKinds->size()) sCsKinds->resize(w + 1, 0); (*sCsKinds)[w] = k; }\n'
for name, k in (("BBBB", 1), ("BBH", 2), ("HBB", 3), ("HH", 4)):
    a = "static uint32_t read_CMD_%s(Ship::BinaryReader* reader) {\n" % name
    assert s.count(a) == 1, name
    s = s.replace(a, a + "    CsKindNote(reader, %d);\n" % k)
a = "    auto cutscene = std::make_shared<Cutscene>(initData);\n"
assert s.count(a) == 1
s = s.replace(a, a + "    sCsKinds = &gCsKindsByPath[initData->Path];\n    sCsKinds->clear();\n")
open(sys.argv[2], "w").write(head + s)
PY
SRCS=($(ls $U/soh/soh/resource/importer/*.cpp $U/soh/soh/resource/importer/scenecommand/*.cpp $U/soh/soh/resource/type/*.cpp $U/soh/soh/resource/type/scenecommand/*.cpp | grep -v '/AudioSampleFactory.cpp\|/CutsceneFactory.cpp') $B/AudioSampleFactory_binary.cpp $B/CutsceneFactory_kinds.cpp
  $U/libultraship/src/fast/resource/factory/{DisplayList,Vertex,Matrix,Texture}Factory.cpp
  $U/libultraship/src/fast/resource/type/{DisplayList,Texture,Vertex,Matrix}.cpp
  $U/libultraship/src/ship/utils/binarytools/{BinaryReader,MemoryStream,Stream}.cpp
  $U/libultraship/src/ship/resource/{ResourceFactoryBinary,ResourceFactoryXML,Resource}.cpp
  $U/soh/soh/resource/logging/SceneCommandLoggers.cpp)
for s in "${SRCS[@]}"; do
    o=$B/soh/$(basename $(dirname $s))_$(basename ${s%.cpp}).o
    [ -s $o ] && [ $o -nt $s ] && continue
    g++ "${X[@]}" -c $s -o $o
done
g++ "${X[@]}" -c soh_side.cpp -o $B/soh_side.o
g++ "${X[@]}" -c compare.cpp -o $B/compare.o
gcc -O1 -c soh_globals.c -o $B/soh_globals.o
g++ -std=gnu++20 -c soh_logstub.cpp -o $B/soh_logstub.o
# 2. PS3 resource bridge for x86 (archive folder -> ./convtest_usrdir)
sed 's#/dev_hdd0/game/OOTP30048/USRDIR#convtest_usrdir#g' $R/ps3_platform/source/shipwright_resource_ps3.cpp > $B/shipwright_resource_ps3_host.cpp
BF=(-std=gnu++17 -O1 -g -w -fpermissive -DOOT_PS3_HOST_TEST -DF3DEX_GBI_2 -DGBI_UCODE=F3DEX_GBI_2 -DCONTROLLERBUTTONS_T=uint32_t -DLOG_LEVEL_GAME_PRINTS=6
    -I$R/ps3_platform/source -I$R/shipwright_probe/include -I$R/third_party/stb -I$R/upstream_compat/include "${INC[@]}" -I.)
g++ "${BF[@]}" -c host_bridge.cpp -o $B/host_bridge.o
g++ "${BF[@]}" -c $R/shipwright_probe/source/ship_hash.cpp -o $B/ship_hash.o
g++ "${BF[@]}" -c $R/third_party/stb/stb_zlib.cpp -o $B/stb_zlib.o
gcc -O1 -c host_stubs.c -o $B/host_stubs.o
g++ -o $B/convtest $B/compare.o $B/soh_side.o $B/soh_globals.o $B/soh_logstub.o $B/soh/*.o \
    $B/host_bridge.o $B/ship_hash.o $B/stb_zlib.o $B/host_stubs.o -Wl,--unresolved-symbols=ignore-all
echo "convtest built"
