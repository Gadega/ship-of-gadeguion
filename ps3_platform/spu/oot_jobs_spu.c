/* SPU job worker (one program, several SPU threads).
 *
 * The PPU (ps3_platform/source/ps3_spu_jobs.c) writes a batch header to main memory
 * and sends its address to every worker through signal register 1. Each worker takes
 * jobs one at a time with an atomic increment on the header's "next" counter (so a
 * job never runs twice and fast workers take more jobs), runs them, and when it finds
 * no job left it increments "exited". The worker that brings "exited" to the number of
 * workers sends the PPU a user event: at that point every job is finished and every
 * worker is idle again, so the PPU can reuse the header. Address 0 ends the thread.
 *
 * Jobs are 32-byte records (OotSpuJob, same layout as the PPU side). Data is moved in
 * chunks of CHUNK bytes, so a job's size has no upper limit. */

#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#include <stdint.h>
#include <string.h>
#include <sys/spu_atomic.h>
#include <sys/spu_event.h>
#include <sys/spu_thread.h>

#define SPU_PORT 13
#define TAG_IN 1
#define TAG_OUT 2
#define CHUNK 16384

/* Keep in step with ps3_spu_jobs.c. */
typedef struct {
    uint32_t type;
    uint32_t size; /* bytes, multiple of 16 */
    uint32_t arg0;
    uint32_t arg1;
    uint64_t in;   /* main-memory addresses, 16-byte aligned */
    uint64_t out;
} __attribute__((aligned(16))) OotSpuJob;

enum { OOT_SPU_JOB_TEST = 1 };

/* Batch header: four 128-byte lines so the atomics of different counters never
 * share a reservation line. Line 0: count + job table; 1: next; 2: exited. */
#define LINE_INFO 0
#define LINE_NEXT 128
#define LINE_EXITED 256

static uint32_t sAtomic[32] __attribute__((aligned(128)));
static uint32_t sInfo[32] __attribute__((aligned(128)));
static OotSpuJob sJob __attribute__((aligned(16)));
static uint8_t sBufIn[CHUNK] __attribute__((aligned(128)));
static uint8_t sBufOut[CHUNK] __attribute__((aligned(128)));

static void dma_wait(uint32_t tag) {
    mfc_write_tag_mask(1 << tag);
    mfc_read_tag_status_all();
}

/* Large transfers: the MFC moves at most 16 KB per command. */
static void get_block(void* ls, uint64_t ea, uint32_t size, uint32_t tag) {
    uint8_t* p = (uint8_t*)ls;
    while (size > 0) {
        const uint32_t n = size > 16384 ? 16384 : size;
        mfc_get(p, ea, n, tag, 0, 0);
        p += n; ea += n; size -= n;
    }
}
static void put_block(const void* ls, uint64_t ea, uint32_t size, uint32_t tag) {
    const uint8_t* p = (const uint8_t*)ls;
    while (size > 0) {
        const uint32_t n = size > 16384 ? 16384 : size;
        mfc_put((volatile void*)p, ea, n, tag, 0, 0);
        p += n; ea += n; size -= n;
    }
}

/* Self-test / benchmark: out[i] = in[i] * arg0 + arg1 (u32), 4 lanes at a time. */
static void RunTest(const OotSpuJob* job) {
    uint32_t done = 0;
    const vec_uint4 mul = spu_splats(job->arg0);
    const vec_uint4 add = spu_splats(job->arg1);
    while (done < job->size) {
        const uint32_t n = job->size - done > CHUNK ? CHUNK : job->size - done;
        uint32_t i;
        get_block(sBufIn, job->in + done, n, TAG_IN);
        dma_wait(TAG_IN);
        dma_wait(TAG_OUT); /* the previous chunk's put must be out of sBufOut */
        for (i = 0; i < n / 16; i++) {
            const vec_uint4 v = ((const vec_uint4*)sBufIn)[i];
            /* 32x32 low multiply from the 16-bit multiplies the SPU has */
            const vec_uint4 lo = spu_mulo((vec_ushort8)v, (vec_ushort8)mul);
            const vec_uint4 hi1 = spu_mulo((vec_ushort8)spu_rlmask(v, -16), (vec_ushort8)mul);
            const vec_uint4 hi2 = spu_mulo((vec_ushort8)v, (vec_ushort8)spu_rlmask(mul, -16));
            ((vec_uint4*)sBufOut)[i] = spu_add(spu_add(lo, spu_sl(spu_add(hi1, hi2), 16)), add);
        }
        put_block(sBufOut, job->out + done, n, TAG_OUT);
        done += n;
    }
    dma_wait(TAG_OUT);
}

static void Run(const OotSpuJob* job) {
    switch (job->type) {
        case OOT_SPU_JOB_TEST: RunTest(job); break;
        default: break; /* unknown types are skipped (the PPU checks results) */
    }
}

int main(uint64_t arg1, uint64_t arg2, uint64_t arg3, uint64_t arg4) {
    const uint32_t workers = (uint32_t)arg1;
    (void)arg2; (void)arg3; (void)arg4;
    for (;;) {
        const uint32_t ea = spu_read_signal1();
        uint32_t count;
        uint64_t table;
        if (ea == 0) break;
        mfc_get(sInfo, ea + LINE_INFO, 128, TAG_IN, 0, 0);
        dma_wait(TAG_IN);
        count = sInfo[0];
        table = ((uint64_t)sInfo[2] << 32) | sInfo[3];
        for (;;) {
            const uint32_t index = spu_atomic_incr32(sAtomic, ea + LINE_NEXT); /* returns the old value */
            if (index >= count) break;
            mfc_get(&sJob, table + (uint64_t)index * sizeof(OotSpuJob), sizeof(OotSpuJob), TAG_IN, 0, 0);
            dma_wait(TAG_IN);
            Run(&sJob);
        }
        mfc_sync(TAG_OUT); /* all results visible before we report */
        if (spu_atomic_incr32(sAtomic, ea + LINE_EXITED) + 1 == workers) spu_thread_send_event(SPU_PORT, count & 0xFFFFFF, 0);
    }
    spu_thread_exit(0);
    return 0;
}
