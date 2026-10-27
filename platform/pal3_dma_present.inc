/* Normal H1 V1.41 GUI+AC4 copy only. No direct MMIO/cache/CP0 instructions.
 * Firmware is synchronous, no busy/lease/timeout/error-return contract.
 * The local inflight flag protects our own source lifetime only; it does
 * not claim channel4 ownership or exclude external DMA users. */
typedef void (*pal3_lcd_dma_fn)(void *,const void *,u32);
enum {PAL3_DMA_BYTES=480u*272u*4u,PAL3_DMA_REQUEST=PAL3_DMA_BYTES+31u};
static void *dma_stage_base;
static u32 *dma_stage;
static pal3_lcd_dma_fn dma_service;
static u32 dma_checked,dma_inflight;
/* magic/version/state/stage/base/frames/calls/bytes/rows/fallback/alloc/free.
 * states:0unchecked,1ready,2guard mismatch,3alloc failure,4invalid range.
 * These u32 counters can wrap; read interval deltas while the BDA owns them. */
volatile u32 pal3_dma_present_diag[12]={0x50444d41u,1u};
static const u32 dma_wrapper_words[76]={
    0x3c028058u,0x8c4231c0u,0x27bdffe0u,0xafb20018u,
    0xafb10014u,0xafb00010u,0xafbf001cu,0x00808021u,
    0x00a08821u,0x1440000fu,0x00c09021u,0x3c02b000u,
    0x8c420020u,0x2403efffu,0x00431024u,0x3c01b000u,
    0xac220020u,0x3c03b302u,0x8c630300u,0x24020001u,
    0x3c018058u,0xac2231c0u,0x34630301u,0x3c01b302u,
    0xac230300u,0x3c029fffu,0x3442ffffu,0x0051102bu,
    0x14400003u,0x3c029fffu,0x16400029u,0x02202021u,
    0x3442ffffu,0x0050102bu,0x14400003u,0x3c021fffu,
    0x1640001fu,0x02002021u,0x3442ffffu,0x02023024u,
    0x3c0300c0u,0x02221024u,0x3c048000u,0x3c01b302u,
    0xac220080u,0x00122902u,0x34631300u,0x34840001u,
    0x24020008u,0x3c01b302u,0xac260084u,0x3c01b302u,
    0xac250088u,0x3c01b302u,0xac22008cu,0x3c01b302u,
    0xac230094u,0x3c01b302u,0xac240090u,0x3c02b302u,
    0x8c420088u,0x1440fffdu,0x8fbf001cu,0x8fb20018u,
    0x8fb10014u,0x8fb00010u,0x03e00008u,0x27bd0020u,
    0x0c0010a4u,0x02402821u,0x08007daau,0x3c021fffu,
    0x0c0010a4u,0x02402821u,0x08007da4u,0x3c029fffu,
};
static const u32 dma_cache_words[24]={
    0x2ca24000u,0x1440000cu,0x00851021u,0x3c048000u,
    0x3c038000u,0x34843fffu,0xbc610000u,0x24630020u,
    0x0083102bu,0x1040fffcu,0x00000000u,0x0000000fu,
    0x03e00008u,0x00000000u,0x2442ffffu,0x2403ffe0u,
    0x00432824u,0x00831024u,0xbc550000u,0x0000000fu,
    0x1445fffdu,0x24420020u,0x03e00008u,0x00000000u,
};

