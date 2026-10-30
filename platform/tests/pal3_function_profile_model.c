/* Host-only Unicorn callback. Observe guest PCs; never read/write guest RAM,
 * change registers, emulate instructions, or access any physical device. */
#include <stdint.h>
#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
typedef struct {
    uint64_t begin,end,mxu_begin,mxu_end;
    const uint16_t *function_ids;
    const uint8_t *division_ops;
    uint64_t *counts,*divisions;
    uint32_t function_count;
} profile_state;
EXPORT void pal3_function_profile_hook(void *uc,uint64_t pc,uint32_t size,void *opaque)
{
    profile_state *state=(profile_state *)opaque;
    (void)uc;(void)size;
    if(pc<state->begin || pc>=state->end)return;
    uint32_t offset=(uint32_t)((pc-state->begin)>>2);
    /* The lane model counts extension words, not ordinary MIPS instructions
     * in the same assembly region. Match the existing independent counter. */
    if(pc>=state->mxu_begin && pc<state->mxu_end && (state->division_ops[offset]&2u))return;
    uint32_t id=state->function_ids[offset];
    if(id>=state->function_count)return;
    ++state->counts[id];
    state->divisions[id]+=state->division_ops[offset]&1u;
}
