// PC converter test, SoH side: runs Ship of Harkinian's own binary resource
// factories (soh/resource/importer + LUS fast/resource/factory) on files
// extracted from oot.o2r. Provides the few ResourceManager/ArchiveManager/
// Context members the factories call, backed by an in-memory cache.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ship/Context.h"
#include "ship/resource/ResourceManager.h"
#include "ship/resource/archive/ArchiveManager.h"
#include "ship/resource/File.h"
#include "ship/resource/Resource.h"
#include "ship/utils/binarytools/MemoryStream.h"
#include "ship/utils/binarytools/BinaryReader.h"
#include "fast/resource/ResourceType.h"
#include "fast/resource/factory/DisplayListFactory.h"
#include "fast/resource/factory/TextureFactory.h"
#include "fast/resource/factory/VertexFactory.h"
#include "fast/resource/factory/MatrixFactory.h"
#include "soh/resource/type/SohResourceType.h"
#include "soh/resource/importer/AnimationFactory.h"
#include "soh/resource/importer/ArrayFactory.h"
#include "soh/resource/importer/AudioSampleFactory.h"
#include "soh/resource/importer/AudioSequenceFactory.h"
#include "soh/resource/importer/AudioSoundFontFactory.h"
#include "soh/resource/importer/BackgroundFactory.h"
#include "soh/resource/importer/CollisionHeaderFactory.h"
#include "soh/resource/importer/CutsceneFactory.h"
#include "soh/resource/importer/PathFactory.h"
#include "soh/resource/importer/PlayerAnimationFactory.h"
#include "soh/resource/importer/SceneFactory.h"
#include "soh/resource/importer/SkeletonFactory.h"
#include "soh/resource/importer/SkeletonLimbFactory.h"
#include "soh/resource/importer/TextFactory.h"

std::string gSohRoot; // directory holding the extracted archive
int gSohMissing = 0;

namespace {
struct Key {
    uint32_t type;
    int32_t version;
    bool operator<(const Key& o) const { return type != o.type ? type < o.type : version < o.version; }
};
std::map<Key, std::shared_ptr<Ship::ResourceFactory>>& Factories() {
    static std::map<Key, std::shared_ptr<Ship::ResourceFactory>> f;
    if (f.empty()) {
        using RT = SOH::ResourceType;
        auto add = [&](uint32_t t, int v, std::shared_ptr<Ship::ResourceFactory> fac) { f[{ t, v }] = fac; };
        add((uint32_t)Fast::ResourceType::Texture, 0, std::make_shared<Fast::ResourceFactoryBinaryTextureV0>());
        add((uint32_t)Fast::ResourceType::Texture, 1, std::make_shared<Fast::ResourceFactoryBinaryTextureV1>());
        add((uint32_t)Fast::ResourceType::Vertex, 0, std::make_shared<Fast::ResourceFactoryBinaryVertexV0>());
        add((uint32_t)Fast::ResourceType::DisplayList, 0, std::make_shared<Fast::ResourceFactoryBinaryDisplayListV0>());
        add((uint32_t)Fast::ResourceType::Matrix, 0, std::make_shared<Fast::ResourceFactoryBinaryMatrixV0>());
        add((uint32_t)RT::SOH_Array, 0, std::make_shared<SOH::ResourceFactoryBinaryArrayV0>());
        add((uint32_t)RT::SOH_Animation, 0, std::make_shared<SOH::ResourceFactoryBinaryAnimationV0>());
        add((uint32_t)RT::SOH_PlayerAnimation, 0, std::make_shared<SOH::ResourceFactoryBinaryPlayerAnimationV0>());
        add((uint32_t)RT::SOH_Room, 0, std::make_shared<SOH::ResourceFactoryBinarySceneV0>());
        add((uint32_t)RT::SOH_CollisionHeader, 0, std::make_shared<SOH::ResourceFactoryBinaryCollisionHeaderV0>());
        add((uint32_t)RT::SOH_Skeleton, 0, std::make_shared<SOH::ResourceFactoryBinarySkeletonV0>());
        add((uint32_t)RT::SOH_SkeletonLimb, 0, std::make_shared<SOH::ResourceFactoryBinarySkeletonLimbV0>());
        add((uint32_t)RT::SOH_Path, 0, std::make_shared<SOH::ResourceFactoryBinaryPathV0>());
        add((uint32_t)RT::SOH_Cutscene, 0, std::make_shared<SOH::ResourceFactoryBinaryCutsceneV0>());
        add((uint32_t)RT::SOH_Text, 0, std::make_shared<SOH::ResourceFactoryBinaryTextV0>());
        add((uint32_t)RT::SOH_AudioSample, 2, std::make_shared<SOH::ResourceFactoryBinaryAudioSampleV2>());
        add((uint32_t)RT::SOH_AudioSoundFont, 2, std::make_shared<SOH::ResourceFactoryBinaryAudioSoundFontV2>());
        add((uint32_t)RT::SOH_AudioSequence, 2, std::make_shared<SOH::ResourceFactoryBinaryAudioSequenceV2>());
        add((uint32_t)RT::SOH_Background, 0, std::make_shared<SOH::ResourceFactoryBinaryBackgroundV0>());
    }
    return f;
}
std::map<std::string, std::shared_ptr<Ship::IResource>>& Cache() {
    static std::map<std::string, std::shared_ptr<Ship::IResource>> c;
    return c;
}
std::map<std::string, uint32_t>& Types() {
    static std::map<std::string, uint32_t> t;
    return t;
}
std::string Clean(const std::string& p) {
    static const std::string otr = "__OTR__";
    return p.compare(0, otr.size(), otr) == 0 ? p.substr(otr.size()) : p;
}
std::shared_ptr<Ship::File> ReadDisk(const std::string& path) {
    std::ifstream in(gSohRoot + "/" + path, std::ios::binary);
    if (!in) return nullptr;
    auto file = std::make_shared<Ship::File>();
    file->Buffer = std::make_shared<std::vector<char>>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    file->IsLoaded = true;
    return file;
}
alignas(64) unsigned char sCtxStorage[64];
alignas(64) unsigned char sRmStorage[64];
alignas(64) unsigned char sAmStorage[64];
} // namespace

