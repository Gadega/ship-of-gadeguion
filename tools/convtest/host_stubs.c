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
/* Mod folder scan (ps3_early_entry.c's oot_ps3_list_files): plain files, sorted by name. */
#include <dirent.h>
#include <sys/stat.h>
static int CmpName(const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); }
int oot_ps3_list_files(const char* folder, char (*names)[128], int maxNames) {
    DIR* d = opendir(folder);
    struct dirent* e;
    int count = 0;
    if (!d) return 0;
    while (count < maxNames && (e = readdir(d)) != NULL) {
        char path[400];
        struct stat st;
        if (e->d_name[0] == '.' || strlen(e->d_name) > 127) continue;
        snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
        if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) continue;
        strcpy(names[count++], e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)count, 128, CmpName);
    return count;
}
