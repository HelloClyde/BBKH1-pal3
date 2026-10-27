#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/asset.c"
static unsigned live_bytes, allocations, fail_after;
#define CHECK(c) do {if(!(c)){fprintf(stderr,"texture cache line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int c,bda_size_t n){return memset(p,c,n);}
void *bda_memcpy(void *d,const void *s,bda_size_t n){return memcpy(d,s,n);}
void *pal3_memory_alloc(u32 n) {
    u32 *p;if(fail_after && !--fail_after)return 0;
    p=malloc(n+8);CHECK(p);p[0]=n;live_bytes+=n;++allocations;return p+2;
}
void pal3_memory_free(void *p){if(p){u32 *h=(u32 *)p-2;live_bytes-=h[0];--allocations;free(h);}}
static pal3_actor_asset_t load(const char *path) {
    pal3_actor_asset_t actor={0};FILE *f=fopen(path,"rb");CHECK(f);
    fseek(f,0,SEEK_END);actor.pack.size=ftell(f);rewind(f);
    actor.pack.data=pal3_memory_alloc(actor.pack.size);
    CHECK(fread(actor.pack.data,1,actor.pack.size,f)==actor.pack.size);fclose(f);
    CHECK(pal3_pack_validate(&actor.pack,PAL3_MAGIC_ACTOR)==PAL3_ASSET_OK);
    CHECK(pal3_actor_bind(&actor)==PAL3_ASSET_OK);return actor;
}
int main(int argc,char **argv) {
    static pal3_asset_bundle_t bundle;pal3_actor_asset_t a,b,c,d;
    const u16 *pixels;u32 before,size;CHECK(argc==4);
    a=load(argv[1]);size=a.pack.size;
    CHECK(pal3_actor_share_texture(&bundle,&a)==PAL3_ASSET_OK);
    CHECK(a.pack.size==size-256*256*2 && a.shared_texture->references==1);
    CHECK(pal3_pack_validate(&a.pack,PAL3_MAGIC_ACTOR)==PAL3_ASSET_OK);
    CHECK(a.frames[0].x==0 && a.triangles[0].corner[1].u==8192 && a.duration_ticks==1234);
    CHECK(*(const u32 *)(a.pack.data+pal3_pack_find_section(&a.pack,PAL3_SECTION_ACTOR_TIMING)->offset)==1234);
    b=load(argv[2]);before=live_bytes;
    CHECK(pal3_actor_share_texture(&bundle,&b)==PAL3_ASSET_OK);
    CHECK(a.texture==b.texture && a.shared_texture->references==2);
    CHECK(live_bytes==before-256*256*2);CHECK(b.frames[0].x==7);
    c=load(argv[3]);CHECK(pal3_actor_share_texture(&bundle,&c)==PAL3_ASSET_OK);
    CHECK(c.texture!=a.texture && c.texture[1024]!=a.texture[1024]);
    pixels=b.texture;pal3_actor_unload(&a);CHECK(b.shared_texture->references==1 && b.texture==pixels);
    CHECK(pixels[0]==0xffff);pal3_actor_unload(&b);pal3_actor_unload(&b);
    d=load(argv[1]);before=live_bytes;fail_after=1;
    CHECK(pal3_actor_share_texture(&bundle,&d)==PAL3_ASSET_ERR_MEMORY);
    CHECK(live_bytes==before && !d.shared_texture);
    CHECK(pal3_pack_validate(&d.pack,PAL3_MAGIC_ACTOR)==PAL3_ASSET_OK);
    fail_after=2;CHECK(pal3_actor_share_texture(&bundle,&d)==PAL3_ASSET_ERR_MEMORY);
    CHECK(live_bytes==before && !d.shared_texture);
    pal3_actor_unload(&d);pal3_actor_unload(&c);CHECK(!live_bytes && !allocations);
    puts("shared actor textures: geometry/timing, variants, references, allocation failure and cleanup passed");
    return 0;
}
