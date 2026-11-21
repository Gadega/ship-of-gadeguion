/* SPU job system (ps3_spu_jobs.c + ps3_platform/spu/oot_jobs_spu.c). Plain C, no PS3
 * or game headers, so game code can include it. */
#ifndef PS3_SPU_JOBS_H
#define PS3_SPU_JOBS_H
#include <stdint.h>

#define OOT_SPU_WORKERS 4 /* + 1 SPU for the audio mixer; one of the 6 stays free */

/* Keep in step with oot_jobs_spu.c. Addresses and sizes: 16-byte aligned / multiples of 16. */
typedef struct {
    uint32_t type;
    uint32_t size;
    uint32_t arg0;
    uint32_t arg1;
    uint64_t in;
    uint64_t out;
} __attribute__((aligned(16))) OotSpuJob;

enum { OOT_SPU_JOB_TEST = 1 };

#ifdef __cplusplus
extern "C" {
#endif
int oot_ps3_spu_jobs_init(void);    /* number of SPU workers (0 = none: do the work on the PPU) */
int oot_ps3_spu_jobs_workers(void);
/* Runs a batch and waits for it. The job table must stay valid until it returns.
 * 0 = no SPU workers (or they stopped answering): the caller does the work itself. */
int oot_ps3_spu_jobs_run(OotSpuJob* jobs, unsigned int count);
void oot_ps3_spu_jobs_take_stats(unsigned int* runs, unsigned int* jobs, unsigned long long* totalUs,
                                 unsigned long long* maxUs);
void oot_ps3_spu_jobs_shutdown(void);
#ifdef __cplusplus
}
#endif
#endif
