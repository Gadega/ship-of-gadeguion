// PC converter test: decode every resource of an oot.o2r with Ship of
// Harkinian's own factories (soh_side.cpp) and with the PS3 resource bridge
// (host_bridge.cpp, built for x86), then compare the native structures the game
// receives, field by field, following pointers. Prints one summary line per
// resource type and the first differences of each kind.
//
// Usage: convtest <extracted o2r dir> <list of entries> [report.txt]
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

extern "C" {
#include "z64.h"
#include "z64skin.h"
#include "message_data_static.h"
}
#include "ship/resource/Resource.h"
#include "fast/resource/ResourceType.h"
#include "fast/lus_gbi.h"
#include "fast/resource/type/DisplayList.h"
#include "fast/resource/type/Texture.h"
#include "fast/resource/type/Vertex.h"
#include "fast/resource/type/Matrix.h"
#include "soh/resource/type/SohResourceType.h"
#include "soh/resource/type/Animation.h"
#include "soh/resource/type/Array.h"
#include "soh/resource/type/AudioSample.h"
#include "soh/resource/type/AudioSequence.h"
#include "soh/resource/type/AudioSoundFont.h"
#include "soh/resource/type/Background.h"
#include "soh/resource/type/CollisionHeader.h"
#include "soh/resource/type/Cutscene.h"
#include "soh/resource/type/Path.h"
#include "soh/resource/type/PlayerAnimation.h"
#include "soh/resource/type/Skeleton.h"
#include "soh/resource/type/SkeletonLimb.h"
#include "soh/resource/type/Text.h"
#include "soh/resource/type/Scene.h"
#include "soh/resource/type/scenecommand/SetActorList.h"
#include "soh/resource/type/scenecommand/SetAlternateHeaders.h"
#include "soh/resource/type/scenecommand/SetCameraSettings.h"
#include "soh/resource/type/scenecommand/SetCollisionHeader.h"
#include "soh/resource/type/scenecommand/SetCsCamera.h"
#include "soh/resource/type/scenecommand/SetCutscenes.h"
#include "soh/resource/type/scenecommand/SetEchoSettings.h"
#include "soh/resource/type/scenecommand/SetEntranceList.h"
#include "soh/resource/type/scenecommand/SetExitList.h"
#include "soh/resource/type/scenecommand/SetLightList.h"
#include "soh/resource/type/scenecommand/SetLightingSettings.h"
#include "soh/resource/type/scenecommand/SetMesh.h"
#include "soh/resource/type/scenecommand/SetObjectList.h"
#include "soh/resource/type/scenecommand/SetPathways.h"
#include "soh/resource/type/scenecommand/SetRoomBehavior.h"
#include "soh/resource/type/scenecommand/SetRoomList.h"
#include "soh/resource/type/scenecommand/SetSkyboxModifier.h"
#include "soh/resource/type/scenecommand/SetSkyboxSettings.h"
#include "soh/resource/type/scenecommand/SetSoundSettings.h"
#include "soh/resource/type/scenecommand/SetSpecialObjects.h"
#include "soh/resource/type/scenecommand/SetStartPositionList.h"
#include "soh/resource/type/scenecommand/SetTimeSettings.h"
#include "soh/resource/type/scenecommand/SetTransitionActorList.h"
#include "soh/resource/type/scenecommand/SetWindSettings.h"
#include "scene_view.h"

extern std::string gSohRoot;
extern std::map<std::string, std::vector<unsigned char>> gCsKindsByPath;
std::shared_ptr<Ship::IResource> SohLoad(const std::string& rawPath, uint32_t* typeOut);

extern "C" {
const void* host_bridge_data(const char* name, size_t* size, uint32_t* type);
void host_bridge_tex(const char* name, uint16_t* w, uint16_t* h, uint32_t* type, uint32_t* flags);
CollisionHeader* host_bridge_col(const char* name);
void* host_bridge_cs(const char* name);
SoundFontSample* host_bridge_sample(const char* name);
SoundFont* host_bridge_font(const char* name);
SequenceData* host_bridge_seq(const char* name);
char* ResourceMgr_LoadArrayByNameAsVec3s(const char* path);
MessageTableEntry* host_bridge_messages(const char* path, int wideText, int isNes);
}

