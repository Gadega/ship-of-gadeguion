# Shared PC (x86-64) flags for the converter test.
R=$HOME/oot-ps3-port-v46; U=$R/upstream/shipwright
CVARS=(RANDOMIZER_ENHANCEMENT=gRandoEnhancements RANDOMIZER_SETTING=gRandoSettings COSMETIC=gCosmetics AUDIO=gAudioEditor CHEAT=gCheats ENHANCEMENT=gEnhancements SETTING=gSettings WINDOW=gOpenWindows TRACKER=gTrackers DEVELOPER_TOOLS=gDeveloperTools GENERAL=gGeneral REMOTE=gRemote GAMEPLAY_STATS=gGameplayStats TIME_DISPLAY=gTimeDisplay)
COMMON=(-O1 -g -w -fpermissive -DF3DEX_GBI_2 -DGBI_UCODE=F3DEX_GBI_2 -DCONTROLLERBUTTONS_T=uint32_t -DLOG_LEVEL_GAME_PRINTS=6)
for c in "${CVARS[@]}"; do COMMON+=("-DCVAR_PREFIX_${c%%=*}=\"${c#*=}\""); done
INC=(-I$U/soh -I$U/soh/include -I$U/soh/src -I$U/soh/soh -I$U/soh/assets -I$U/libultraship/include -I$U/libultraship/src -I$U/libultraship/include/libultraship)
