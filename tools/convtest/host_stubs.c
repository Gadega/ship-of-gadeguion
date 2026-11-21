/* PC converter test: PS3 runtime functions the resource bridge calls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
static int sVerbose = -1;
void oot_ps3_early_trace(const char* message) {
    if (sVerbose < 0) sVerbose = getenv("CONVTEST_TRACE") != NULL;
    if (sVerbose && message) fprintf(stderr, "bridge: %s\n", message);
}
unsigned long long oot_ps3_microseconds_now(void) {
    struct timeval tv; gettimeofday(&tv, 0);
    return (unsigned long long)tv.tv_sec * 1000000ULL + (unsigned long long)tv.tv_usec;
}
void oot_ps3_bridge_lock(void) {}
void oot_ps3_bridge_unlock(void) {}
const unsigned char* oot_ps3_archive_ram(const char* path, unsigned long long* size) { (void)path; (void)size; return NULL; }
int oot_ps3_archive_preload(const char* path, unsigned long long size) { (void)path; (void)size; return 0; }
char* _message_0xFFFC_nes;
