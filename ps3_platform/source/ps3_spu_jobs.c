/* SPU job system (PPU side). Starts OOT_SPU_WORKERS SPU threads running
 * ps3_platform/spu/oot_jobs_spu.c and hands them batches of 32-byte jobs. The SPUs
 * pull jobs from a shared atomic counter, so the work balances itself; the PPU thread
 * that submits a batch sleeps on an event queue until the last worker is done.
 *
 * One batch runs at a time (callers from different PPU threads wait their turn).
 * USRDIR/spu_jobs_off: no SPU workers; oot_ps3_spu_jobs_run() returns 0 and callers
 * do the work on the PPU. PS3 system headers only. */

#include <stdint.h>
#include <stdio.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event_queue.h>
#include <sys/spu.h>
#include <unistd.h>

#include "oot-jobs-spu-bin.h" /* generated: oot_jobs_spu_bin[] (SPU ELF) */
#include "ps3_spu_jobs.h"

void oot_ps3_early_trace(const char* message);
unsigned long long oot_ps3_microseconds_now(void);
void oot_ps3_lock_backoff(unsigned int* spins);

#define OOT_SPU_JOBS_PORT 13
#define OOT_SPU_JOBS_TIMEOUT_US 2000000ULL

/* Batch header: line 0 count + job table address, line 1 "next", line 2 "exited". */
typedef struct {
    uint32_t count;
    uint32_t pad0;
    uint32_t tableHi, tableLo;
    uint8_t padInfo[112];
    volatile uint32_t next;
    uint8_t padNext[124];
    volatile uint32_t exited;
    uint8_t padExited[124];
} __attribute__((aligned(128))) OotSpuBatch;

static OotSpuBatch sBatch;
static sysSpuImage sImage;
static sys_spu_thread_t sThreads[OOT_SPU_WORKERS];
static sys_spu_group_t sGroup;
static sys_event_queue_t sQueue;
static int sWorkers;
static volatile unsigned int sLock;
static unsigned long long sRunUs, sMaxRunUs;
static unsigned int sRuns, sJobs;

static int Fail(const char* step, int ret) {
    char line[128];
    snprintf(line, sizeof(line), "trace: SPU jobs %s failed (0x%08x); work stays on the PPU", step, (unsigned)ret);
    oot_ps3_early_trace(line);
    sWorkers = 0;
    return 0;
}

int oot_ps3_spu_jobs_workers(void) { return sWorkers; }

static int SelfTest(void);

int oot_ps3_spu_jobs_init(void) {
    static const char groupName[] = "oot-jobs";
    static const char threadName[] = "oot-job";
    sysSpuThreadGroupAttribute groupAttr;
    sysSpuThreadAttribute threadAttr;
    sys_event_queue_attr_t queueAttr = { SYS_EVENT_QUEUE_FIFO, SYS_EVENT_QUEUE_PPU, "ootjobq" };
    FILE* off;
    s32 ret;
    int i;

    static int sTried;
    if (sTried) return sWorkers; /* one attempt; callers may ask every frame */
    sTried = 1;
    off = fopen("/dev_hdd0/game/OOTP30048/USRDIR/spu_jobs_off", "rb");
    if (off != NULL) {
        fclose(off);
        oot_ps3_early_trace("trace: SPU jobs off (USRDIR/spu_jobs_off); work stays on the PPU");
        return 0;
    }
    (void)sysSpuInitialize(6, 0); /* an error only means another part initialized it */
    ret = sysSpuImageImport(&sImage, oot_jobs_spu_bin, 0);
    if (ret != 0) return Fail("image import", ret);
    memset(&groupAttr, 0, sizeof(groupAttr));
    groupAttr.nsize = sizeof(groupName);
    groupAttr.name = groupName;
    groupAttr.type = 0;
    ret = sysSpuThreadGroupCreate(&sGroup, OOT_SPU_WORKERS, 100, &groupAttr);
    if (ret != 0) return Fail("group create", ret);
    ret = sysEventQueueCreate(&sQueue, &queueAttr, SYS_EVENT_QUEUE_KEY_LOCAL, 8);
    if (ret != 0) return Fail("event queue", ret);
    for (i = 0; i < OOT_SPU_WORKERS; i++) {
        sysSpuThreadArgument args;
        memset(&threadAttr, 0, sizeof(threadAttr));
        threadAttr.name = threadName;
        threadAttr.nsize = sizeof(threadName);
        threadAttr.option = SPU_THREAD_ATTR_NONE;
        memset(&args, 0, sizeof(args));
        args.arg0 = OOT_SPU_WORKERS; /* every worker needs the count: the last one out reports */
        ret = sysSpuThreadInitialize(&sThreads[i], sGroup, i, &sImage, &threadAttr, &args);
        if (ret != 0) return Fail("thread init", ret);
        ret = sysSpuThreadSetConfiguration(sThreads[i], SPU_SIGNAL1_OVERWRITE | SPU_SIGNAL2_OVERWRITE);
        if (ret != 0) return Fail("thread config", ret);
        ret = sysSpuThreadConnectEvent(sThreads[i], sQueue, SPU_THREAD_EVENT_USER, OOT_SPU_JOBS_PORT);
        if (ret != 0) return Fail("event connect", ret);
    }
    ret = sysSpuThreadGroupStart(sGroup);
    if (ret != 0) return Fail("group start", ret);
    sWorkers = OOT_SPU_WORKERS;
    {
        char line[96];
        snprintf(line, sizeof(line), "trace: SPU jobs: %d SPU workers running", sWorkers);
        oot_ps3_early_trace(line);
    }
    if (!SelfTest()) {
        oot_ps3_early_trace("trace: SPU jobs self-test FAILED; SPU jobs disabled");
        sWorkers = 0;
    }
    return sWorkers;
}

