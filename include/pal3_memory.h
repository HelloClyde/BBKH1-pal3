#ifndef PAL3_MEMORY_H
#define PAL3_MEMORY_H

#include "bda_types.h"

#ifdef H1PAL3_NATIVE
/* Leave room for the firmware, display/audio buffers and the 4 MiB image. */
#define PAL3_MEMORY_HARD_LIMIT (32u * 1024u * 1024u)
#else
#define PAL3_MEMORY_HARD_LIMIT (8u * 1024u * 1024u)
#endif

void pal3_memory_reset(void);
void *pal3_memory_alloc(u32 size);
void pal3_memory_free(void *pointer);
u32 pal3_memory_current(void);
u32 pal3_memory_high_water(void);
u32 pal3_memory_failed_allocations(void);
u32 pal3_memory_invalid_frees(void);

#endif
