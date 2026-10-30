#ifndef PAL3_TRADE_H
#define PAL3_TRADE_H
/* Shared 320x240 artwork coordinates; the renderer and touch adapter both
 * preserve the retail 800x600 layout's aspect ratio on the H1 display. */
static const u8 pal3_trade_menu_order[8]={0,1,3,4,2,5,6,7};
static __inline__ u32 pal3_trade_visible(const pal3_sce_vm_t *v)
{return v->subgame==PAL3_SCE_SUBGAME_SMELT ? 10u:13u;}
static __inline__ u32 pal3_trade_first(const pal3_sce_vm_t *v,u32 count)
{u32 n=pal3_trade_visible(v);return count>n && v->subgame_selection>=n ? v->subgame_selection-n+1u:0u;}
static __inline__ s32 pal3_trade_row_y(const pal3_sce_vm_t *v,u32 row)
{
    if(v->subgame==PAL3_SCE_SUBGAME_SMELT)return (70+(s32)row*29)*2/5;
    return ((v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL ? 108:81)+(s32)row*23)*2/5;
}
static __inline__ int pal3_trade_hit(s32 x,s32 y,s32 l,s32 t,s32 w,s32 h)
{return x>=l && y>=t && x<l+w && y<t+h;}
#endif