namespace {
struct TypeStats {
    unsigned total = 0, same = 0, differ = 0, sohFail = 0, bridgeFail = 0, skipped = 0;
};
std::map<std::string, TypeStats> gStats;
std::map<std::string, unsigned> gKinds;          // "type: field" -> resources with that difference
std::map<std::string, std::vector<std::string>> gExamples;
FILE* gOut = stdout;

struct Cmp {
    std::string type, name;
    std::set<std::string> kinds;
    std::vector<std::string> notes;
    void Diff(const char* field, const char* fmt, ...) {
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        std::string k = type + ": " + field;
        if (kinds.insert(k).second) {
            if (gExamples[k].size() < (getenv("CONVTEST_EXAMPLES") ? 400u : 6u)) gExamples[k].push_back(name + "  " + buf);
        }
    }
    template <typename T> bool Eq(const char* field, T a, T b) {
        if (a == b) return true;
        Diff(field, "soh=%lld ps3=%lld", (long long)a, (long long)b);
        return false;
    }
    bool EqF(const char* field, float a, float b) {
        if (a == b || (std::isnan(a) && std::isnan(b))) return true;
        Diff(field, "soh=%g ps3=%g", (double)a, (double)b);
        return false;
    }
    bool Bytes(const char* field, const void* a, const void* b, size_t n) {
        if (n == 0) return true;
        if (a == nullptr || b == nullptr) {
            if (a != b) { Diff(field, "soh=%p ps3=%p (one is NULL, %zu bytes)", a, b, n); return false; }
            return true;
        }
        if (std::memcmp(a, b, n) == 0) return true;
        const unsigned char* x = (const unsigned char*)a;
        const unsigned char* y = (const unsigned char*)b;
        size_t i = 0, count = 0;
        while (i < n && x[i] == y[i]) ++i;
        for (size_t j = 0; j < n; ++j) count += x[j] != y[j];
        Diff(field, "%zu of %zu bytes differ, first at %zu: soh=%02x ps3=%02x", count, n, i, x[i], y[i]);
        return false;
    }
    // Shipwright passes asset names as "__OTR__path" strings where the N64 had pointers.
    bool Str(const char* field, const void* a, const void* b) {
        const char* x = (const char*)a;
        const char* y = (const char*)b;
        if (x == y) return true;
        if (x == nullptr || y == nullptr) { Diff(field, "soh=%s ps3=%s", x ? x : "NULL", y ? y : "NULL"); return false; }
        if (std::strcmp(x, y) == 0) return true;
        Diff(field, "soh='%.60s' ps3='%.60s'", x, y);
        return false;
    }
};

const char* TypeName(uint32_t t) {
    switch (t) {
        case (uint32_t)Fast::ResourceType::DisplayList: return "DisplayList";
        case (uint32_t)Fast::ResourceType::Vertex: return "Vertex";
        case (uint32_t)Fast::ResourceType::Matrix: return "Matrix";
        case (uint32_t)Fast::ResourceType::Texture: return "Texture";
        case (uint32_t)SOH::ResourceType::SOH_Array: return "Array";
        case (uint32_t)SOH::ResourceType::SOH_Animation: return "Animation";
        case (uint32_t)SOH::ResourceType::SOH_PlayerAnimation: return "PlayerAnimation";
        case (uint32_t)SOH::ResourceType::SOH_Room: return "Scene/Room";
        case (uint32_t)SOH::ResourceType::SOH_CollisionHeader: return "CollisionHeader";
        case (uint32_t)SOH::ResourceType::SOH_Skeleton: return "Skeleton";
        case (uint32_t)SOH::ResourceType::SOH_SkeletonLimb: return "SkeletonLimb";
        case (uint32_t)SOH::ResourceType::SOH_Path: return "Path";
        case (uint32_t)SOH::ResourceType::SOH_Cutscene: return "Cutscene";
        case (uint32_t)SOH::ResourceType::SOH_Text: return "Text";
        case (uint32_t)SOH::ResourceType::SOH_AudioSample: return "AudioSample";
        case (uint32_t)SOH::ResourceType::SOH_AudioSoundFont: return "AudioSoundFont";
        case (uint32_t)SOH::ResourceType::SOH_AudioSequence: return "AudioSequence";
        case (uint32_t)SOH::ResourceType::SOH_Background: return "Background";
        default: return nullptr;
    }
}

// ---------------------------------------------------------------- display lists
bool IsPathOp(int op) {
    return op == (uint8_t)G_VTX_OTR_FILEPATH || op == (uint8_t)G_SETTIMG_OTR_FILEPATH ||
           op == (uint8_t)G_DL_OTR_FILEPATH || op == (uint8_t)G_MTX_OTR_FILEPATH;
}
void CompareDL(Cmp& c, const Gfx* a, size_t na, const Gfx* b, size_t nb) {
    c.Eq("instruction count", (long long)na, (long long)nb);
    const size_t n = na < nb ? na : nb;
    for (size_t i = 0; i < n; ++i) {
        uintptr_t a0 = a[i].words.w0, a1 = a[i].words.w1, b0 = b[i].words.w0, b1 = b[i].words.w1;
        const int op = (int)((a0 >> 24) & 0xFF);
        char field[64];
        if (a0 != b0) {
            snprintf(field, sizeof(field), "opcode %02X w0", op);
            c.Diff(field, "instr %zu: soh=%016llx ps3=%016llx", i, (unsigned long long)a0, (unsigned long long)b0);
            continue;
        }
        if (a1 == b1) continue;
        if (IsPathOp(op)) {
            snprintf(field, sizeof(field), "opcode %02X path", op);
            c.Str(field, (const void*)a1, (const void*)b1);
            continue;
        }
        snprintf(field, sizeof(field), "opcode %02X w1", op);
        c.Diff(field, "instr %zu: soh=%016llx ps3=%016llx", i, (unsigned long long)a1, (unsigned long long)b1);
    }
}

// ---------------------------------------------------------------- limbs / skeletons
void CompareLimb(Cmp& c, SOH::LimbType type, const void* sa, const void* pa) {
    if (sa == nullptr || pa == nullptr) { c.Eq("limb pointer null", sa == nullptr, pa == nullptr); return; }
    switch (type) {
        case SOH::LimbType::Standard: {
            const StandardLimb* s = (const StandardLimb*)sa; const StandardLimb* p = (const StandardLimb*)pa;
            c.Bytes("standard jointPos", &s->jointPos, &p->jointPos, sizeof(Vec3s));
            c.Eq("standard child", s->child, p->child); c.Eq("standard sibling", s->sibling, p->sibling);
            c.Str("standard dList", s->dList, p->dList);
            break;
        }
        case SOH::LimbType::LOD: {
            const LodLimb* s = (const LodLimb*)sa; const LodLimb* p = (const LodLimb*)pa;
            c.Bytes("lod jointPos", &s->jointPos, &p->jointPos, sizeof(Vec3s));
            c.Eq("lod child", s->child, p->child); c.Eq("lod sibling", s->sibling, p->sibling);
            c.Str("lod dLists[0]", s->dLists[0], p->dLists[0]); c.Str("lod dLists[1]", s->dLists[1], p->dLists[1]);
            break;
        }
        case SOH::LimbType::Curve: {
            const SkelCurveLimb* s = (const SkelCurveLimb*)sa; const SkelCurveLimb* p = (const SkelCurveLimb*)pa;
            c.Eq("curve firstChildIdx", s->firstChildIdx, p->firstChildIdx);
            c.Eq("curve nextLimbIdx", s->nextLimbIdx, p->nextLimbIdx);
            c.Str("curve dList[0]", s->dList[0], p->dList[0]); c.Str("curve dList[1]", s->dList[1], p->dList[1]);
            break;
        }
        case SOH::LimbType::Skin: {
            const SkinLimb* s = (const SkinLimb*)sa; const SkinLimb* p = (const SkinLimb*)pa;
            c.Bytes("skin jointPos", &s->jointPos, &p->jointPos, sizeof(Vec3s));
            c.Eq("skin child", s->child, p->child); c.Eq("skin sibling", s->sibling, p->sibling);
            c.Eq("skin segmentType", s->segmentType, p->segmentType);
            if (s->segmentType == 11) c.Str("skin segment dlist", s->segment, p->segment);
            if (s->segmentType == 4 && s->segment && p->segment) {
                const SkinAnimatedLimbData* sa2 = (const SkinAnimatedLimbData*)s->segment;
                const SkinAnimatedLimbData* pa2 = (const SkinAnimatedLimbData*)p->segment;
                c.Eq("skin totalVtxCount", sa2->totalVtxCount, pa2->totalVtxCount);
                c.Eq("skin limbModifCount", sa2->limbModifCount, pa2->limbModifCount);
                c.Str("skin anim dlist", sa2->dlist, pa2->dlist);
                const unsigned m = sa2->limbModifCount < pa2->limbModifCount ? sa2->limbModifCount : pa2->limbModifCount;
                for (unsigned i = 0; i < m; ++i) {
                    const SkinLimbModif& x = sa2->limbModifications[i];
                    const SkinLimbModif& y = pa2->limbModifications[i];
                    c.Eq("skin modif vtxCount", x.vtxCount, y.vtxCount);
                    c.Eq("skin modif transformCount", x.transformCount, y.transformCount);
                    c.Eq("skin modif unk_4", x.unk_4, y.unk_4);
                    if (x.vtxCount == y.vtxCount) c.Bytes("skin vertices", x.skinVertices, y.skinVertices, x.vtxCount * sizeof(SkinVertex));
                    if (x.transformCount == y.transformCount) {
                        for (unsigned t = 0; t < x.transformCount; ++t) {
                            const SkinTransformation& u = x.limbTransformations[t];
                            const SkinTransformation& v = y.limbTransformations[t];
                            c.Eq("skin transform limbIndex", u.limbIndex, v.limbIndex);
                            c.Eq("skin transform x", u.x, v.x); c.Eq("skin transform y", u.y, v.y);
                            c.Eq("skin transform z", u.z, v.z); c.Eq("skin transform scale", u.scale, v.scale);
                        }
                    }
                }
            }
            break;
        }
        default: c.Diff("limb type", "unhandled limb type %d", (int)type); break;
    }
}

// ---------------------------------------------------------------- audio
void CompareEnvelope(Cmp& c, const AdsrEnvelope* a, const AdsrEnvelope* b) {
    if (a == nullptr || b == nullptr) { c.Eq("envelope null", a == nullptr, b == nullptr); return; }
    for (int i = 0; i < 64; ++i) {
        if (!c.Eq("envelope delay (as the PS3 reads it)", (s16)BE16SWAP(a[i].delay), b[i].delay) ||
            !c.Eq("envelope arg (as the PS3 reads it)", (s16)BE16SWAP(a[i].arg), b[i].arg)) return;
        const s16 d = (s16)BE16SWAP(a[i].delay);
        if (d == 0 || d == -1 || d == -2 || d == -3) return; // ADSR_DISABLE/HANG/GOTO/RESTART end the list
    }
}
std::set<const void*> gSeenSamples;
void CompareSample(Cmp& c, const SoundFontSample* a, const SoundFontSample* b) {
    if (a == nullptr || b == nullptr) { c.Eq("sample null", a == nullptr, b == nullptr); return; }
    c.Eq("sample codec", (unsigned)a->codec, (unsigned)b->codec);
    c.Eq("sample medium", (unsigned)a->medium, (unsigned)b->medium);
    c.Eq("sample unk_bit26", (unsigned)a->unk_bit26, (unsigned)b->unk_bit26);
    c.Eq("sample isRelocated", (unsigned)a->isRelocated, (unsigned)b->isRelocated);
    c.Eq("sample size", a->size, b->size);
    if (a->size == b->size) c.Bytes("sample data", a->sampleAddr, b->sampleAddr, a->size);
    if (a->loop && b->loop) {
        c.Eq("loop start", a->loop->start, b->loop->start);
        c.Eq("loop end", a->loop->loopEnd, b->loop->loopEnd);
        c.Eq("loop count", a->loop->count, b->loop->count);
        // loop->sampleEnd: SoH's factory never sets it (uninitialized) and no game code reads it.
        if (a->loop->count != 0) c.Bytes("loop predictorState", a->loop->predictorState, b->loop->predictorState, 32);
    } else c.Eq("loop null", a->loop == nullptr, b->loop == nullptr);
    if (a->book && b->book) {
        c.Eq("book order", a->book->order, b->book->order);
        c.Eq("book npredictors", a->book->npredictors, b->book->npredictors);
        if (a->book->order == b->book->order && a->book->npredictors == b->book->npredictors)
            c.Bytes("book data", a->book->book, b->book->book, (size_t)8 * a->book->order * a->book->npredictors * sizeof(s16));
    } else c.Eq("book null", a->book == nullptr, b->book == nullptr);
}
void CompareSound(Cmp& c, const char* what, const SoundFontSound& a, const SoundFontSound& b) {
    std::string f = std::string(what) + " tuning";
    c.EqF(f.c_str(), a.tuning, b.tuning);
    CompareSample(c, a.sample, b.sample);
}
void CompareFont(Cmp& c, const SoundFont* a, const SoundFont* b) {
    c.Eq("numInstruments", a->numInstruments, b->numInstruments);
    c.Eq("numDrums", a->numDrums, b->numDrums);
    c.Eq("sampleBankId1", a->sampleBankId1, b->sampleBankId1);
    c.Eq("sampleBankId2", a->sampleBankId2, b->sampleBankId2);
    c.Eq("numSfx", a->numSfx, b->numSfx);
    c.Eq("fntIndex", a->fntIndex, b->fntIndex);
    for (unsigned i = 0; i < a->numInstruments && i < b->numInstruments; ++i) {
        const Instrument* x = a->instruments[i];
        const Instrument* y = b->instruments[i];
        if (x == nullptr || y == nullptr) { c.Eq("instrument null", x == nullptr, y == nullptr); continue; }
        c.Eq("instrument loaded", x->loaded, y->loaded);
        c.Eq("instrument normalRangeLo", x->normalRangeLo, y->normalRangeLo);
        c.Eq("instrument normalRangeHi", x->normalRangeHi, y->normalRangeHi);
        c.Eq("instrument releaseRate", x->releaseRate, y->releaseRate);
        CompareEnvelope(c, x->envelope, y->envelope);
        CompareSound(c, "instrument low", x->lowNotesSound, y->lowNotesSound);
        CompareSound(c, "instrument normal", x->normalNotesSound, y->normalNotesSound);
        CompareSound(c, "instrument high", x->highNotesSound, y->highNotesSound);
    }
    for (unsigned i = 0; i < a->numDrums && i < b->numDrums; ++i) {
        const Drum* x = a->drums[i];
        const Drum* y = b->drums[i];
        if (x == nullptr || y == nullptr) { c.Eq("drum null", x == nullptr, y == nullptr); continue; }
        c.Eq("drum releaseRate", x->releaseRate, y->releaseRate);
        c.Eq("drum pan", x->pan, y->pan);
        c.Eq("drum loaded", x->loaded, y->loaded);
        CompareEnvelope(c, x->envelope, y->envelope);
        CompareSound(c, "drum", x->sound, y->sound);
    }
    for (unsigned i = 0; i < a->numSfx && i < b->numSfx; ++i) {
        const SoundFontSound& x = a->soundEffects[i];
        const SoundFontSound& y = b->soundEffects[i];
        if (getenv("CONVTEST_SFX") && ((x.sample == nullptr) != (y.sample == nullptr) || x.tuning != y.tuning))
            fprintf(stderr, "sfx %u: soh sample=%p tuning=%g | ps3 sample=%p tuning=%g size=%u\n", i, (void*)x.sample, (double)x.tuning,
                    (void*)y.sample, (double)y.tuning, y.sample ? y.sample->size : 0u);
        // An empty entry in the archive (has=0): SoH leaves its SoundFontSound uninitialized, which on
        // this PC repeats the previous entry; the bridge stores {NULL, 0} like the N64 data.
        if (y.sample == nullptr && y.tuning == 0.0f && i > 0 && x.sample == a->soundEffects[i - 1].sample) continue;
        CompareSound(c, "sfx", x, y);
    }
}

// ---------------------------------------------------------------- scenes / rooms
std::string NoOtr(const char* x) {
    std::string v = x ? x : "";
    return v.compare(0, 7, "__OTR__") == 0 ? v.substr(7) : v;
}
void Field(char* out, size_t n, uint32_t id, const char* what) { snprintf(out, n, "cmd %02X %s", id, what); }
#define F(what) (Field(fbuf, sizeof(fbuf), id, what), fbuf)
template <typename T, typename U> void Arr(Cmp& c, uint32_t id, const char* what, const T* a, size_t na, const U* b, size_t nb) {
    static_assert(sizeof(T) == sizeof(U), "SoH and game struct sizes differ");
    char fbuf[96];
    snprintf(fbuf, sizeof(fbuf), "cmd %02X %s count", id, what);
    c.Eq(fbuf, (long long)na, (long long)nb);
    snprintf(fbuf, sizeof(fbuf), "cmd %02X %s", id, what);
    c.Bytes(fbuf, a, b, (na < nb ? na : nb) * sizeof(T));
}
void CompareImage(Cmp& c, uint32_t id, const BgImage& a, const BgImage& b) {
    char fbuf[96];
    c.Eq(F("image unk_00"), a.unk_00, b.unk_00); c.Eq(F("image id"), a.id, b.id);
    c.Str(F("image source"), a.source, b.source);
    c.Eq(F("image unk_0C"), a.unk_0C, b.unk_0C); c.Eq(F("image tlut"), (uintptr_t)a.tlut, (uintptr_t)b.tlut);
    c.Eq(F("image width"), a.width, b.width); c.Eq(F("image height"), a.height, b.height);
    c.Eq(F("image fmt"), a.fmt, b.fmt); c.Eq(F("image siz"), a.siz, b.siz);
    c.Eq(F("image mode0"), a.mode0, b.mode0); c.Eq(F("image tlutCount"), a.tlutCount, b.tlutCount);
}
void CompareMesh(Cmp& c, const MeshHeader* a, const MeshHeader* b) {
    const uint32_t id = 0x0A;
    char fbuf[96];
    if (a == nullptr || b == nullptr) { c.Eq(F("mesh null"), a == nullptr, b == nullptr); return; }
    if (!c.Eq(F("mesh type"), a->base.type, b->base.type)) return;
    if (a->base.type == 0) {
        c.Eq(F("polygon0 num"), a->polygon0.num, b->polygon0.num);
        for (unsigned i = 0; i < a->polygon0.num && i < b->polygon0.num; ++i) {
            const PolygonDlist& x = ((const PolygonDlist*)a->polygon0.start)[i];
            const PolygonDlist& y = ((const PolygonDlist*)b->polygon0.start)[i];
            c.Str(F("polygon0 opa"), x.opa, y.opa);
            c.Str(F("polygon0 xlu"), x.xlu, y.xlu);
        }
    } else if (a->base.type == 2) {
        c.Eq(F("polygon2 num"), a->polygon2.num, b->polygon2.num);
        for (unsigned i = 0; i < a->polygon2.num && i < b->polygon2.num; ++i) {
            const PolygonDlist2& x = ((const PolygonDlist2*)a->polygon2.start)[i];
            const PolygonDlist2& y = ((const PolygonDlist2*)b->polygon2.start)[i];
            c.Bytes(F("polygon2 pos"), &x.pos, &y.pos, sizeof(Vec3s)); c.Eq(F("polygon2 unk_06"), x.unk_06, y.unk_06);
            c.Str(F("polygon2 opa"), x.opa, y.opa); c.Str(F("polygon2 xlu"), x.xlu, y.xlu);
        }
    } else if (a->base.type == 1) {
        c.Eq(F("polygon1 format"), a->polygon1.format, b->polygon1.format);
        if (a->polygon1.dlist && b->polygon1.dlist) {
            const PolygonDlist* x = (const PolygonDlist*)a->polygon1.dlist; const PolygonDlist* y = (const PolygonDlist*)b->polygon1.dlist;
            c.Str(F("polygon1 opa"), x->opa, y->opa); c.Str(F("polygon1 xlu"), x->xlu, y->xlu);
        } else c.Eq(F("polygon1 dlist null"), a->polygon1.dlist == nullptr, b->polygon1.dlist == nullptr);
        if (a->polygon1.format == 1) {
            const auto& x = a->polygon1.single; const auto& y = b->polygon1.single;
            // single.unk_0C: SoH holds varying values there; the game never reads it (z_room.c uses the rest).
            c.Str(F("single source"), x.source, y.source);
            c.Eq(F("single tlut"), (uintptr_t)x.tlut, (uintptr_t)y.tlut);
            c.Eq(F("single width"), x.width, y.width); c.Eq(F("single height"), x.height, y.height);
            c.Eq(F("single fmt"), x.fmt, y.fmt); c.Eq(F("single siz"), x.siz, y.siz);
            c.Eq(F("single mode0"), x.mode0, y.mode0); c.Eq(F("single tlutCount"), x.tlutCount, y.tlutCount);
        }
        else {
            c.Eq(F("polygon1 multi count"), a->polygon1.multi.count, b->polygon1.multi.count);
            for (unsigned i = 0; i < a->polygon1.multi.count && i < b->polygon1.multi.count; ++i)
                CompareImage(c, id, a->polygon1.multi.list[i], b->polygon1.multi.list[i]);
        }
    }
}
void CompareScene(Cmp& c, SOH::Scene* s, const SvScene* p, int depth) {
    char fbuf[96];
    uint32_t id = 0xFF;
    if (!c.Eq("command count", (long long)s->commands.size(), (long long)p->nCmds)) {}
    const size_t n = s->commands.size() < p->nCmds ? s->commands.size() : p->nCmds;
    for (size_t i = 0; i < n; ++i) {
        const auto& sc = s->commands[i];
        const SvCmd& pc = p->cmds[i];
        id = (uint32_t)sc->cmdId;
        if (!c.Eq("command id (stream out of step)", id, pc.id)) return;
        switch (id) {
            case 0x00: { auto x = std::static_pointer_cast<SOH::SetStartPositionList>(sc);
                Arr(c, id, "start positions", x->startPositions.data(), x->startPositions.size(), pc.actors, pc.nActors); break; }
            case 0x01: { auto x = std::static_pointer_cast<SOH::SetActorList>(sc);
                Arr(c, id, "actors", x->actorList.data(), x->actorList.size(), pc.actors, pc.nActors); break; }
            case 0x03: { auto x = std::static_pointer_cast<SOH::SetCollisionHeader>(sc);
                c.Eq(F("collision file"), NoOtr(x->fileName.c_str()) == NoOtr(pc.file), true); break; }
            case 0x17: { auto x = std::static_pointer_cast<SOH::SetCutscenes>(sc);
                c.Eq(F("cutscene file"), NoOtr(x->fileName.c_str()) == NoOtr(pc.file), true); break; }
            case 0x04: { auto x = std::static_pointer_cast<SOH::SetRoomList>(sc);
                c.Eq(F("rooms count"), (long long)x->rooms.size(), (long long)pc.nRooms);
                for (size_t k = 0; k < x->rooms.size() && k < pc.nRooms; ++k) {
                    c.Eq(F("room file"), NoOtr(x->rooms[k].fileName) == NoOtr(pc.rooms[k].fileName), true);
                    c.Eq(F("room vromStart"), x->rooms[k].vromStart, pc.rooms[k].vromStart);
                    c.Eq(F("room vromEnd"), x->rooms[k].vromEnd, pc.rooms[k].vromEnd);
                }
                break; }
            case 0x05: { auto x = std::static_pointer_cast<SOH::SetWindSettings>(sc);
                c.Eq(F("windWest"), (int8_t)x->settings.windWest, (int8_t)pc.raw[0]); c.Eq(F("windVertical"), (int8_t)x->settings.windVertical, (int8_t)pc.raw[1]);
                c.Eq(F("windSouth"), (int8_t)x->settings.windSouth, (int8_t)pc.raw[2]); c.Eq(F("windSpeed"), (uint8_t)x->settings.windSpeed, pc.raw[3]); break; }
            case 0x06: { auto x = std::static_pointer_cast<SOH::SetEntranceList>(sc);
                Arr(c, id, "entrances", x->entrances.data(), x->entrances.size(), pc.entrances, pc.nEntrances); break; }
            case 0x07: { auto x = std::static_pointer_cast<SOH::SetSpecialObjects>(sc);
                c.Eq(F("elfMessage"), (int8_t)x->specialObjects.elfMessage, (int8_t)pc.raw[0]);
                c.Eq(F("globalObject"), (int16_t)x->specialObjects.globalObject, (int16_t)(pc.raw[1] | (pc.raw[2] << 8))); break; }
            case 0x08: { auto x = std::static_pointer_cast<SOH::SetRoomBehavior>(sc);
                c.Eq(F("gameplayFlags"), (int8_t)x->roomBehavior.gameplayFlags, (int8_t)pc.raw[0]);
                c.Eq(F("gameplayFlags2"), (int32_t)x->roomBehavior.gameplayFlags2,
                     (int32_t)(pc.raw[1] | (pc.raw[2] << 8) | (pc.raw[3] << 16) | ((uint32_t)pc.raw[4] << 24))); break; }
            case 0x0A: { auto x = std::static_pointer_cast<SOH::SetMesh>(sc);
                CompareMesh(c, (const MeshHeader*)x->GetRawPointer(), pc.mesh); break; }
            case 0x0B: { auto x = std::static_pointer_cast<SOH::SetObjectList>(sc);
                Arr(c, id, "objects", x->objects.data(), x->objects.size(), (const int16_t*)pc.shorts, pc.nShorts); break; }
            case 0x13: { auto x = std::static_pointer_cast<SOH::SetExitList>(sc);
                Arr(c, id, "exits", x->exits.data(), x->exits.size(), (const uint16_t*)pc.shorts, pc.nShorts); break; }
            case 0x0C: { auto x = std::static_pointer_cast<SOH::SetLightList>(sc);
                c.Eq(F("lights count"), (long long)x->lightList.size(), (long long)pc.nLights);
                for (size_t k = 0; k < x->lightList.size() && k < pc.nLights; ++k) {
                    const auto& u = x->lightList[k]; const LightInfo& v = pc.lights[k];
                    c.Eq(F("light type"), u.type, v.type);
                    c.Eq(F("light x"), u.params.point.x, v.params.point.x); c.Eq(F("light y"), u.params.point.y, v.params.point.y);
                    c.Eq(F("light z"), u.params.point.z, v.params.point.z);
                    c.Bytes(F("light color"), u.params.point.color, v.params.point.color, 3);
                    c.Eq(F("light drawGlow"), u.params.point.drawGlow, v.params.point.drawGlow);
                    c.Eq(F("light radius"), u.params.point.radius, v.params.point.radius);
                }
                break; }
            case 0x0D: { auto x = std::static_pointer_cast<SOH::SetPathways>(sc);
                std::vector<const SOH::PathData*> flat;
                for (const std::string& f : x->pathFileNames) {
                    auto res = SohLoad(f, nullptr);
                    if (!res) { c.Diff(F("path file"), "SoH could not load %s", f.c_str()); continue; }
                    auto path = std::static_pointer_cast<SOH::Path>(res);
                    for (const SOH::PathData& d : path->pathData) flat.push_back(&d);
                }
                c.Eq(F("paths count"), (long long)flat.size(), (long long)pc.nPaths);
                for (size_t k = 0; k < flat.size() && k < pc.nPaths; ++k) {
                    if (c.Eq(F("path point count"), (unsigned)flat[k]->count, (unsigned)pc.paths[k].count))
                        c.Bytes(F("path points"), flat[k]->points, pc.paths[k].points, flat[k]->count * sizeof(Vec3s));
                }
                break; }
            case 0x0E: { auto x = std::static_pointer_cast<SOH::SetTransitionActorList>(sc);
                c.Eq(F("transition count"), (long long)x->transitionActorList.size(), (long long)pc.nTransitions);
                for (size_t k = 0; k < x->transitionActorList.size() && k < pc.nTransitions; ++k) {
                    const auto& u = x->transitionActorList[k]; const TransitionActorEntry& v = pc.transitions[k];
                    c.Eq(F("transition front room"), u.sides[0].room, v.sides[0].room); c.Eq(F("transition front effects"), u.sides[0].effects, v.sides[0].effects);
                    c.Eq(F("transition back room"), u.sides[1].room, v.sides[1].room); c.Eq(F("transition back effects"), u.sides[1].effects, v.sides[1].effects);
                    c.Eq(F("transition id"), u.id, v.id); c.Bytes(F("transition pos"), &u.pos, &v.pos, sizeof(Vec3s));
                    c.Eq(F("transition rotY"), u.rotY, v.rotY); c.Eq(F("transition params"), u.params, v.params);
                }
                break; }
            case 0x0F: { auto x = std::static_pointer_cast<SOH::SetLightingSettings>(sc);
                c.Eq(F("light settings count"), (long long)x->settings.size(), (long long)pc.nLightSettings);
                for (size_t k = 0; k < x->settings.size() && k < pc.nLightSettings; ++k) {
                    const auto& u = x->settings[k]; const EnvLightSettings& v = pc.lightSettings[k];
                    c.Bytes(F("ambientColor"), u.ambientColor, v.ambientColor, 3); c.Bytes(F("light1Dir"), u.light1Dir, v.light1Dir, 3);
                    c.Bytes(F("light1Color"), u.light1Color, v.light1Color, 3); c.Bytes(F("light2Dir"), u.light2Dir, v.light2Dir, 3);
                    c.Bytes(F("light2Color"), u.light2Color, v.light2Color, 3); c.Bytes(F("fogColor"), u.fogColor, v.fogColor, 3);
                    c.Eq(F("fogNear"), u.fogNear, v.fogNear); c.Eq(F("fogFar"), u.fogFar, v.fogFar);
                }
                break; }
            case 0x10: { auto x = std::static_pointer_cast<SOH::SetTimeSettings>(sc);
                c.Eq(F("hour"), (uint8_t)x->settings.hour, pc.raw[0]); c.Eq(F("minute"), (uint8_t)x->settings.minute, pc.raw[1]);
                c.Eq(F("timeIncrement"), (int8_t)x->settings.timeIncrement, (int8_t)pc.raw[2]); break; }
            case 0x11: { auto x = std::static_pointer_cast<SOH::SetSkyboxSettings>(sc);
                c.Eq(F("skybox unk"), (uint8_t)x->settings.unk, pc.raw[0]); c.Eq(F("skyboxId"), (uint8_t)x->settings.skyboxId, pc.raw[1]);
                c.Eq(F("weather"), (uint8_t)x->settings.weather, pc.raw[2]); c.Eq(F("indoors"), (uint8_t)x->settings.indoors, pc.raw[3]); break; }
            case 0x12: { auto x = std::static_pointer_cast<SOH::SetSkyboxModifier>(sc);
                c.Eq(F("skyboxDisabled"), (uint8_t)x->modifier.skyboxDisabled, pc.raw[0]);
                c.Eq(F("sunMoonDisabled"), (uint8_t)x->modifier.sunMoonDisabled, pc.raw[1]); break; }
            case 0x15: { auto x = std::static_pointer_cast<SOH::SetSoundSettings>(sc);
                c.Eq(F("reverb"), (uint8_t)x->settings.reverb, pc.raw[0]); c.Eq(F("natureAmbienceId"), (uint8_t)x->settings.natureAmbienceId, pc.raw[1]);
                c.Eq(F("seqId"), (uint8_t)x->settings.seqId, pc.raw[2]); break; }
            case 0x16: { auto x = std::static_pointer_cast<SOH::SetEchoSettings>(sc);
                c.Eq(F("echo"), (uint8_t)x->settings.echo, pc.raw[0]); break; }
            case 0x19: { auto x = std::static_pointer_cast<SOH::SetCameraSettings>(sc);
                c.Eq(F("cameraMovement"), (uint8_t)x->settings.cameraMovement, pc.raw[0]);
                c.Eq(F("worldMapArea"), (int32_t)x->settings.worldMapArea,
                     (int32_t)(pc.raw[1] | (pc.raw[2] << 8) | (pc.raw[3] << 16) | ((uint32_t)pc.raw[4] << 24))); break; }
            case 0x18: { auto x = std::static_pointer_cast<SOH::SetAlternateHeaders>(sc);
                c.Eq(F("alternate header count"), (long long)x->headers.size(), (long long)p->nAlternates);
                if (depth > 0) break; // the bridge loads alternate headers of the main header only
                for (size_t k = 0; k < x->headers.size() && k < p->nAlternates; ++k) {
                    if (!x->headers[k] || !p->alternates[k]) { c.Eq(F("alternate header present"), (bool)x->headers[k], p->alternates[k] != nullptr); continue; }
                    CompareScene(c, x->headers[k].get(), p->alternates[k], depth + 1);
                }
                break; }
            default: break; // 0x02 cs camera (unused), 0x14 end
        }
    }
}
#undef F

// ---------------------------------------------------------------- one resource
void CompareOne(const std::string& name) {
    uint32_t type = 0;
    std::shared_ptr<Ship::IResource> soh = SohLoad(name, &type);
    const char* tn = TypeName(type);
    if (tn == nullptr) return; // blobs, raw files
    TypeStats& st = gStats[tn];
    ++st.total;
    Cmp c;
    c.type = tn;
    c.name = name;
    if (soh == nullptr) { ++st.sohFail; c.Diff("SoH factory", "SoH failed to load it"); }

    size_t psize = 0;
    uint32_t ptype = 0;
    bool bridgeOk = true;
    const char* cname = name.c_str();
    switch (type) {
        case (uint32_t)Fast::ResourceType::DisplayList: {
            const Gfx* p = (const Gfx*)host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto dl = std::static_pointer_cast<Fast::DisplayList>(soh);
            if (getenv("CONVTEST_DUMPDL") && name.find(getenv("CONVTEST_DUMPDL")) != std::string::npos) {
                for (size_t i = 0; i < dl->Instructions.size(); ++i) {
                    const Gfx& g = dl->Instructions[i];
                    const int op = (int)((g.words.w0 >> 24) & 0xFF);
                    fprintf(stderr, "%3zu: %02X %016llx %016llx%s%s\n", i, op, (unsigned long long)g.words.w0, (unsigned long long)g.words.w1,
                            IsPathOp(op) ? "  " : "", IsPathOp(op) ? (const char*)g.words.w1 : "");
                }
            }
            CompareDL(c, dl->Instructions.data(), dl->Instructions.size(), p, psize / sizeof(Gfx));
            break;
        }
        case (uint32_t)Fast::ResourceType::Vertex: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto v = std::static_pointer_cast<Fast::Vertex>(soh);
            c.Eq("vertex count", (long long)v->VertexList.size(), (long long)(psize / sizeof(Vtx)));
            c.Bytes("vertex data", v->VertexList.data(), p, std::min(v->VertexList.size() * sizeof(Vtx), psize));
            break;
        }
        case (uint32_t)Fast::ResourceType::Matrix: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto m = std::static_pointer_cast<Fast::Matrix>(soh);
            c.Eq("matrix size", (long long)sizeof(Mtx), (long long)psize);
            c.Bytes("matrix data", &m->Matrx, p, std::min(sizeof(Mtx), psize));
            break;
        }
        case (uint32_t)Fast::ResourceType::Texture: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto t = std::static_pointer_cast<Fast::Texture>(soh);
            uint16_t w = 0, h = 0; uint32_t tt = 0, fl = 0;
            host_bridge_tex(cname, &w, &h, &tt, &fl);
            c.Eq("width", t->Width, w); c.Eq("height", t->Height, h);
            c.Eq("texture type", (unsigned)t->Type, tt); c.Eq("flags", t->Flags, fl);
            c.Eq("image size", (long long)t->ImageDataSize, (long long)psize);
            c.Bytes("image data", t->ImageData, p, std::min((size_t)t->ImageDataSize, psize));
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Array: {
            auto a = soh ? std::static_pointer_cast<SOH::Array>(soh) : nullptr;
            if (a && a->ArrayType == SOH::ArrayResourceType::Vertex) {
                const void* p = host_bridge_data(cname, &psize, &ptype);
                if (!p) { bridgeOk = false; break; }
                c.Eq("array vertex count", (long long)a->Vertices.size(), (long long)(psize / sizeof(Vtx)));
                c.Bytes("array vertices", a->Vertices.data(), p, std::min(a->Vertices.size() * sizeof(Vtx), psize));
            } else if (a) {
                // What the game sees: SoH's ResourceMgr_LoadArrayByNameAsVec3s (s16 triples, malloc'd copy).
                Vec3s* p = (Vec3s*)ResourceMgr_LoadArrayByNameAsVec3s(cname);
                if (!p) { bridgeOk = false; break; }
                const size_t n = a->Scalars.size() / 3;
                for (size_t i = 0; i < n; ++i) {
                    if (!c.Eq("Vec3s x", (s16)a->Scalars[i * 3].s16, p[i].x) || !c.Eq("Vec3s y", (s16)a->Scalars[i * 3 + 1].s16, p[i].y) ||
                        !c.Eq("Vec3s z", (s16)a->Scalars[i * 3 + 2].s16, p[i].z)) break;
                }
                free(p);
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_PlayerAnimation: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto a = std::static_pointer_cast<SOH::PlayerAnimation>(soh);
            c.Eq("rotation count", (long long)a->limbRotData.size(), (long long)(psize / 2));
            c.Bytes("rotation data", a->limbRotData.data(), p, std::min(a->limbRotData.size() * 2, psize));
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Animation: {
            const SOH::AnimationData* p = (const SOH::AnimationData*)host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto a = std::static_pointer_cast<SOH::Animation>(soh);
            const SOH::AnimationData& s = a->animationData;
            if (a->type == SOH::AnimationType::Normal) {
                c.Eq("frameCount", s.animationHeader.common.frameCount, p->animationHeader.common.frameCount);
                c.Eq("staticIndexMax", s.animationHeader.staticIndexMax, p->animationHeader.staticIndexMax);
                c.Bytes("frameData", s.animationHeader.frameData, p->animationHeader.frameData, a->rotationValues.size() * 2);
                c.Bytes("jointIndices", s.animationHeader.jointIndices, p->animationHeader.jointIndices, a->rotationIndices.size() * sizeof(JointIndex));
            } else if (a->type == SOH::AnimationType::Link) {
                c.Eq("link frameCount", s.linkAnimationHeader.common.frameCount, p->linkAnimationHeader.common.frameCount);
                c.Str("link segment", s.linkAnimationHeader.segment, p->linkAnimationHeader.segment);
            } else if (a->type == SOH::AnimationType::Curve) {
                const SOH::TransformUpdateIndex& x = s.transformUpdateIndex;
                const SOH::TransformUpdateIndex& y = p->transformUpdateIndex;
                // unk_0C/unk_0E: SoH's factory never sets them (uninitialized); the game never reads them.
                c.Bytes("curve refIndex", x.refIndex, y.refIndex, a->refIndexArr.size());
                for (size_t i = 0; i < a->transformDataArr.size(); ++i) {
                    c.Eq("curve td unk_00", x.transformData[i].unk_00, y.transformData[i].unk_00);
                    c.Eq("curve td unk_02", x.transformData[i].unk_02, y.transformData[i].unk_02);
                    c.Eq("curve td unk_04", x.transformData[i].unk_04, y.transformData[i].unk_04);
                    c.Eq("curve td unk_06", x.transformData[i].unk_06, y.transformData[i].unk_06);
                    c.EqF("curve td unk_08", x.transformData[i].unk_08, y.transformData[i].unk_08);
                }
                c.Bytes("curve copyValues", x.copyValues, y.copyValues, a->copyValuesArr.size() * 2);
            } else {
                c.Diff("animation type", "SoH type %d not compared", (int)a->type);
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_SkeletonLimb: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto l = std::static_pointer_cast<SOH::SkeletonLimb>(soh);
            CompareLimb(c, l->limbType, &l->limbData, p);
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Skeleton: {
            const SOH::SkeletonData* p = (const SOH::SkeletonData*)host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto s = std::static_pointer_cast<SOH::Skeleton>(soh);
            const SOH::SkeletonData& d = s->skeletonData;
            if (s->type == SOH::SkeletonType::Curve) {
                c.Eq("curve limbCount", d.skelCurveLimbList.limbCount, p->skelCurveLimbList.limbCount);
                for (unsigned i = 0; i < d.skelCurveLimbList.limbCount && i < p->skelCurveLimbList.limbCount; ++i)
                    CompareLimb(c, SOH::LimbType::Curve, d.skelCurveLimbList.limbs[i], p->skelCurveLimbList.limbs[i]);
            } else {
                c.Eq("limbCount", d.skeletonHeader.limbCount, p->skeletonHeader.limbCount);
                if (s->type == SOH::SkeletonType::Flex)
                    c.Eq("dListCount", d.flexSkeletonHeader.dListCount, p->flexSkeletonHeader.dListCount);
                for (int i = 0; i < s->limbTableCount; ++i)
                    CompareLimb(c, s->limbType, d.skeletonHeader.segment[i], p->skeletonHeader.segment[i]);
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_CollisionHeader: {
            const CollisionHeader* p = host_bridge_col(cname);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto h = std::static_pointer_cast<SOH::CollisionHeader>(soh);
            const CollisionHeader* s = (const CollisionHeader*)&h->collisionHeaderData;
            c.Bytes("minBounds", &s->minBounds, &p->minBounds, sizeof(Vec3s));
            c.Bytes("maxBounds", &s->maxBounds, &p->maxBounds, sizeof(Vec3s));
            c.Eq("numVertices", s->numVertices, p->numVertices);
            c.Bytes("vtxList", s->vtxList, p->vtxList, std::min(s->numVertices, p->numVertices) * sizeof(Vec3s));
            c.Eq("numPolygons", s->numPolygons, p->numPolygons);
            for (unsigned i = 0; i < std::min(s->numPolygons, p->numPolygons); ++i) {
                const CollisionPoly& x = s->polyList[i]; const CollisionPoly& y = p->polyList[i];
                c.Eq("poly type", x.type, y.type);
                c.Bytes("poly vtxData", x.vtxData, y.vtxData, 6);
                c.Bytes("poly normal", &x.normal, &y.normal, sizeof(Vec3s));
                c.Eq("poly dist", x.dist, y.dist);
            }
            c.Bytes("surfaceTypeList", s->surfaceTypeList, p->surfaceTypeList, h->surfaceTypesCount * sizeof(SurfaceType));
            c.Eq("cameraDataListLen", (long long)s->cameraDataListLen, (long long)p->cameraDataListLen);
            for (size_t i = 0; i < std::min(s->cameraDataListLen, p->cameraDataListLen); ++i) {
                const CamData& x = s->cameraDataList[i]; const CamData& y = p->cameraDataList[i];
                c.Eq("cam setting", x.cameraSType, y.cameraSType);
                c.Eq("cam numCameras", x.numCameras, y.numCameras);
                if (x.camPosData && y.camPosData && x.numCameras > 0 && x.numCameras == y.numCameras)
                    c.Bytes("cam positions", x.camPosData, y.camPosData, x.numCameras * sizeof(Vec3s));
                else c.Eq("cam positions null", x.camPosData == nullptr, y.camPosData == nullptr);
            }
            c.Eq("numWaterBoxes", s->numWaterBoxes, p->numWaterBoxes);
            for (unsigned i = 0; i < std::min(s->numWaterBoxes, p->numWaterBoxes); ++i) {
                const WaterBox& x = s->waterBoxes[i]; const WaterBox& y = p->waterBoxes[i];
                c.Eq("water xMin", x.xMin, y.xMin); c.Eq("water ySurface", x.ySurface, y.ySurface);
                c.Eq("water zMin", x.zMin, y.zMin); c.Eq("water xLength", x.xLength, y.xLength);
                c.Eq("water zLength", x.zLength, y.zLength); c.Eq("water properties", x.properties, y.properties);
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Cutscene: {
            uint32_t* p = (uint32_t*)host_bridge_cs(cname);
            if (!p) { bridgeOk = false; break; }
            if (getenv("CONVTEST_CORRUPT") && name.find(getenv("CONVTEST_CORRUPT")) != std::string::npos) p[5] ^= 0x01000000; // self-check
            if (!soh) break;
            auto cs = std::static_pointer_cast<SOH::Cutscene>(soh);
            // SoH's words are host-order (this PC: little-endian); the bridge always builds the
            // big-endian layout. Expected PS3 bytes per word kind, from the SoH bytes m[0..3]:
            // W (plain u32): reversed; BBBB: as is; BBH: m2<->m3; HBB: m0<->m1; HH: m0<->m1, m2<->m3.
            const std::vector<unsigned char>& kinds = gCsKindsByPath[name];
            for (size_t i = 0; i < cs->commands.size(); ++i) {
                const size_t w = i + 1; // word 0 of the stream (numEntries) is not stored
                const unsigned char k = w < kinds.size() ? kinds[w] : 0;
                unsigned char m[4], e[4], g[4];
                std::memcpy(m, &cs->commands[i], 4);
                switch (k) {
                    case 1: std::memcpy(e, m, 4); break;
                    case 2: e[0] = m[0]; e[1] = m[1]; e[2] = m[3]; e[3] = m[2]; break;
                    case 3: e[0] = m[1]; e[1] = m[0]; e[2] = m[2]; e[3] = m[3]; break;
                    case 4: e[0] = m[1]; e[1] = m[0]; e[2] = m[3]; e[3] = m[2]; break;
                    default: e[0] = m[3]; e[1] = m[2]; e[2] = m[1]; e[3] = m[0]; break;
                }
                // Bridge: halfword/byte words are byte copies (same bytes on every host);
                // plain u32 words are numbers -> big-endian bytes on the PS3.
                const uint32_t v = p[i];
                if (k == 0) { g[0] = v >> 24; g[1] = v >> 16; g[2] = v >> 8; g[3] = v; }
                else std::memcpy(g, &v, 4);
                if (std::memcmp(e, g, 4) != 0) {
                    static const char* kn[] = { "W", "BBBB", "BBH", "HBB", "HH" };
                    // the command this word belongs to: walk back to the last word read right after a W count
                    c.Diff("command words (PS3 byte layout)", "word %zu of %zu (%s): expected %02x%02x%02x%02x ps3 %02x%02x%02x%02x | words %zu..: %08x %08x %08x", i,
                           cs->commands.size(), kn[k], e[0], e[1], e[2], e[3], g[0], g[1], g[2], g[3], i >= 2 ? i - 2 : 0,
                           cs->commands[i >= 2 ? i - 2 : 0], cs->commands[i >= 1 ? i - 1 : 0], cs->commands[i]);
                    break;
                }
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Path: {
            // The bridge has no stand-alone Path decoder (raw bytes); the scene loader's
            // pathways command (0x0D) decodes path files itself -> compared with scenes.
            ++st.skipped;
            return;
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto path = std::static_pointer_cast<SOH::Path>(soh);
            c.Eq("path list size", (long long)(path->pathData.size() * sizeof(SOH::PathData)), (long long)psize);
            const SOH::PathData* q = (const SOH::PathData*)p;
            for (size_t i = 0; i < path->pathData.size() && (i + 1) * sizeof(SOH::PathData) <= psize; ++i) {
                c.Eq("path count", path->pathData[i].count, q[i].count);
                if (path->pathData[i].count == q[i].count)
                    c.Bytes("path points", path->pathData[i].points, q[i].points, q[i].count * sizeof(Vec3s));
            }
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Background: {
            const void* p = host_bridge_data(cname, &psize, &ptype);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto b = std::static_pointer_cast<SOH::Background>(soh);
            c.Eq("jpeg size", (long long)b->Data.size(), (long long)psize);
            c.Bytes("jpeg bytes", b->Data.data(), p, std::min(b->Data.size(), psize));
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_AudioSample: {
            SoundFontSample* p = host_bridge_sample(cname);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            CompareSample(c, (const SoundFontSample*)soh->GetRawPointer(), p);
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_AudioSoundFont: {
            SoundFont* p = host_bridge_font(cname);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            CompareFont(c, (const SoundFont*)soh->GetRawPointer(), p);
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_AudioSequence: {
            SequenceData* p = host_bridge_seq(cname);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            const SequenceData* s = (const SequenceData*)soh->GetRawPointer();
            c.Eq("seqDataSize", s->seqDataSize, p->seqDataSize);
            c.Eq("seqNumber", s->seqNumber, p->seqNumber);
            c.Eq("medium", s->medium, p->medium);
            c.Eq("cachePolicy", s->cachePolicy, p->cachePolicy);
            c.Eq("numFonts", s->numFonts, p->numFonts);
            c.Bytes("fonts", s->fonts, p->fonts, 16);
            if (s->seqDataSize == p->seqDataSize) c.Bytes("seqData", s->seqData, p->seqData, s->seqDataSize);
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Room: {
            const SvScene* p = host_bridge_scene(cname);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            CompareScene(c, std::static_pointer_cast<SOH::Scene>(soh).get(), p, 0);
            break;
        }
        case (uint32_t)SOH::ResourceType::SOH_Text: {
            // Message tables as OTRMessage_Init builds them (bridge) vs SoH's OTRMessage_LoadTable.
            // Japanese text is 16-bit: the bridge stores the PS3's big-endian order, SoH this PC's order.
            const bool wide = name.find("jpn_") != std::string::npos;
            const bool nes = name.find("nes_message") != std::string::npos;
            const MessageTableEntry* p = host_bridge_messages(cname, wide, nes);
            if (!p) { bridgeOk = false; break; }
            if (!soh) break;
            auto t = std::static_pointer_cast<SOH::Text>(soh);
            for (size_t i = 0; i < t->messages.size(); ++i) {
                const auto& m = t->messages[i];
                if (!c.Eq("message textId", (unsigned)m.id, (unsigned)p[i].textId)) break;
                c.Eq("message typePos", (unsigned)((m.textboxType << 4) | m.textboxYPos), (unsigned)p[i].typePos);
                if (!c.Eq("message size", (long long)m.msg.size(), (long long)p[i].msgSize)) continue;
                const unsigned char* x = (const unsigned char*)m.msg.data();
                const unsigned char* y = (const unsigned char*)p[i].segment;
                for (size_t b = 0; b < m.msg.size(); ++b) {
                    // wide text: each 16-bit unit swapped (a trailing odd byte stays as is)
                    const unsigned char want = (wide && (b ^ 1) < m.msg.size()) ? x[b ^ 1] : x[b];
                    if (want != y[b]) {
                        c.Diff("message bytes", "message id %04x: first difference at byte %zu of %zu", (unsigned)m.id, b, m.msg.size());
                        break;
                    }
                }
            }
            c.Eq("table terminator 0xFFFF", (unsigned)p[t->messages.size()].textId, 0xFFFFu);
            break;
        }
        default:
            ++st.skipped;
            return;
    }
    if (!bridgeOk) { ++st.bridgeFail; c.Diff("PS3 bridge", "bridge returned nothing"); }
    for (const std::string& k : c.kinds) ++gKinds[k];
    if (c.kinds.empty()) ++st.same; else ++st.differ;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: convtest <extracted o2r dir> <entry list> [report]\n"); return 2; }
    gSohRoot = argv[1];
    if (argc > 3) gOut = fopen(argv[3], "w");
    std::ifstream list(argv[2]);
    std::string name;
    std::vector<std::string> names;
    while (std::getline(list, name)) if (!name.empty()) names.push_back(name);
    const char* only = getenv("CONVTEST_ONLY");
    unsigned done = 0;
    for (const std::string& n : names) {
        if (only && n.find(only) == std::string::npos) continue;
        if (getenv("CONVTEST_NAMES")) { fprintf(stderr, "> %s\n", n.c_str()); fflush(stderr); }
        CompareOne(n);
        if (++done % 2000 == 0) fprintf(stderr, "  %u/%zu\n", done, names.size());
    }
    fprintf(gOut, "Converter test: Ship of Harkinian factories vs PS3 resource bridge (x86 build)\n\n");
    fprintf(gOut, "%-16s %7s %7s %7s %8s %9s %7s\n", "type", "total", "same", "differ", "sohFail", "ps3Fail", "skip");
    for (auto& [t, s] : gStats)
        fprintf(gOut, "%-16s %7u %7u %7u %8u %9u %7u\n", t.c_str(), s.total, s.same, s.differ, s.sohFail, s.bridgeFail, s.skipped);
    fprintf(gOut, "\nDifferences (resources affected, first examples):\n");
    for (auto& [k, n] : gKinds) {
        fprintf(gOut, "\n%s  (%u resources)\n", k.c_str(), n);
        for (const std::string& e : gExamples[k]) fprintf(gOut, "    %s\n", e.c_str());
    }
    if (gOut != stdout) fclose(gOut);
    return 0;
}
