/* PC converter test: game globals and settings the SoH factories reference. */
#include <stdint.h>
#include <string.h>
char gSaveContext[0x2000];
void* gPlayState;
uint32_t gEquipMasks[4] = { 0x000F, 0x00F0, 0x0F00, 0xF000 };
uint8_t gEquipShifts[4] = { 0, 4, 8, 12 };
int32_t CVarGetInteger(const char* name, int32_t def) { (void)name; return def; }
