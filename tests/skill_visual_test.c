#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/pal3_skill_visual.h"
static const char *root;
static unsigned checks,reads,live,bytes,max_bytes,fail_allocation,allocations;
static int fail_read;
int pal3_combo_actor_prepare(pal3_asset_bundle_t *a,u16 combo){(void)a;(void)combo;return 0;}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{(void)p;(void)type;return 0;}
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
void *bda_memcpy(void *d,const void *s,bda_size_t n){return memcpy(d,s,n);}
void *bda_memset(void *d,int c,bda_size_t n){return memset(d,c,n);}
void *pal3_memory_alloc(u32 n)
{
    if(++allocations==fail_allocation)return 0;
    u32 *p=malloc(n+sizeof(u32));if(!p)return 0;
    *p=n;++live;bytes+=n;if(bytes>max_bytes)max_bytes=bytes;return p+1;
}
void pal3_memory_free(void *p){if(p){u32 *q=(u32 *)p-1;--live;bytes-=*q;free(q);}}
int pal3_asset_read_slice(const char *logical,u32 offset,void *out,u32 size,u32 *total)
{
    char path[1024];++reads;
    if(fail_read)return 0;
    if(!memcmp(logical,"A:\\PAL3\\retail\\effects\\",23))snprintf(path,sizeof(path),"%s/%s",root,logical+23);
    else if(!memcmp(logical,"A:\\PAL3\\retail\\battle\\",22))snprintf(path,sizeof(path),"%s/battle/%s",root,logical+22);
    else return 0;
    FILE *f=fopen(path,"rb");if(!f)return 0;
    fseek(f,0,SEEK_END);u32 n=(u32)ftell(f);
    if(total)*total=n;
    if(size>1048576u || offset>n || size>n-offset){fclose(f);return 0;}
    fseek(f,(long)offset,SEEK_SET);unsigned got=(unsigned)fread(out,1,size,f);fclose(f);return got==size;
}
int main(int argc,char **argv)
{
    const pal3_performance_quad_t *q;u32 count,before;
    CHECK(argc==2);root=argv[1];
    CHECK(pal3_skill_visual_prepare(0,100)==3);
    CHECK(bytes<1024u);CHECK(pal3_skill_visual_frame(0,0,&q,&count)==1 && !count);
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==1 && count==1 && q[0].color_argb==0xff00ff00u);
    before=reads;CHECK(pal3_skill_visual_frame(0,1,&q,&count)==1 && reads==before);
    CHECK(pal3_skill_visual_texture(0,0)->width==2u);
    CHECK(pal3_skill_visual_pixels(0)[0]==0xffffu && pal3_skill_visual_alpha(0)[0]==255);
    CHECK(!pal3_skill_visual_texture(0,1));
    CHECK(pal3_skill_visual_frame(0,2,&q,&count)==1 && !count);
    CHECK(pal3_skill_visual_frame(0,3,&q,&count)==0 && !count && !q);
    CHECK(pal3_skill_visual_prepare(1,101)==3);
    /* Group101 has eight MiB of geometry. Its live allocation is identical. */
    CHECK(bytes<2048u);CHECK(pal3_skill_visual_frame(1,1,&q,&count)==1 && count==1);
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==1 && count==1);
    pal3_skill_visual_release();CHECK(!live && !bytes);
    pal3_skill_actor_sample_t actor;pal3_combo_camera_pose_t camera;u32 start;
    CHECK(pal3_skill_visual_prepare(0,110)==3);
    CHECK(pal3_skill_actor_sample(0,1,0,3,&actor)==1 && actor.x_q16==65536 && actor.z_q16==2*65536 && actor.action==211);
    CHECK(pal3_skill_actor_native_frame(0,101,&actor)==1 && actor.frame==0 && actor.next_frame==1 && actor.fraction_q16==16384);
    CHECK(pal3_skill_actor_native_frame(0,102,&actor)==0);
    CHECK(pal3_skill_actor_sample(0,2,0,3,&actor)==0);
    CHECK(pal3_skill_actor_sample(0,1,1,3,&actor)==0);
    CHECK(pal3_skill_camera_sample(0,0,1,4,5,&camera)==0);
    CHECK(pal3_skill_camera_sample(0,1,1,4,5,&camera)==1 && camera.eye_x_q16==65*65536 && camera.eye_y_q16==65536);
    CHECK(pal3_skill_camera_sample(0,1,1,6,5,&camera)==-1);
    pal3_combo_camera_pose_t base={10*65536,0,20*65536,0,0,32767,0,32767,0,-32767,0,0};
    camera=(pal3_combo_camera_pose_t){65536,0,0,32767,0,0,0,32767,0,0,0,32767};
    CHECK(pal3_skill_camera_relative(&base,&camera)==1 && camera.eye_x_q16==10*65536 && camera.eye_z_q16==21*65536);
    CHECK(camera.right_z_q15==32767 && camera.forward_x_q15== -32767);
    CHECK(pal3_skill_visual_frame(0,2,&q,&count)==1 && !count);
    CHECK(pal3_skill_actor_weapon(0,1,0,3)[9]==5*65536);
    pal3_skill_visual_release();CHECK(!live && !bytes);
    for(u32 group=111;group<=117;++group) {
        CHECK(!pal3_skill_visual_prepare(0,group));CHECK(!live && !bytes);pal3_skill_visual_release();
    }
    for(u32 i=1;i<=10u;++i) {
        fail_allocation=allocations+i;
        CHECK(!pal3_skill_visual_prepare(0,110));CHECK(!live && !bytes);
        pal3_skill_visual_release();fail_allocation=0;
    }
    CHECK(pal3_skill_visual_prepare(0,120)==30 && !live);
    CHECK(!memcmp(pal3_skill_visual_movie(0,&start),"t102",5u) && start==2);
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==0 && !q && !count);
    CHECK(!pal3_skill_visual_movie(1,&start));pal3_skill_visual_release();
    for(u32 group=121;group<=122;++group) {
        CHECK(!pal3_skill_visual_prepare(0,group));CHECK(!live && !bytes);pal3_skill_visual_release();
    }
    CHECK(pal3_skill_visual_prepare(0,130)==3);
    CHECK(pal3_skill_actor_sample(0,1,0,3,&actor)==1 && actor.action==211);
    CHECK(pal3_skill_actor_weapon(0,1,0,3)[9]==5*65536);pal3_skill_visual_release();
    CHECK(!pal3_skill_visual_prepare(0,131) && !live && !bytes);pal3_skill_visual_release();
    for(u32 group=102;group<=107;++group) {
        CHECK(!pal3_skill_visual_prepare(0,group));CHECK(!live);
        before=reads;CHECK(!pal3_skill_visual_prepare(0,group) && reads==before);
        pal3_skill_visual_release();
    }
    for(u32 i=1;i<=6u;++i) {
        fail_allocation=allocations+i;
        CHECK(!pal3_skill_visual_prepare(0,100));CHECK(!live && !bytes);
        pal3_skill_visual_release();fail_allocation=0;
    }
    CHECK(pal3_skill_visual_prepare(0,108)==3);
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==-1 && !q && !count);
    pal3_skill_visual_release();CHECK(!live);
    CHECK(pal3_skill_visual_prepare(0,109)==3);
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==-1);
    pal3_skill_visual_release();CHECK(!live);
    CHECK(pal3_skill_visual_prepare(0,100)==3);fail_read=1;
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==-1);fail_read=0;
    CHECK(pal3_skill_visual_frame(0,1,&q,&count)==1 && count==1);
    pal3_skill_visual_release();CHECK(!live && !bytes);
    CHECK(!pal3_skill_visual_prepare(2,100));CHECK(!pal3_skill_visual_prepare(0,65535));
    CHECK(pal3_skill_visual_frame(2,0,&q,&count)==-1);
    printf("skill stream checks=%u peak_bytes=%u reads=%u; CRC, bounds, OOM and cleanup passed\n",checks,max_bytes,reads);
    return 0;
}