static int dma_code_equal(const u32 *code,const u32 *reference,u32 words)
{
    for(u32 i=0;i<words;++i)if(code[i]!=reference[i])return 0;
    return 1;
}
static int dma_present_ready(void)
{
    if(dma_checked)return dma_stage!=0;
    dma_checked=1u;
    const u32 *entry=gui(0xac4u);
    if((u32)entry!=0x8001f610u || (u32)lcd!=0xa1902000u ||
        !dma_code_equal(entry,dma_wrapper_words,76u) ||
        !dma_code_equal((const u32 *)0x80004290u,dma_cache_words,24u)){
        pal3_dma_present_diag[2]=2u;return 0;
    }
    ++pal3_dma_present_diag[10];
    void *base=h1_alloc(PAL3_DMA_REQUEST);u32 address=(u32)base;
    if(!base || address==0xffffffffu){pal3_dma_present_diag[2]=3u;return 0;}
    /* Owned firmware allocation must fit cached user RAM, below the BDA;
     * include the over-allocation, not just the aligned useful region. */
    if(address<0x81000000u || address>0x83c00000u-PAL3_DMA_REQUEST ||
        address>0xffffffffu-31u){h1_free(base);pal3_dma_present_diag[2]=4u;return 0;}
    u32 aligned=(address+31u)&~31u,physical=aligned&0x1fffffffu;
    const u32 lcd_first=0x01902000u,lcd_end=lcd_first+PAL3_DMA_BYTES;
    if(aligned<address || aligned>0x83c00000u-PAL3_DMA_BYTES ||
        (physical<lcd_end && lcd_first<physical+PAL3_DMA_BYTES)){
        h1_free(base);pal3_dma_present_diag[2]=4u;return 0;
    }
    dma_stage_base=base;dma_stage=(u32 *)aligned;dma_service=(pal3_lcd_dma_fn)entry;
    h1pal3_stats.allocated_bytes+=PAL3_DMA_REQUEST;
    if(h1pal3_stats.allocated_bytes>h1pal3_stats.peak_allocated_bytes)
        h1pal3_stats.peak_allocated_bytes=h1pal3_stats.allocated_bytes;
    pal3_dma_present_diag[2]=1u;pal3_dma_present_diag[3]=aligned;pal3_dma_present_diag[4]=address;
    return 1;
}
static int dma_present_close(void)
{
    /* No return from the synchronous service means completion is unknown.
     * A reentrant close must retain both stage and GUI in that state. */
    if(dma_inflight){h1pal3_stats.error=14u;return 0;}
    if(dma_stage_base){
        h1_free(dma_stage_base);h1pal3_stats.allocated_bytes-=PAL3_DMA_REQUEST;
        ++pal3_dma_present_diag[11];
    }
    dma_stage_base=0;dma_stage=0;dma_service=0;dma_checked=0u;
    pal3_dma_present_diag[2]=pal3_dma_present_diag[3]=pal3_dma_present_diag[4]=0u;
    return 1;
}
static void dma_present_run(u32 first,u32 rows)
{
    /* first<272, rows in1..272-first. Every row is1920 bytes, a multiple
     * of16/32. Both endpoints/range are checked once before conversion. */
    const u32 bytes=rows*1920u;
    dma_inflight=1u;
    dma_service((void *)(lcd+first*480u),dma_stage+first*480u,bytes);
    dma_inflight=0u;
    ++pal3_dma_present_diag[6];pal3_dma_present_diag[7]+=bytes;pal3_dma_present_diag[8]+=rows;
}
static int dma_present_native(const u16 *pixels,unsigned *changed)
{
    if(dma_inflight){h1pal3_stats.error=14u;return -1;}
    if(!dma_present_ready())return 0;
    u32 first=~0u;
    for(u32 y=0;y<272u;++y){
        const u16 *source=pixels+y*480u;u16 *old=previous+y*480u;
        u32 dirty=!previous_valid;
        if(!dirty)for(u32 x=0;x<480u;++x)if(old[x]!=source[x]){dirty=1u;break;}
        if(dirty){
            if(first==~0u)first=y;
            pal3_accel_rgb565_copy(dma_stage+y*480u,source,480u,old);++*changed;
        }else if(first!=~0u){dma_present_run(first,y-first);first=~0u;}
    }
    if(first!=~0u)dma_present_run(first,272u-first);
    ++pal3_dma_present_diag[5];return 1;
}
