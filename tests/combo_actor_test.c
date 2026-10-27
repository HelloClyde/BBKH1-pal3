#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/combo_actor.c"

static unsigned checks, loads;
static int fail_load, missing_clip;
static pal3_pack_section_t section;
static pal3_actor_asset_t clips[100];
static pal3_actor_info_t infos[100];
static unsigned ids[100], actions[100], clip_count;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)

const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *pack, u32 type)
{ (void)pack; return type == section.type ? &section : NULL; }
const pal3_actor_asset_t *pal3_asset_find_actor_clip(const pal3_asset_bundle_t *bundle,
                                                   u16 id, const char *name)
{
    unsigned i, action = (unsigned)strtoul(name + 1, NULL, 10);
    (void)bundle;
    if (missing_clip) return NULL;
    for (i = 0; i < clip_count; ++i)
        if (ids[i] == id && actions[i] == action) return clips + i;
    return NULL;
}
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(pal3_asset_bundle_t *bundle,
                                                     u16 id, const char *name)
{
    ++loads;
    return fail_load || !pal3_asset_find_actor_clip(bundle,id,name)
        ? PAL3_ASSET_ERR_CONTENT : PAL3_ASSET_OK;
}

int main(int argc, char **argv)
{
    FILE *file;
    long size;
    pal3_asset_bundle_t assets;
    pal3_combo_actor_pose_t pose;
    pal3_combo_actor_sample_disk_t *rows;
    u32 i, j, saved;
    char action_name[8];
    CHECK(argc == 3);
    memset(&assets,0,sizeof(assets));
    file=fopen(argv[1],"rb"); CHECK(file != NULL);
    fseek(file,0,SEEK_END); size=ftell(file); rewind(file); CHECK(size > 0);
    assets.combat.pack.data=malloc((size_t)size); CHECK(assets.combat.pack.data != NULL);
    CHECK(fread(assets.combat.pack.data,1,(size_t)size,file)==(size_t)size); fclose(file);
    assets.combat.pack.size=(u32)size;
    section.type=PAL3_COMBO_ACTOR_SECTION; section.offset=0; section.size=(u32)size;
    section.stride=32; section.count=(u32)size/32;
    rows=(pal3_combo_actor_sample_disk_t *)assets.combat.pack.data;
    file=fopen(argv[2],"r"); CHECK(file != NULL);
    while (clip_count < 100 && fscanf(file,"%u %u %u %u", &ids[clip_count],
           &actions[clip_count],&infos[clip_count].frame_count,&clips[clip_count].duration_ticks)==4) {
        clips[clip_count].info=infos+clip_count; ++clip_count;
    }
    fclose(file); CHECK(clip_count==68);
    for (i=501; i<=510; ++i) {
        loads=0; CHECK(pal3_combo_actor_prepare(&assets,(u16)i)==1); CHECK(loads>5 && loads<40);
    }
    /* Every sampled role and action: no party-index or slot-3/4 mixup. */
    for (i=0;i<section.count;++i) {
        const pal3_combo_actor_sample_disk_t *r=rows+i;
        CHECK(pal3_combo_actor_sample(&assets,r->combo_id,r->tick,r->actor_id,r->formation,&pose)==1);
        CHECK(pose.x_q16==r->x_q16 && pose.y_q16==r->y_q16 && pose.z_q16==r->z_q16);
        CHECK(pose.alpha==r->alpha && pose.action==r->action);
        CHECK(pose.facing_x_q15==r->facing_x_q15 && pose.facing_z_q15==r->facing_z_q15);
        CHECK(pose.frame < pose.actor->info->frame_count);
        CHECK(pose.left_weapon==r->left_weapon && pose.right_weapon==r->right_weapon);
    }
    CHECK(pal3_combo_actor_sample(&assets,501,0,104,5,&pose)==1 && pose.action==4);
    CHECK(pal3_combo_actor_sample(&assets,501,1,104,5,&pose)==1 && pose.action==4);
    CHECK(pal3_combo_actor_sample(&assets,501,3,104,5,&pose)==1 && pose.action==4);
    CHECK(pal3_combo_actor_sample(&assets,501,4,104,5,&pose)==1 && pose.action==5011);
    CHECK(pal3_combo_actor_sample(&assets,501,0,101,3,&pose)==1 && pose.action==4);
    CHECK(pal3_combo_actor_sample(&assets,501,1000000,101,3,&pose)==1);
    CHECK(pose.frame==pose.actor->info->frame_count-1u);
    CHECK(pal3_combo_actor_sample(&assets,500,0,101,3,&pose)==0);
    CHECK(pal3_combo_actor_sample(&assets,501,0,200,1,&pose)==0);
    CHECK(pal3_combo_actor_sample(&assets,501,0,101,3,NULL)==-1);
    for (j=1;j<=5556;j+=7) {
        pal3_combo_actor_name((u16)j,action_name);
        CHECK(action_name[0]=='Z' && strtoul(action_name+1,NULL,10)==j);
    }
    missing_clip=1; CHECK(pal3_combo_actor_sample(&assets,501,0,101,3,&pose)==-1); missing_clip=0;
    fail_load=1; CHECK(pal3_combo_actor_prepare(&assets,501)==-1); fail_load=0;
    section.stride=31; CHECK(pal3_combo_actor_sample(&assets,501,0,101,3,&pose)==-1); section.stride=32;
    ++section.count; CHECK(pal3_combo_actor_prepare(&assets,501)==-1); --section.count;
    --assets.combat.pack.size; CHECK(pal3_combo_actor_sample(&assets,501,0,101,3,&pose)==-1); ++assets.combat.pack.size;
    saved=rows[0].actor_id; rows[0].actor_id=104;
    CHECK(pal3_combo_actor_prepare(&assets,501)==-1);
    CHECK(pal3_combo_actor_sample(&assets,501,0,101,1,&pose)==-1); rows[0].actor_id=(u16)saved;
    rows[0].formation=0; CHECK(pal3_combo_actor_prepare(&assets,501)==-1); rows[0].formation=1;
    saved=section.type; section.type=0; CHECK(pal3_combo_actor_prepare(&assets,501)==0); section.type=saved;
    free(assets.combat.pack.data);
    printf("combo actor checks=%u\n",checks);
    return 0;
}
