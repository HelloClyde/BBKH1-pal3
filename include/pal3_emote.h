#ifndef PAL3_EMOTE_H
#define PAL3_EMOTE_H

/* Retail EmoteMgr.Init: 0x44e660. IDs 10/11 are crying/dizzy;
 * the shipped readme has those two reversed. Animation runs at 5 Hz. */
typedef struct pal3_emote_spec { u8 width,height,frames,loops; } pal3_emote_spec_t;
static const pal3_emote_spec_t pal3_emote_specs[12] = {
    {0,0,0,0}, {38,54,6,3}, {25,57,10,1}, {31,43,10,1},
    {82,51,3,3}, {54,32,2,3}, {31,41,4,3}, {16,111,7,1},
    {64,46,3,3}, {54,32,2,3}, {49,40,8,1}, {70,42,6,3}
};
static __inline__ u16 pal3_emote_duration(u16 id)
{
    return id < 12u ? (u16)(pal3_emote_specs[id].frames *
        pal3_emote_specs[id].loops * 6u) : 0u;
}
#endif
