#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/pal3_skill_visual.h"
static const char *root,*variant="valid";
static unsigned checks,reads,pool_opens,live,bytes,peak,allocations,fail_allocation,fail_read;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
void *bda_memcpy(void *d,const void *s,bda_size_t n){return memcpy(d,s,n);}
void *bda_memset(void *d,int c,bda_size_t n){return memset(d,c,n);}
void *pal3_memory_alloc(u32 n)
{
    if(++allocations==fail_allocation)return 0;
    u32 *p=malloc(n+4u);if(!p)return 0;*p=n;++live;bytes+=n;if(bytes>peak)peak=bytes;return p+1;
}
void pal3_memory_free(void *p){if(p){u32 *q=(u32 *)p-1;--live;bytes-=*q;free(q);}}
int pal3_combo_actor_prepare(pal3_asset_bundle_t *a,u16 n){(void)a;(void)n;return 0;}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 n){(void)p;(void)n;return 0;}
int pal3_asset_read_slice(const char *logical,u32 at,void *out,u32 size,u32 *total)
{
    char path[2048];++reads;
    if(reads==fail_read || memcmp(logical,"A:\\PAL3\\retail\\effects\\",23))return 0;
    if(!memcmp(logical+23,"textures.p3i",13u) && !at)++pool_opens;
    snprintf(path,sizeof(path),"%s/%s/%s",root,variant,logical+23);
    FILE *f=fopen(path,"rb");if(!f)return 0;
    fseek(f,0,SEEK_END);u32 n=(u32)ftell(f);if(total)*total=n;
    if(size>1048576u || at>n || size>n-at){fclose(f);return 0;}
    fseek(f,(long)at,SEEK_SET);u32 got=(u32)fread(out,1,size,f);fclose(f);return got==size;
}
int main(int argc,char **argv)
{
    const pal3_performance_quad_t *q;u32 n,before;
    CHECK(argc==2);root=argv[1];
    CHECK(pal3_skill_visual_prepare(0,200)==4u);CHECK(pool_opens==1u);
    CHECK(pal3_skill_visual_prepare(1,201)==4u);CHECK(pool_opens==1u);
    CHECK(pal3_skill_visual_frame(0,1,&q,&n)==1 && n==33u && q[32].xyz_q4[0]==32);
    CHECK(q[0].color_argb==0xff00ff00u && pal3_skill_visual_pixels(0)[0]==0xffffu && pal3_skill_visual_alpha(0)[0]==255u);
    before=reads;CHECK(pal3_skill_visual_frame(0,1,&q,&n)==1 && reads==before);
    CHECK(pal3_skill_visual_frame(0,2,&q,&n)==1 && n==1u && q[0].xyz_q4[0]==7);
    CHECK(pal3_skill_visual_frame(0,0,&q,&n)==1 && !n);
    CHECK(pal3_skill_visual_frame(0,1,&q,&n)==1 && n==33u && q[32].xyz_q4[0]==32);
    CHECK(pal3_skill_visual_frame(1,1,&q,&n)==1 && n==33u);
    CHECK(bytes<32768u);pal3_skill_visual_release();CHECK(!live && !bytes);
    const char *bad[]={"group_crc","tag","refs","frame_limit","pool_meta","pool_data","pool_bounds","pool_crc"};
    for(u32 i=0;i<sizeof(bad)/sizeof(*bad);++i) {
        variant=bad[i];CHECK(!pal3_skill_visual_prepare(0,200));CHECK(!live && !bytes);
        before=reads;CHECK(!pal3_skill_visual_prepare(0,200) && before==reads);pal3_skill_visual_release();
    }
    variant="valid";
    for(u32 i=1;i<=9u;++i) {
        fail_allocation=allocations+i;
        CHECK(!pal3_skill_visual_prepare(0,200));CHECK(!live && !bytes);
        pal3_skill_visual_release();fail_allocation=0;
    }
    for(u32 i=1;i<=12u;++i) {
        fail_read=reads+i;CHECK(!pal3_skill_visual_prepare(0,200));CHECK(!live && !bytes);
        pal3_skill_visual_release();fail_read=0;
    }
    variant="frame_data";CHECK(pal3_skill_visual_prepare(0,200)==4u);
    CHECK(pal3_skill_visual_frame(0,1,&q,&n)==-1 && !q && !n);pal3_skill_visual_release();CHECK(!live);
    variant="frame_quad";CHECK(pal3_skill_visual_prepare(0,200)==4u);
    CHECK(pal3_skill_visual_frame(0,2,&q,&n)==-1 && !q && !n);pal3_skill_visual_release();CHECK(!live);
    variant="large_raw";CHECK(pal3_skill_visual_prepare(0,200)==4u);
    CHECK(pal3_skill_visual_texture(0,0)->width==1024u);
    CHECK(pal3_skill_visual_pixels(0)[1]==0x0302u && pal3_skill_visual_alpha(0)[255]==255u);
    CHECK(pal3_skill_visual_frame(0,1,&q,&n)==1 && n==33u);pal3_skill_visual_release();CHECK(!live && !bytes);
    printf("compact skill checks=%u peak_bytes=%u reads=%u; legacy-independent frames, shared pool, CRC, bounds, OOM and cleanup passed\n",checks,peak,reads);
    return 0;
}
