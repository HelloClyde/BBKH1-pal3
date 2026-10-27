/* Diagnostic: draw the real actor rasterizer against a neutral, square-pixel
 * camera. Input is a decoded/canonical P3A, never a generated replacement mesh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
s32 pal3_div_s64_s32(long long n,s32 d){return (s32)(n/d);}
static pal3_game_t game;
int main(int argc,char **argv)
{
    if(argc!=3)return 2;
    FILE *f=fopen(argv[1],"rb");if(!f)return 3;
    fseek(f,0,SEEK_END);long bytes=ftell(f);rewind(f);
    unsigned char *raw=malloc(bytes);if(!raw || fread(raw,1,bytes,f)!=(size_t)bytes)return 4;fclose(f);
    const pal3_pack_header_t *h=(void*)raw;
    if(h->magic!=PAL3_MAGIC_ACTOR || h->file_size!=(u32)bytes)return 5;
    const pal3_pack_section_t *s=(void*)(raw+h->section_table_offset);
    pal3_actor_asset_t a={0};
    for(u32 i=0;i<h->section_count;++i){
        if(s[i].offset>h->file_size || s[i].size>h->file_size-s[i].offset)return 6;
        const void *p=raw+s[i].offset;
        if(s[i].type==PAL3_SECTION_ACTOR_INFO)a.info=p;
        else if(s[i].type==PAL3_SECTION_ACTOR_FRAMES)a.frames=p;
        else if(s[i].type==PAL3_SECTION_ACTOR_TRIANGLES)a.triangles=p;
        else if(s[i].type==PAL3_SECTION_ACTOR_TEXTURE)a.texture=p;
    }
    if(!a.info || !a.frames || !a.triangles || !a.texture)return 7;
    pal3_renderer_t r={0};r.pixels=calloc(PAL3_FRAME_PIXELS,2);r.depth=malloc(PAL3_FRAME_BYTES);
    r.actor_point_capacity=a.info->vertex_count;r.actor_points=calloc(a.info->vertex_count,sizeof(pal3_screen_point_t));
    if(!r.pixels || !r.depth || !r.actor_points)return 8;
    game.camera_mode=PAL3_CAMERA_SCRIPT;game.camera_eye_y_q16=38*65536;game.camera_eye_z_q16=-500*65536;
    game.camera_right_x_q15=32767;game.camera_up_y_q15=32767;game.camera_forward_z_q15=32767;
    pal3_scene_info_t info={0};info.focal_length=PAL3_RETAIL_FOCAL_LENGTH;info.screen_center_y=136;
    const s16 facing[8][2]={{0,-32767},{23170,-23170},{32767,0},{23170,23170},
        {0,32767},{-23170,23170},{-32767,0},{-23170,-23170}};
    for(u32 view=0;view<8;++view){
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){r.pixels[i]=0x4208;r.depth[i]=65535;}
        pal3_draw_actor(&r,&info,&a,0,&game,0,0,0,facing[view][0],facing[view][1],256,0,255);
#if defined(PAL3_NORMALIZED_ACTOR_FACING) && PAL3_NORMALIZED_ACTOR_FACING
        if((view&1u)==0u){
            /* A short path direction can remain after stopping. Its magnitude
             * must have no effect on any standing-pose pixel or depth. */
            u16 *reference=malloc(PAL3_FRAME_BYTES),*zref=malloc(PAL3_FRAME_BYTES);
            if(!reference || !zref)return 10;
            memcpy(reference,r.pixels,PAL3_FRAME_BYTES);memcpy(zref,r.depth,PAL3_FRAME_BYTES);
            for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){r.pixels[i]=0x4208;r.depth[i]=65535;}
            pal3_draw_actor(&r,&info,&a,0,&game,0,0,0,facing[view][0]/4,facing[view][1]/4,256,0,255);
            if(memcmp(reference,r.pixels,PAL3_FRAME_BYTES) || memcmp(zref,r.depth,PAL3_FRAME_BYTES))return 11;
            free(zref);free(reference);
        }
#endif
        int l=480,t=272,rr=-1,b=-1;
        for(int y=0;y<272;++y)for(int x=0;x<480;++x)if(r.depth[y*480+x]!=65535){
            if(x<l)l=x;if(x>rr)rr=x;if(y<t)t=y;if(y>b)b=y;}
        char name[1024];snprintf(name,sizeof name,"%s-%u.rgb565",argv[2],view);
        f=fopen(name,"wb");if(!f || fwrite(r.pixels,1,PAL3_FRAME_BYTES,f)!=PAL3_FRAME_BYTES)return 9;fclose(f);
        printf("%u %d %d %d %d\n",view,l,t,rr,b);
    }
    free(r.actor_points);free(r.depth);free(r.pixels);free(raw);return 0;
}
