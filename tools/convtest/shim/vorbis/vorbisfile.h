#pragma once
/* PC converter-test stand-in: custom OGG samples are not part of oot.o2r. */
#include <stddef.h>
#include <stdint.h>
#include "ogg/ogg.h"
typedef struct { int channels; long rate; } vorbis_info;
typedef struct { int dummy; } OggVorbis_File;
typedef struct {
    size_t (*read_func)(void*, size_t, size_t, void*);
    int (*seek_func)(void*, int64_t, int);
    int (*close_func)(void*);
    long (*tell_func)(void*);
} ov_callbacks;
static inline int ov_open_callbacks(void*, OggVorbis_File*, const char*, long, ov_callbacks) { return -1; }
static inline vorbis_info* ov_info(OggVorbis_File*, int) { return 0; }
static inline int64_t ov_pcm_total(OggVorbis_File*, int) { return 0; }
static inline long ov_read(OggVorbis_File*, char*, int, int, int, int, int*) { return 0; }
static inline int ov_clear(OggVorbis_File*) { return 0; }
