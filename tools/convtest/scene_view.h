// Neutral view of a decoded scene/room for the PC converter test (filled by host_bridge.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
struct SvCmd {
    uint32_t id;
    uint8_t raw[8];
    const ActorEntry* actors; size_t nActors;
    const EntranceEntry* entrances; size_t nEntrances;
    const s16* shorts; size_t nShorts;
    const LightInfo* lights; size_t nLights;
    const TransitionActorEntry* transitions; size_t nTransitions;
    const EnvLightSettings* lightSettings; size_t nLightSettings;
    const RomFile* rooms; size_t nRooms;
    const char* const* names; size_t nNames;
    const Path* paths; size_t nPaths;
    const char* file;
    const MeshHeader* mesh;
};
struct SvScene {
    const char* name;
    size_t nCmds; const SvCmd* cmds;
    size_t nAlternates; const SvScene* const* alternates; // NULL entries = no header for that layer
};
extern "C" const SvScene* host_bridge_scene(const char* name);
