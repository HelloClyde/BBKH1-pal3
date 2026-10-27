#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/combo_actor.c"
#include "../src/combo_weapon.c"

static unsigned checks, clip_count, ids[160], actions[160], loads;
static int missing, fail_load;
static pal3_actor_asset_t clips[160];
static pal3_actor_info_t infos[160];
static pal3_pack_section_t sections[6];
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{ unsigned i;(void)p;for(i=0;i<6;++i)if(sections[i].type==type)return sections+i;return NULL; }
const pal3_actor_asset_t *pal3_asset_find_actor_clip(const pal3_asset_bundle_t *a,u16 id,const char *name)
{ unsigned i,n=name[0]=='W'?0:(unsigned)strtoul(name+1,NULL,10);(void)a;if(missing)return NULL;
  for(i=0;i<clip_count;++i)if(ids[i]==id && actions[i]==n)return clips+i;
  return NULL; }
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(pal3_asset_bundle_t *a,u16 id,const char *name)
{ ++loads;return fail_load || !pal3_asset_find_actor_clip(a,id,name)?PAL3_ASSET_ERR_CONTENT:PAL3_ASSET_OK; }
static u32 read32(FILE *f) { u32 v=0;if(fread(&v,4,1,f)!=1)exit(2);return v; }
static void reference_point(const pal3_combo_blade_point_disk_t *p,
    const pal3_combo_bone_disk_t *bone,const pal3_combo_actor_pose_t *pose,u8 alpha,
    pal3_blade_vertex_t *v)
{
    long long l[3];unsigned axis;
    for(axis=0;axis<3;++axis)l[axis]=((long long)p->xyz_q16[0]*bone->matrix[axis]+(long long)p->xyz_q16[1]*bone->matrix[3+axis]+(long long)p->xyz_q16[2]*bone->matrix[6+axis])/65536+bone->matrix[9+axis];
    v->x_q16=pose->x_q16+(s32)((l[0]*pose->facing_z_q15+l[2]*pose->facing_x_q15)/32768);
    v->y_q16=pose->y_q16+(s32)l[1];
    v->z_q16=pose->z_q16+(s32)((-l[0]*pose->facing_x_q15+l[2]*pose->facing_z_q15)/32768);
    v->argb=(p->color&0xffffffu)|((u32)alpha<<24);
}
int main(int argc,char **argv)
{
    FILE *f;u32 i,j,n,total=0,base,body_count,save;u8 *data=NULL;
    const u32 stride[6]={32,56,8,20,16,8};
    pal3_asset_bundle_t assets;pal3_combo_actor_pose_t pose;
    pal3_actor_asset_t mesh;pal3_actor_info_t info;pal3_vec3_disk_t vertices[1536];
    const pal3_combo_bone_disk_t *bones;const pal3_combo_weapon_disk_t *weapons;
    const pal3_combo_blade_point_disk_t *points;const pal3_combo_blade_history_disk_t *history;
    CHECK(argc==2);f=fopen(argv[1],"rb");CHECK(f!=NULL);memset(&assets,0,sizeof(assets));
    for(i=0;i<6;++i){n=read32(f);data=realloc(data,total+n);CHECK(data!=NULL);
        CHECK(fread(data+total,1,n,f)==n);sections[i].type=0x7001au+i;
        sections[i].offset=total;sections[i].size=n;sections[i].stride=stride[i];sections[i].count=n/stride[i];total+=n;}
    assets.combat.pack.data=data;assets.combat.pack.size=total;
    body_count=read32(f);CHECK(body_count==68);
    for(i=0;i<body_count;++i){ids[i]=read32(f);actions[i]=read32(f);clips[i].duration_ticks=read32(f);clips[i].info=infos+i;
        CHECK(fread(infos+i,sizeof(*infos),1,f)==1);n=infos[i].vertex_count*infos[i].frame_count;
        clips[i].frames=malloc(n*sizeof(*vertices));CHECK(clips[i].frames!=NULL);
        CHECK(fread((void*)clips[i].frames,sizeof(*vertices),n,f)==n);}
    n=read32(f);CHECK(n==67);clip_count=body_count+n;
    for(i=body_count;i<clip_count;++i){ids[i]=read32(f);CHECK(fread(infos+i,sizeof(*infos),1,f)==1);
        clips[i].info=infos+i;clips[i].frames=malloc(infos[i].vertex_count*sizeof(*vertices));CHECK(clips[i].frames!=NULL);
        CHECK(fread((void*)clips[i].frames,sizeof(*vertices),infos[i].vertex_count,f)==infos[i].vertex_count);}
    fclose(f);bones=(const void*)(data+sections[1].offset);weapons=(const void*)(data+sections[2].offset);
    points=(const void*)(data+sections[3].offset);history=(const void*)(data+sections[4].offset);
    CHECK(sections[2].count==67);memset(&pose,0,sizeof(pose));pose.left_weapon=pose.right_weapon=1;
    /* Authored native frame timestamps, including interpolation between actual source meshes. */
    for(i=0;i<body_count;++i){const pal3_combo_frame_time_disk_t *times=(const void*)(data+sections[5].offset);
        u32 k=0,tick;while(k<sections[5].count && (times[k].actor!=ids[i] || times[k].action!=actions[i]))++k;
        CHECK(k<sections[5].count && times[k].tick==0 && times[k+1].frame==1);
        tick=times[k+1].tick/2;pose.actor=clips+i;
        CHECK(pal3_combo_actor_native_frame(&assets,(u16)ids[i],(u16)actions[i],(u32)(((unsigned long long)tick*65536+2400)/4800),infos[i].frame_count,&pose)==1);
        CHECK(pose.frame==0 && pose.next_frame==1 && pose.frame_fraction_q16>0 && pose.frame_fraction_q16<65536);
        CHECK(pal3_combo_actor_mesh(&pose,&mesh,&info,vertices,1536)==1);
        for(j=0;j<info.vertex_count;++j){const pal3_vec3_disk_t *a=clips[i].frames+j,*b=a+info.vertex_count;
            CHECK(vertices[j].x==a->x+((long long)b->x-a->x)*pose.frame_fraction_q16/65536);
            CHECK(vertices[j].y==a->y+((long long)b->y-a->y)*pose.frame_fraction_q16/65536);
            CHECK(vertices[j].z==a->z+((long long)b->z-a->z)*pose.frame_fraction_q16/65536);}
        CHECK(pal3_combo_actor_mesh(&pose,&mesh,&info,vertices,infos[i].vertex_count-1)==-1);
        CHECK(pal3_combo_actor_native_frame(&assets,(u16)ids[i],(u16)actions[i],100000000,infos[i].frame_count,&pose)==1);
        CHECK(pose.frame==infos[i].frame_count-1 && pose.next_frame==pose.frame && pose.frame_fraction_q16==0);
    }
    /* Every actual equipment appearance, transformed by original sampled export node. */
    for(i=0;i<sections[2].count;++i){const pal3_actor_asset_t *source=clips+body_count+i;
        const pal3_combo_bone_disk_t *bone=bones+(i%sections[1].count);
        CHECK(pal3_combo_weapon_prepare(&assets,weapons[i].item_id)==1);
        pose.action=bone->action;pose.clip_seconds_q16=(u32)(((unsigned long long)bone->tick*65536+2400)/4800);
        CHECK(pal3_combo_weapon_mesh(&assets,&pose,bone->actor_id,weapons[i].item_id,bone->hand,&mesh,&info,vertices,512)==1);
        CHECK(mesh.frames==vertices && info.frame_count==1 && info.vertex_count==source->info->vertex_count);
        for(j=0;j<info.vertex_count;++j){unsigned axis;const s16 *v=(const void*)(source->frames+j);const s16 *out=(const void*)(vertices+j);
            for(axis=0;axis<3;++axis){long long x=(long long)v[0]*bone->matrix[axis]+(long long)v[1]*bone->matrix[3+axis]+(long long)v[2]*bone->matrix[6+axis]+bone->matrix[9+axis];
                x/=65536;if(axis!=1)x=-x;CHECK(out[axis]==x);}}
        CHECK(pal3_combo_weapon_mesh(&assets,&pose,bone->actor_id,weapons[i].item_id,bone->hand,&mesh,&info,vertices,info.vertex_count-1)==-1);
    }
    CHECK(loads==67);CHECK(pal3_combo_weapon_prepare(&assets,0)==0);
    fail_load=1;CHECK(pal3_combo_weapon_prepare(&assets,weapons[0].item_id)==-1);fail_load=0;
    /* Every baked bone native clock must be exactly findable after disk Q16 encoding. */
    for(i=0;i<sections[1].count;++i){const pal3_combo_bone_disk_t *found=NULL;
        pose.action=bones[i].action;pose.clip_seconds_q16=(u32)(((unsigned long long)bones[i].tick*65536+2400)/4800);
        CHECK(pal3_combo_weapon_bone(&assets,&pose,bones[i].actor_id,bones[i].hand,&found)==1 && found==bones+i);}
    /* Compare both original strip triangles, every history group, both farthest formations.
     * The lookup uses actual Action samples and the original POL's authored colors/points. */
    base=0;
    for(i=0;i<sections[4].count;++i){const pal3_combo_blade_history_disk_t *r=history+i;
        const pal3_combo_blade_point_disk_t *p=points;const pal3_combo_bone_disk_t *bn,*bo;
        pal3_combo_actor_pose_t pn,po;pal3_blade_vertex_t triangle[3],expected[3];unsigned form;
        u32 item=0;
        for(j=0;j<sections[2].count;++j)if(weapons[j].model_id==p->model_id)item=weapons[j].item_id;
        CHECK(item!=0);
        if(i==0 || pal3_combo_blade_compare(history+i-1,r->combo,r->tick,r->actor,r->hand))base=i;
        CHECK(p->count>=2);
        for(form=1;form<=6;form+=5){u32 index=(i-base)*2*(p->count-1);
            CHECK(pal3_combo_actor_sample(&assets,r->combo,r->newer,r->actor,(u8)form,&pn)==1);
            CHECK(pal3_combo_actor_sample(&assets,r->combo,r->older,r->actor,(u8)form,&po)==1);
            CHECK(pal3_combo_weapon_bone(&assets,&pn,r->actor,r->hand,&bn)==1);
            CHECK(pal3_combo_weapon_bone(&assets,&po,r->actor,r->hand,&bo)==1);
            reference_point(p,bn,&pn,r->newer_alpha,expected);reference_point(p+1,bo,&po,r->older_alpha,expected+1);reference_point(p,bo,&po,r->older_alpha,expected+2);
            CHECK(pal3_combo_weapon_trail(&assets,r->combo,r->tick,r->actor,(u8)form,item,r->hand,index,triangle)==1);
            CHECK(memcmp(triangle,expected,sizeof(triangle))==0);
            reference_point(p+1,bn,&pn,r->newer_alpha,expected+1);reference_point(p+1,bo,&po,r->older_alpha,expected+2);
            CHECK(pal3_combo_weapon_trail(&assets,r->combo,r->tick,r->actor,(u8)form,item,r->hand,index+1,triangle)==1);
            CHECK(memcmp(triangle,expected,sizeof(triangle))==0);
        }
    }
    CHECK(sections[4].count>1000);
    CHECK(pal3_combo_weapon_trail(&assets,501,0,101,1,0,0,0,NULL)==-1);
    pose.left_weapon=pose.right_weapon=0;
    CHECK(pal3_combo_weapon_mesh(&assets,&pose,101,weapons[0].item_id,0,&mesh,&info,vertices,512)==0);
    pose.right_weapon=1;pose.action=bones[0].action;pose.clip_seconds_q16=(u32)(((unsigned long long)bones[0].tick*65536+2400)/4800);
    missing=1;CHECK(pal3_combo_weapon_mesh(&assets,&pose,bones[0].actor_id,weapons[0].item_id,bones[0].hand,&mesh,&info,vertices,512)==-1);missing=0;
    save=sections[1].stride;--sections[1].stride;
    CHECK(pal3_combo_weapon_mesh(&assets,&pose,bones[0].actor_id,weapons[0].item_id,bones[0].hand,&mesh,&info,vertices,512)==-1);sections[1].stride=save;
    save=sections[1].count;++sections[1].count;
    CHECK(pal3_combo_weapon_mesh(&assets,&pose,bones[0].actor_id,weapons[0].item_id,bones[0].hand,&mesh,&info,vertices,512)==-1);sections[1].count=save;
    save=sections[1].offset;sections[1].offset=total;
    CHECK(pal3_combo_weapon_mesh(&assets,&pose,bones[0].actor_id,weapons[0].item_id,bones[0].hand,&mesh,&info,vertices,512)==-1);sections[1].offset=save;
    for(i=0;i<clip_count;++i)free((void*)clips[i].frames);
    free(data);
    printf("combo weapon checks=%u bones=%u history=%u\n",checks,sections[1].count,sections[4].count);return 0;
}
