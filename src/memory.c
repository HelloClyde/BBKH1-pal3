#include "bda_sdk.h"
#include "pal3_memory.h"

#define PAL3_MEMORY_MAGIC 0x50334d45u

typedef struct pal3_memory_header {
    u32 size;
    u32 magic;
} pal3_memory_header_t;

static u32 g_current_bytes;
static u32 g_high_water_bytes;
static u32 g_failed_allocations;
static u32 g_invalid_frees;

#if defined(PAL3_ALLOC_DIAG) && PAL3_ALLOC_DIAG
/* Failure-only cold diagnostics. Record layout is four u32 words.
 * reason1: existing zero/overflow/hard-limit guard; reason2: native alloc.
 * Counter publishes last; only the last min(counter,16) records are valid. */
typedef struct pal3_alloc_diag_entry {
    u32 size,current,reason,caller;
} pal3_alloc_diag_entry_t;
volatile pal3_alloc_diag_entry_t pal3_alloc_diag[16];
volatile u32 pal3_alloc_diag_count;
static __inline__ __attribute__((always_inline)) void pal3_record_alloc_failure(
    u32 size,u32 reason,u32 caller)
{
    u32 sequence=pal3_alloc_diag_count;
    volatile pal3_alloc_diag_entry_t *entry=&pal3_alloc_diag[sequence&15u];
    entry->size=size;entry->current=g_current_bytes;
    entry->reason=reason;entry->caller=caller;
    pal3_alloc_diag_count=sequence+1u;
}
#define PAL3_RECORD_ALLOC_FAILURE(size,reason) \
    pal3_record_alloc_failure((size),(reason),(u32)__builtin_return_address(0))
#else
#define PAL3_RECORD_ALLOC_FAILURE(size,reason) ((void)0)
#endif

void pal3_memory_reset(void)
{
    g_current_bytes = 0u;
    g_high_water_bytes = 0u;
    g_failed_allocations = 0u;
    g_invalid_frees = 0u;
#if defined(PAL3_ALLOC_DIAG) && PAL3_ALLOC_DIAG
    pal3_alloc_diag_count=0u;
#endif
}

void *pal3_memory_alloc(u32 size)
{
    pal3_memory_header_t *header;
    u32 total_size;
    if (size == 0u ||
        size > PAL3_MEMORY_HARD_LIMIT - g_current_bytes ||
        size > 0xffffffffu - sizeof(*header)) {
        ++g_failed_allocations;
        PAL3_RECORD_ALLOC_FAILURE(size,1u);
        return 0;
    }
    total_size = size + sizeof(*header);
    header = (pal3_memory_header_t *)bda_alloc(total_size);
    if (!header || (u32)header == 0xffffffffu) {
        ++g_failed_allocations;
        PAL3_RECORD_ALLOC_FAILURE(size,2u);
        return 0;
    }
    header->size = size;
    header->magic = PAL3_MEMORY_MAGIC;
    g_current_bytes += size;
    if (g_current_bytes > g_high_water_bytes)
        g_high_water_bytes = g_current_bytes;
    return header + 1;
}

void pal3_memory_free(void *pointer)
{
    pal3_memory_header_t *header;
    if (!pointer)
        return;
    header = ((pal3_memory_header_t *)pointer) - 1;
    if (header->magic != PAL3_MEMORY_MAGIC ||
        header->size > g_current_bytes) {
        ++g_invalid_frees;
        return;
    }
    g_current_bytes -= header->size;
    header->magic = 0u;
    bda_free(header);
}

u32 pal3_memory_current(void)
{
    return g_current_bytes;
}

u32 pal3_memory_high_water(void)
{
    return g_high_water_bytes;
}

u32 pal3_memory_failed_allocations(void)
{
    return g_failed_allocations;
}

u32 pal3_memory_invalid_frees(void)
{
    return g_invalid_frees;
}
