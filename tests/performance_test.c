#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/performance.c"
#include "../src/performance_render.c"

static const char *root;
static unsigned checks,allocations,read_calls,maximum_read;
static u32 flip_offset=0xffffffffu;
static pal3_pack_section_t index_section;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
void *bda_memcpy(void *d,const void *s,bda_size_t n){return memcpy(d,s,n);}
void *bda_memset(void *d,int c,bda_size_t n){return memset(d,c,n);}
void *pal3_memory_alloc(u32 n){void *p=malloc(n);if(p)++allocations;return p;}
void pal3_memory_free(void *p){if(p){--allocations;free(p);}}
int pal3_combo_actor_prepare(pal3_asset_bundle_t *a,u16 c){(void)a;(void)c;return 1;}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{(void)p;return type==index_section.type?&index_section:0;}
int pal3_asset_read_slice(const char *logical,u32 offset,void *out,u32 size,u32 *total)
{
    char path[1024];FILE *f;long n;u32 result;
    ++read_calls;if(size>maximum_read)maximum_read=size;
    snprintf(path,sizeof(path),"%s/perf%.3s.p3b",root,logical+19);
    f=fopen(path,"rb");if(!f)return 0;
    fseek(f,0,SEEK_END);n=ftell(f);
    if(total)*total=(u32)n;
    if(size>1048576u||offset>(u32)n||size>(u32)n-offset){fclose(f);return 0;}
    fseek(f,(long)offset,SEEK_SET);result=(u32)fread(out,1,size,f);fclose(f);
    if(flip_offset>=offset&&flip_offset-offset<size)((u8 *)out)[flip_offset-offset]^=0x80;
    return result==size;
}

static int rendering(void)
{
    static u16 screen[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT],depth[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT],texel[4]={0xffff,0xffff,0xffff,0xffff};
    static u8 alpha[4]={255,255,255,255};
    pal3_performance_texture_t texture={2,2,0,0,0,0};
    pal3_performance_quad_t quad={0,0,0xffff0000u,
        {-160,-160,1600,160,-160,1600,160,160,1600,-160,160,1600},{0,0,4096,4096}};
    performance_frame_t frame={0,0,1,0};
    pal3_renderer_t renderer={0};pal3_asset_bundle_t assets={0};pal3_game_t game={0};
    pal3_scene_info_t info={0};u32 i,n;
    renderer.pixels=screen;renderer.depth=depth;assets.scene.info=&info;
    info.focal_length=751;info.screen_center_y=120;
    game.camera_mode=PAL3_CAMERA_SCRIPT;game.camera_right_x_q15=32767;
    game.camera_up_y_q15=32767;game.camera_forward_z_q15=32767;
    game.combat.active=1;game.combat.event_kind=PAL3_COMBAT_EVENT_ALLY_COMBO;
    game.combat.event_effect_ticks=1;game.combat.event_id=501;
    state.combo=501;state.frames=&frame;state.frame_count=1;state.loaded_age=0;
    state.quads=&quad;state.texture_count=1;state.textures=&texture;state.pixels=texel;state.alpha=alpha;
    memset(depth,255,sizeof(depth));CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);
    CHECK(screen[120*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2]==0xf800u);
    n=0;for(i=0;i<PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT;++i)if(screen[i])++n;CHECK(n>21000&&n<24000);
    memset(screen,0,sizeof(screen));for(i=0;i<PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT;++i)depth[i]=1;
    CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);CHECK(screen[120*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2]==0);
    quad.flags=PAL3_PERFORMANCE_IGNORE_Z;CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);
    CHECK(screen[120*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2]==0xf800u);
    CHECK(blend(0x001f,0xffff,0xffff0000u,128,PAL3_PERFORMANCE_ADDITIVE)==0x781fu);
    CHECK(blend(0x001f,0xffff,0xffff0000u,0,PAL3_PERFORMANCE_ONE_ONE)==0xf81fu);
    /* A 2500-cell explosion can extend far beyond the viewport. */
    for(i=0;i<4;++i){quad.xyz_q4[i*3]*=200;quad.xyz_q4[i*3+1]*=200;}
    memset(screen,0,sizeof(screen));CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);
    CHECK(screen[120*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2]==0xf800u);
    CHECK(screen[0]==0xf800u);
    CHECK(screen[PAL3_LOGICAL_WIDTH-1]==0xf800u);
    CHECK(screen[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT-1]==0xf800u);
    /* Clip a quad crossing the near plane, and preserve per-pixel occlusion. */
    quad.xyz_q4[2]=0;quad.xyz_q4[5]=0;
    CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);
    /* Billboard center rotates into view; its shape remains camera-facing. */
    for(i=0;i<4;++i){quad.xyz_q4[i*3]=(i==0||i==3)?1440:1760;
        quad.xyz_q4[i*3+1]=i<2?-160:160;quad.xyz_q4[i*3+2]=0;}
    quad.flags=PAL3_PERFORMANCE_BILLBOARD|PAL3_PERFORMANCE_IGNORE_Z;
    game.camera_right_x_q15=0;game.camera_right_z_q15=-32767;
    game.camera_forward_z_q15=0;game.camera_forward_x_q15=32767;
    memset(screen,0,sizeof(screen));CHECK(pal3_performance_draw(&renderer,&assets,&game)==1);
    CHECK(screen[120*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2]==0xf800u);
    memset(&state,0,sizeof(state));return 0;
}

