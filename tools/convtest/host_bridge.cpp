// PC converter test, PS3 side: the real resource bridge (a copy with the PS3
// archive folder replaced by ./convtest_usrdir), plus exports of its decoders.
#include "build/shipwright_resource_ps3_host.cpp"

extern "C" const void* host_bridge_data(const char* name, size_t* size, uint32_t* type) {
    Resource* r = LoadName(name);
    if (r == nullptr) return nullptr;
    if (size) *size = r->data.size();
    if (type) *type = r->type;
    // Self-check of the test: CONVTEST_CORRUPT=<name> flips one byte of that resource.
    const char* corrupt = getenv("CONVTEST_CORRUPT");
    if (corrupt && r->data.size() > 8 && r->name.find(corrupt) != std::string::npos) r->data[r->data.size() / 2] ^= 0x5A;
    return r->data.empty() ? nullptr : r->data.data();
}
extern "C" void host_bridge_tex(const char* name, uint16_t* w, uint16_t* h, uint32_t* type, uint32_t* flags) {
    Resource* r = LoadName(name);
    if (r == nullptr) return;
    *w = r->width; *h = r->height; *type = r->textureType; *flags = r->textureFlags;
}
extern "C" CollisionHeader* host_bridge_col(const char* name) { return Ps3CollisionForName(name); }
extern "C" void* host_bridge_cs(const char* name) { return Ps3CutsceneForName(name); }
extern "C" SoundFontSample* host_bridge_sample(const char* name) { return Ps3AudioSampleForName(name); }
extern "C" SoundFont* host_bridge_font(const char* name) { return Ps3AudioFontForName(name); }
extern "C" SequenceData* host_bridge_seq(const char* name) { return Ps3AudioSeqForName(name); }

#include "scene_view.h"
static const SvScene* ToView(const Ps3Scene* s) {
    if (s == nullptr) return nullptr;
    SvScene* v = new SvScene();
    v->name = s->name.c_str();
    SvCmd* cmds = new SvCmd[s->cmds.size() ? s->cmds.size() : 1]();
    for (size_t i = 0; i < s->cmds.size(); ++i) {
        const Ps3SceneCmd& c = s->cmds[i];
        SvCmd& o = cmds[i];
        o.id = c.id;
        std::memcpy(o.raw, c.raw, sizeof(o.raw));
        o.actors = c.actors.data(); o.nActors = c.actors.size();
        o.entrances = c.entrances.data(); o.nEntrances = c.entrances.size();
        o.shorts = c.shorts.data(); o.nShorts = c.shorts.size();
        o.lights = c.lights.data(); o.nLights = c.lights.size();
        o.transitions = c.transitions.data(); o.nTransitions = c.transitions.size();
        o.lightSettings = c.lightSettings.data(); o.nLightSettings = c.lightSettings.size();
        o.rooms = c.rooms.data(); o.nRooms = c.rooms.size();
        const char** names = new const char*[c.names.size() + 1];
        for (size_t k = 0; k < c.names.size(); ++k) names[k] = c.names[k].c_str();
        o.names = names; o.nNames = c.names.size();
        o.paths = c.paths.data(); o.nPaths = c.paths.size();
        o.file = c.file.c_str();
        o.mesh = c.mesh ? &c.mesh->header : nullptr;
    }
    v->cmds = cmds; v->nCmds = s->cmds.size();
    const SvScene** alts = new const SvScene*[s->alternates.size() + 1];
    for (size_t k = 0; k < s->alternates.size(); ++k) alts[k] = ToView(s->alternates[k]);
    v->alternates = alts; v->nAlternates = s->alternates.size();
    return v;
}
extern "C" const SvScene* host_bridge_scene(const char* name) { return ToView(LoadSceneResource(name, 0)); }
extern "C" MessageTableEntry* host_bridge_messages(const char* path, int wideText, int isNes) {
    return Ps3LoadMessageTable(path, wideText != 0, isNes != 0);
}

// Mod test (modtest.cpp): texture V1 scales and the number of loaded mods.
extern "C" void host_bridge_tex_scale(const char* name, float* h, float* v) {
    Resource* r = LoadName(name);
    *h = r ? r->hByteScale : 0.0f; *v = r ? r->vPixelScale : 0.0f;
}
extern "C" unsigned host_bridge_mod_count(void) { return oot_ps3_mod_count(); }