// Header parse identical to LUS ResourceLoader::ReadResourceInitDataBinary.
std::shared_ptr<Ship::IResource> SohLoad(const std::string& rawPath, uint32_t* typeOut = nullptr) {
    const std::string path = Clean(rawPath);
    auto it = Cache().find(path);
    if (it != Cache().end()) {
        if (typeOut) *typeOut = Types()[path];
        return it->second;
    }
    Cache()[path] = nullptr; // recursion guard
    auto file = ReadDisk(path);
    if (!file || file->Buffer->size() < 64) { ++gSohMissing; return nullptr; }
    auto initData = std::make_shared<Ship::ResourceInitData>();
    initData->Path = path;
    initData->Format = RESOURCE_FORMAT_BINARY;
    auto hs = std::make_shared<Ship::MemoryStream>(file->Buffer);
    Ship::BinaryReader hr(hs);
    initData->ByteOrder = (Ship::Endianness)hr.ReadInt8();
    hr.SetEndianness(initData->ByteOrder);
    initData->IsCustom = (bool)hr.ReadInt8();
    hr.ReadInt8(); hr.ReadInt8();
    initData->Type = hr.ReadUInt32();
    initData->ResourceVersion = hr.ReadUInt32();
    initData->Id = hr.ReadUInt64();
    if (typeOut) *typeOut = initData->Type;
    Types()[path] = initData->Type;
    auto f = Factories().find({ initData->Type, initData->ResourceVersion });
    if (f == Factories().end()) return nullptr;
    file->BufferOffset = 64;
    auto stream = std::make_shared<Ship::MemoryStream>(file->Buffer, file->BufferOffset);
    auto reader = std::make_shared<Ship::BinaryReader>(stream);
    reader->SetEndianness(initData->ByteOrder);
    file->Reader = reader;
    std::shared_ptr<Ship::IResource> res;
    try {
        res = f->second->ReadResource(file, initData);
    } catch (...) {
        res = nullptr;
    }
    Cache()[path] = res;
    return res;
}

namespace Ship {
Context* Context::GetRawInstance() { return reinterpret_cast<Context*>(sCtxStorage); }
std::shared_ptr<ResourceManager> Context::GetResourceManager() const {
    return std::shared_ptr<ResourceManager>(reinterpret_cast<ResourceManager*>(sRmStorage), [](ResourceManager*) {});
}
std::shared_ptr<IResource> ResourceManager::LoadResourceProcess(const std::string& filePath, bool, std::shared_ptr<ResourceInitData>) {
    return SohLoad(filePath);
}
std::shared_ptr<IResource> ResourceManager::LoadResource(const std::string& filePath, bool, std::shared_ptr<ResourceInitData>) {
    return SohLoad(filePath);
}
bool ResourceManager::IsAltAssetsEnabled() { return false; }
std::shared_ptr<ArchiveManager> ResourceManager::GetArchiveManager() {
    return std::shared_ptr<ArchiveManager>(reinterpret_cast<ArchiveManager*>(sAmStorage), [](ArchiveManager*) {});
}
std::shared_ptr<File> ArchiveManager::LoadFile(const std::string& filePath) { return ReadDisk(Clean(filePath)); }
} // namespace Ship