int main(int argc,char **argv)
{
    pal3_asset_bundle_t assets={0};u32 index[40],combos=0,id,total_frames=0,total_quads=0;
    CHECK(argc==2);root=argv[1];
    CHECK(~crc_update(0xffffffffu,"123456789",9)==0xcbf43926u);
    for(id=501;id<=510;++id) {
        char path[1024];FILE *f;pal3_pack_header_t header;pal3_pack_section_t sections[7];u32 info[8];
        snprintf(path,sizeof(path),"%s/perf%u.p3b",root,id);f=fopen(path,"rb");if(!f)continue;
        CHECK(fread(&header,1,sizeof(header),f)==sizeof(header));
        CHECK(fread(sections,1,sizeof(sections),f)==sizeof(sections));
        fseek(f,sections[0].offset,SEEK_SET);CHECK(fread(info,1,sizeof(info),f)==sizeof(info));fclose(f);
        if(info[5]!=64||!info[7])continue;
        index[combos*4]=id;index[combos*4+1]=info[2];index[combos*4+2]=info[3];index[combos*4+3]=header.file_size;++combos;
    }
    CHECK(combos>0);
    assets.combat.pack.data=(u8 *)index;assets.combat.pack.size=combos*16;
    index_section.type=PAL3_PERFORMANCE_INDEX_SECTION;index_section.stride=16;
    index_section.count=combos;index_section.size=combos*16;
    for(id=0;id<combos;++id) {
        u32 age,n,first=0xffffffffu;const pal3_performance_quad_t *quads;
        CHECK(pal3_performance_prepare(&assets,(u16)index[id*4])==1);
        for(age=0;age<index[id*4+1];++age) {
            u32 before;
            CHECK(pal3_performance_frame(age,&quads,&n)==1);++total_frames;total_quads+=n;
            if(n&&first==0xffffffffu)first=age;
            before=read_calls;CHECK(pal3_performance_frame(age,&quads,&n)==1);CHECK(read_calls==before);
        }
        CHECK(pal3_performance_frame(age,&quads,&n)==0);CHECK(first!=0xffffffffu);
        flip_offset=state.geometry_offset+state.frames[first].offset;state.loaded_age=0xffffffffu;
        CHECK(pal3_performance_frame(first,&quads,&n)==-1);flip_offset=0xffffffffu;
        CHECK(pal3_performance_frame(first,&quads,&n)==1);
        pal3_performance_release();CHECK(allocations==0);
        /* Metadata corruption is rejected before any frame is presented. */
        flip_offset=sizeof(pal3_pack_header_t)+7u*sizeof(pal3_pack_section_t)+32u;
        CHECK(pal3_performance_prepare(&assets,(u16)index[id*4])==-1);CHECK(allocations==0);
        flip_offset=0xffffffffu;
    }
    CHECK(maximum_read<=1048576u);CHECK(rendering()==0);CHECK(allocations==0);
    printf("performance checks=%u combos=%u frames=%u quads=%u max-read=%u\n",checks,combos,total_frames,total_quads,maximum_read);
    return 0;
}