int oot_ps3_spu_jobs_run(OotSpuJob* jobs, unsigned int count) {
    unsigned int spins = 0;
    unsigned long long t0, spent;
    sys_event_t event;
    s32 ret;
    int i, ok = 1;
    if (sWorkers == 0 || jobs == NULL) return 0;
    if (count == 0) return 1;
    while (__sync_lock_test_and_set(&sLock, 1)) oot_ps3_lock_backoff(&spins);
    if (sWorkers == 0) { __sync_lock_release(&sLock); return 0; }
    t0 = oot_ps3_microseconds_now();
    sBatch.count = count;
    sBatch.tableHi = (uint32_t)((uint64_t)(uintptr_t)jobs >> 32);
    sBatch.tableLo = (uint32_t)(uintptr_t)jobs;
    sBatch.next = 0;
    sBatch.exited = 0;
    __asm__ volatile("sync" ::: "memory"); /* header and jobs visible before the SPUs look */
    for (i = 0; i < sWorkers; i++) {
        ret = sysSpuThreadWriteSignal(sThreads[i], 0, (u32)(uintptr_t)&sBatch);
        if (ret != 0) { ok = Fail("signal", ret); break; }
    }
    if (ok) {
        ret = sysEventQueueReceive(sQueue, &event, OOT_SPU_JOBS_TIMEOUT_US);
        if (ret != 0) ok = Fail("batch (no answer)", ret);
    }
    __asm__ volatile("sync" ::: "memory");
    spent = oot_ps3_microseconds_now() - t0;
    sRunUs += spent;
    if (spent > sMaxRunUs) sMaxRunUs = spent;
    ++sRuns;
    sJobs += count;
    __sync_lock_release(&sLock);
    return ok;
}

void oot_ps3_spu_jobs_take_stats(unsigned int* runs, unsigned int* jobs, unsigned long long* totalUs,
                                 unsigned long long* maxUs) {
    *runs = sRuns; *jobs = sJobs; *totalUs = sRunUs; *maxUs = sMaxRunUs;
    sRuns = sJobs = 0;
    sRunUs = sMaxRunUs = 0;
}

void oot_ps3_spu_jobs_shutdown(void) {
    int i;
    if (sWorkers == 0) return;
    for (i = 0; i < sWorkers; i++) (void)sysSpuThreadWriteSignal(sThreads[i], 0, 0);
    sWorkers = 0;
}

/* Startup check: 64 jobs over 1 MB, every result verified, SPU time vs the same loop on
 * the PPU. Logged as "trace: SPU jobs self-test ...". */
static int SelfTest(void) {
    enum { WORDS = 256 * 1024, JOBS = 64 };
    static OotSpuJob jobs[JOBS] __attribute__((aligned(128)));
    uint32_t* in = (uint32_t*)memalign(128, WORDS * 4);
    uint32_t* out = (uint32_t*)memalign(128, WORDS * 4);
    uint32_t* ref = (uint32_t*)memalign(128, WORDS * 4);
    unsigned long long t0, spuUs, ppuUs;
    unsigned int i, bad = 0;
    int ok;
    char line[200];
    if (in == NULL || out == NULL || ref == NULL) { free(in); free(out); free(ref); return 1; }
    for (i = 0; i < WORDS; i++) { in[i] = i * 2654435761u; out[i] = 0; }
    for (i = 0; i < JOBS; i++) {
        jobs[i].type = OOT_SPU_JOB_TEST;
        jobs[i].size = WORDS * 4 / JOBS;
        jobs[i].arg0 = 0x9E3779B1u;
        jobs[i].arg1 = 12345;
        jobs[i].in = (uint64_t)(uintptr_t)(in + i * (WORDS / JOBS));
        jobs[i].out = (uint64_t)(uintptr_t)(out + i * (WORDS / JOBS));
    }
    t0 = oot_ps3_microseconds_now();
    ok = oot_ps3_spu_jobs_run(jobs, JOBS);
    spuUs = oot_ps3_microseconds_now() - t0;
    t0 = oot_ps3_microseconds_now();
    for (i = 0; i < WORDS; i++) ref[i] = in[i] * 0x9E3779B1u + 12345u;
    ppuUs = oot_ps3_microseconds_now() - t0;
    for (i = 0; i < WORDS; i++) bad += out[i] != ref[i];
    snprintf(line, sizeof(line), "trace: SPU jobs self-test %s: %d jobs, 1 MB on %d SPUs in %llu us (PPU %llu us), %u wrong words",
             ok && bad == 0 ? "PASS" : "FAIL", JOBS, sWorkers, spuUs, ppuUs, bad);
    oot_ps3_early_trace(line);
    free(in); free(out); free(ref);
    return ok && bad == 0;
}
