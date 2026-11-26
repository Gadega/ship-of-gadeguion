// PC mod test: the PS3 resource bridge (x86 build) with USRDIR/mods.
// Usage (from tools/convtest/modtest.sh): modtest <original oot.o2r extracted dir>
// Checks: the alt/ logo text wins over the game file, the direct HD heart override is read
// with its V1 size and scales, and the game's own files are still served.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" const void* host_bridge_data(const char* name, size_t* size, uint32_t* type);
extern "C" void host_bridge_tex(const char* name, uint16_t* w, uint16_t* h, uint32_t* type, uint32_t* flags);
extern "C" void host_bridge_tex_scale(const char* name, float* h, float* v);
extern "C" unsigned host_bridge_mod_count(void);

static int sFail = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) sFail = 1;
}

static std::vector<unsigned char> ReadFile(const std::string& path) {
    std::vector<unsigned char> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    unsigned char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: modtest <extracted oot.o2r dir> [expect-alt 0|1]\n"); return 2; }
    const std::string root = argv[1];
    const bool expectAlt = argc < 3 || std::atoi(argv[2]) != 0;
    const char* logo = "textures/nintendo_rogo_static/nintendo_rogo_static_Tex_000000";
    const char* heart = "textures/parameter_static/gHeartFullTex";
    const char* other = "textures/parameter_static/gHeartEmptyTex";

    Check(host_bridge_mod_count() == 1, "one mod loaded from mods/ (the .otr file is skipped)");

    // Logo text: I8 192x32, body after 64-byte header + 16 bytes.
    const std::vector<unsigned char> orig = ReadFile(root + "/" + logo);
    size_t size = 0;
    uint32_t type = 0;
    const unsigned char* data = static_cast<const unsigned char*>(host_bridge_data(logo, &size, &type));
    bool inverted = data && orig.size() == 80 + size;
    bool same = data && orig.size() == 80 + size;
    for (size_t i = 0; data && i < size && i + 80 < orig.size(); ++i) {
        if (data[i] != 255 - orig[80 + i]) inverted = false;
        if (data[i] != orig[80 + i]) same = false;
    }
    if (expectAlt) Check(inverted, "alt/ logo text replaces the game file (alternate assets on)");
    else Check(same, "alt/ logo text ignored (alt_assets_off): game file served");

    uint16_t w = 0, h = 0;
    uint32_t ttype = 0, flags = 0;
    host_bridge_tex(heart, &w, &h, &ttype, &flags);
    float hs = 0, vs = 0;
    host_bridge_tex_scale(heart, &hs, &vs);
    host_bridge_data(heart, &size, &type);
    std::printf("      heart: %ux%u type %u flags %u scale %.2f x %.2f, %zu bytes\n", w, h, ttype, flags, hs, vs, size);
    Check(w == 64 && h == 64 && ttype == 1 && (flags & 1) && hs == 16.0f && vs == 4.0f && size == 64 * 64 * 4,
          "HD heart (texture V1): 64x64 RGBA32, load-as-raw, scales 16 x 4");

    uint16_t ow = 0, oh = 0;
    host_bridge_tex(other, &ow, &oh, &ttype, &flags);
    host_bridge_tex_scale(other, &hs, &vs);
    Check(ow == 16 && oh == 16 && hs == 1.0f && vs == 1.0f, "a file the mod doesn't touch still comes from oot.o2r");
    std::printf(sFail ? "\nMOD TEST: FAILED\n" : "\nMOD TEST: OK\n");
    return sFail;
}
