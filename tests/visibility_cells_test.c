/* Host-only comparison of baked cells with the actual former BVH traversal. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_SECTOR_BVH 1
#define PAL3_PRECOMPUTED_VISIBILITY 1
#ifndef PAL3_VISIBILITY_TEST_RENDERER
#error Run tools/visibility_experiment.py test to prepare the experimental renderer
#endif
#include PAL3_VISIBILITY_TEST_RENDERER
static const char *visibility_file;static u32 seed=19u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"visibility line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_alloc(bda_size_t n){return malloc(n);}
void bda_free(void *p){free(p);}
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
static void load(pal3_pack_t *p,const char *path)
{
    FILE *f=fopen(path,"rb");CHECK(f);fseek(f,0,SEEK_END);p->size=(u32)ftell(f);rewind(f);
    p->data=pal3_memory_alloc(p->size);CHECK(p->data);
    CHECK(fread(p->data,1,p->size,f)==p->size);fclose(f);
    p->header=(const void *)p->data;p->sections=(const void *)(p->data+p->header->section_table_offset);
}
pal3_asset_result_t pal3_pack_load(pal3_pack_t *p,const char *path,u32 magic)
{
    static const char prefix[]="A:\\PAL3\\visibility\\";
    CHECK(!memcmp(path,prefix,sizeof(prefix)-1u));load(p,visibility_file);CHECK(p->header->magic==magic);return PAL3_ASSET_OK;
}
void pal3_pack_unload(pal3_pack_t *p){pal3_memory_free(p->data);memset(p,0,sizeof(*p));}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{for(u32 i=0;i<p->header->section_count;++i)if(p->sections[i].type==type)return &p->sections[i];return 0;}
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
int main(int argc,char **argv)
{
    CHECK(argc==3);visibility_file=argv[2];pal3_scene_asset_t scene={0};pal3_map_geometry_t geometry={0};
    static pal3_game_t game;game.camera_mode=PAL3_CAMERA_SCRIPT;load(&scene.pack,argv[1]);
    const pal3_pack_section_t *s=pal3_pack_find_section(&scene.pack,PAL3_SECTION_SCENE_INFO);
    scene.info=(const void *)(scene.pack.data+s->offset);
    s=pal3_pack_find_section(&scene.pack,PAL3_SECTION_SCENE_SECTORS);scene.sectors=(const void *)(scene.pack.data+s->offset);scene.sector_count=s->count;
    pal3_sector_bvh_t *b=pal3_sector_bvh_build(&geometry,&scene);CHECK(b && b->visibility_meta && pal3_visibility_stats[0]==1u && !pal3_visibility_stats[1]);
    const u32 *m=b->visibility_meta;u8 *reference=malloc(scene.sector_count);CHECK(reference);
    for(u32 trial=0;trial<20000u;++trial){
        pal3_accel_camera_t camera;u32 view=next()%32u;const s32 *v=b->visibility_views+view*27u;
        camera.eye[0]=(s32)m[6]+(s32)(next()%(m[9]*512u));
        camera.eye[1]=128+(s32)(next()%512u);camera.eye[2]=(s32)m[7]+(s32)(next()%(m[10]*512u));
        for(u32 i=0;i<9u;++i){
            camera.basis[i]=trial%3u==0u ? v[i]:trial%3u==1u ? v[9u+i]:v[18u+i];
            if(trial%5u==0u)camera.basis[i]=v[9u+i]+(s32)(next()%(u32)(v[18u+i]-v[9u+i]+1));
        }
        const u8 *row=pal3_visibility_row(b,&scene,&game,&camera);
        memset(b->mask,0,scene.sector_count);pal3_sector_bvh_visit(b,0u,&scene,&game,&camera,0);
        memcpy(reference,b->mask,scene.sector_count);
        memset(b->mask,0,scene.sector_count);pal3_sector_bvh_visit(b,0u,&scene,&game,&camera,row);
        CHECK(!memcmp(reference,b->mask,scene.sector_count));
    }
    CHECK(pal3_visibility_stats[2]>10000u && pal3_visibility_stats[4]>0u);
    pal3_accel_camera_t outside={0};outside.eye[1]=127;
    CHECK(!pal3_visibility_row(b,&scene,&game,&outside));
    outside.eye[1]=640;CHECK(!pal3_visibility_row(b,&scene,&game,&outside));
    free(reference);pal3_sector_bvh_destroy(b);
    memset(&geometry,0,sizeof(geometry));
    ((pal3_pack_header_t *)scene.pack.data)->payload_crc32^=1u;
    b=pal3_sector_bvh_build(&geometry,&scene);
    CHECK(b && !b->visibility_meta && !b->visibility.data && pal3_visibility_stats[1]==1u);
    pal3_sector_bvh_destroy(b);pal3_pack_unload(&scene.pack);
    CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees());
    printf("visibility: %u checks; used=%u rejected=%u invalid=%u; old/new masks identical\n",checks,
        pal3_visibility_stats[2],pal3_visibility_stats[4],pal3_visibility_stats[1]);return 0;
}
