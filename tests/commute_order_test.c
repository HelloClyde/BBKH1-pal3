#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_TILE_UV_UNROLL 4
#define PAL3_COMMUTE_ORDER 1
#include "../src/renderer.c"
static u16 texture[2][16384],pixels[PAL3_FRAME_PIXELS],depth[PAL3_FRAME_PIXELS];
static u16 expected[PAL3_FRAME_PIXELS],expected_z[PAL3_FRAME_PIXELS];
static u32 seed=0x3403a91u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"commute line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static u32 visit_order[3],visit_count;
static void visit_half(pal3_renderer_t *r,s32 start,s32 end,s32 left,s32 right,s32 ls,s32 rs,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 oy,const u16 *tex,u32 size)
{(void)r;(void)start;(void)end;(void)left;(void)right;(void)ls;(void)rs;(void)dx;(void)dy;(void)oy;(void)tex;(void)size;visit_order[visit_count++]=(u32)base[0];}
static void check_bounds(const pal3_commute_half_t *p)
{
    pal3_commute_half_t b=*p;int valid=pal3_commute_bounds(&b);
    if(valid<0)return;
    s32 start=p->start<0?0:p->start,end=p->end>pal3_view_height?pal3_view_height:p->end;
    u32 left=(u32)p->left+(u32)p->left_step*(u32)(start-p->start);
    u32 right=(u32)p->right+(u32)p->right_step*(u32)(start-p->start);
    for(s32 y=start;y<end;++y){
        s32 x0=(s32)left>>16,x1=(s32)right>>16;
        if(x0<0)x0=0;if(x1>pal3_view_width)x1=pal3_view_width;
        for(s32 x=x0;x<x1;++x){
            u32 raw=(u32)p->base[0]+(u32)p->dy[0]*(u32)(y-p->origin_y)+(u32)p->dx[0]*(u32)x;
            u32 z=(u32)((s32)raw>>16);
            CHECK(valid==1 && x>=b.x0 && x<=b.x1 && y>=b.y0 && y<=b.y1 && z>=b.z0 && z<=b.z1);
        }
        left+=(u32)p->left_step;right+=(u32)p->right_step;
    }
}
int main(void)
{
    pal3_renderer_t r={0},ref={0};r.pixels=pixels;r.depth=depth;ref.pixels=expected;ref.depth=expected_z;
    for(u32 i=0;i<16384u;++i){texture[0][i]=(u16)next();texture[1][i]=i%5?texture[0][i]:PAL3_ALPHA_KEY_RGB565;}
    pal3_world_planar=1;
    for(u32 trial=0;trial<120u;++trial){
        pal3_view_width=trial%9?480:319;pal3_view_height=trial%9?272:201;
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=expected[i]=(u16)next();depth[i]=expected_z[i]=trial%3?(u16)next():65535u;}
        pal3_commute_begin(&r);
        for(u32 i=0;i<400u;++i){
            pal3_commute_half_t p={0};
            p.start=(s32)(next()%300u)-40;p.end=p.start+1+(s32)(next()%120u);
            p.left=((s32)(next()%450u)-30)*65536;p.right=p.left+(s32)(next()%200u+1u)*65536;
            p.left_step=(s32)(next()%131072u)-65536;p.right_step=(s32)(next()%131072u)-65536;
            p.origin_y=p.start;
            for(u32 k=0;k<3u;++k){p.base[k]=(s32)next();p.dx[k]=(s32)(next()%131072u)-65536;p.dy[k]=(s32)(next()%131072u)-65536;}
            p.base[0]=((s32)(next()%800u)+100)*65536;
            if(i%17==0)p.base[0]=(s32)next();
            if(i%19==0){p.left_step=(s32)next();p.right_step=(s32)next();}
            if(i%23==0){p.dx[0]=(s32)next();p.dy[0]=(s32)next();}
            p.size=i&1?64:128;p.texture=texture[i%3==0];
            p.draw=i%3==0?pal3_plane_half:p.size==64?pal3_plane_half_tiled_uv64:pal3_plane_half_tiled_uv128;
            check_bounds(&p);
            pal3_commute_submit(&r,p.draw,p.start,p.end,p.left,p.right,p.left_step,p.right_step,p.base,p.dx,p.dy,p.origin_y,p.texture,p.size);
            p.draw(&ref,p.start,p.end,p.left,p.right,p.left_step,p.right_step,p.base,p.dx,p.dy,p.origin_y,p.texture,p.size);
            /* A blended nonplanar primitive is an ordering barrier. */
            if(i%37==0){
                pal3_map_tiled_texture=0;
                pal3_raster_vertex_t a={10,10,100,0,0},b={120,50,110,2048,0},c={40,180,90,0,2048};
                pal3_draw_triangle(&r,a,b,c,texture[1],64u,128u);
                pal3_draw_triangle(&ref,a,b,c,texture[1],64u,128u);
            }
        }
        pal3_commute_end();
        CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
        CHECK(!pal3_commute_owner && !pal3_commute_used);
    }
    /* Equal depth keeps the first texel, including an exact adjacent Z16
     * boundary and same-Z but different fractional parts. */
    pal3_view_width=480;pal3_view_height=272;
    for(u32 i=0;i<16384u;++i){texture[0][i]=0x1111;texture[1][i]=0x2222;}
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=expected[i]=0;depth[i]=expected_z[i]=65535;}
    s32 b[3]={100*65536+65535,0,0},zero[3]={0};pal3_commute_begin(&r);
    for(u32 i=0;i<2u;++i){
        b[0]=100*65536+(i?0:65535);
        pal3_commute_submit(&r,pal3_plane_half,10,20,10*65536,50*65536,0,0,b,zero,zero,10,texture[i%2],64);
        pal3_plane_half(&ref,10,20,10*65536,50*65536,0,0,b,zero,zero,10,texture[i%2],64);
    }
    pal3_commute_end();CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
    CHECK(pixels[10*480+10]==0x1111 && depth[10*480+10]==100);
    /* The overlap relation is not a sort comparator: C may cross B but
     * must stop after A, even though its minimum Z is smaller than both. */
    pal3_commute_begin(&r);pal3_commute_used=3;
    for(u32 i=0;i<3;++i){pal3_commute_half_t *p=&pal3_commute_halves[i];memset(p,0,sizeof(*p));p->draw=visit_half;p->base[0]=(s32)i;p->x1=20;p->y1=20;}
    pal3_commute_halves[0].z0=10;pal3_commute_halves[0].z1=20;
    pal3_commute_halves[1].z0=15;pal3_commute_halves[1].z1=30;
    pal3_commute_halves[2].z0=5;pal3_commute_halves[2].z1=12;
    pal3_commute_end();
#if defined(PAL3_COMMUTE_CULL_ONLY) && PAL3_COMMUTE_CULL_ONLY
    CHECK(visit_count==3 && visit_order[0]==0 && visit_order[1]==1 && visit_order[2]==2);
#else
    CHECK(visit_count==3 && visit_order[0]==0 && visit_order[1]==2 && visit_order[2]==1);
#endif
#if defined(PAL3_COMMUTE_PLANE_PROOF) && PAL3_COMMUTE_PLANE_PROOF
    pal3_commute_half_t pa={0},pb={0};
    pa.start=pb.start=0;pa.end=pb.end=30;pa.right=pb.right=100*65536;
    pa.base[0]=100*65536;pb.base[0]=101*65536;pa.dx[0]=pb.dx[0]=65536;
    CHECK(pal3_commute_bounds(&pa)==1 && pal3_commute_bounds(&pb)==1 && pa.z1>=pb.z0);
    CHECK(pal3_commute_planes_separate(&pa,&pb) && pal3_commute_planes_separate(&pb,&pa));
    pb.base[0]=pa.base[0]+65535;CHECK(pal3_commute_bounds(&pb)==1 && !pal3_commute_planes_separate(&pa,&pb));
    pb.base[0]=200*65536;pb.dx[0]=-65536;CHECK(pal3_commute_bounds(&pb)==1 && !pal3_commute_planes_separate(&pa,&pb));
#endif
    u32 flushes=pal3_commute_stats[3];pal3_commute_begin(&r);
    for(u32 i=0;i<400u;++i){
        b[0]=(900-(s32)i)*65536;
        pal3_commute_submit(&r,pal3_plane_half,30,50,0,200*65536,0,0,b,zero,zero,30,texture[i%2],64);
        pal3_plane_half(&ref,30,50,0,200*65536,0,0,b,zero,zero,30,texture[i%2],64);
    }
    pal3_commute_end();CHECK(pal3_commute_stats[3]-flushes==(400u+PAL3_COMMUTE_CAPACITY-1u)/PAL3_COMMUTE_CAPACITY);
    CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
    CHECK(pal3_commute_stats[7]>0 && pal3_commute_stats[8]>0);
#if defined(PAL3_COMMUTE_CULL_ONLY) && PAL3_COMMUTE_CULL_ONLY
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=expected[i]=0;depth[i]=expected_z[i]=65535;}
    u32 hidden_before=pal3_commute_cull_stats[2];
    pal3_commute_begin(&r);
    b[0]=800*65536;
    pal3_commute_submit(&r,pal3_plane_half,100,110,20*65536,70*65536,0,0,b,zero,zero,0,texture[0],64);
    pal3_plane_half(&ref,100,110,20*65536,70*65536,0,0,b,zero,zero,0,texture[0],64);
    b[0]=700*65536;
    pal3_commute_submit(&r,pal3_plane_half_tiled_uv64,90,120,10*65536,80*65536,0,0,b,zero,zero,0,texture[1],64);
    pal3_plane_half_tiled_uv64(&ref,90,120,10*65536,80*65536,0,0,b,zero,zero,0,texture[1],64);
    pal3_commute_end();CHECK(pal3_commute_cull_stats[2]>hidden_before);
    CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
    static const u32 permutations[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
    const u16 initial[3]={65535,50,150};
    for(u32 mode=0;mode<3;++mode)for(u32 perm=0;perm<6;++perm){
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=expected[i]=0x3333;depth[i]=expected_z[i]=initial[mode];}
        hidden_before=pal3_commute_cull_stats[2];pal3_commute_begin(&r);
        for(u32 step=0;step<3;++step){
            u32 id=permutations[perm][step];b[0]=(300-100*(s32)id)*65536;
            pal3_commute_submit(&r,pal3_plane_half_tiled_uv64,100,120,20*65536,70*65536,0,0,b,zero,zero,0,texture[id%2],64);
            pal3_plane_half_tiled_uv64(&ref,100,120,20*65536,70*65536,0,0,b,zero,zero,0,texture[id%2],64);
        }
        pal3_commute_end();CHECK(pal3_commute_cull_stats[2]-hidden_before==2);
        CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
        CHECK(depth[100*480+20]==(mode==1?50:100) && pixels[100*480+20]==(mode==1?0x3333:0x1111));
    }
    /* Equal-Z opaque surfaces must retain the first color, and a completely
     * transparent color-key surface must never become an occluder. */
    for(u32 mode=0;mode<2;++mode){
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=expected[i]=0;depth[i]=expected_z[i]=65535;}
        if(mode)for(u32 i=0;i<16384;++i)texture[1][i]=PAL3_ALPHA_KEY_RGB565;
        hidden_before=pal3_commute_cull_stats[2];pal3_commute_begin(&r);
        for(u32 id=0;id<2;++id){
            b[0]=(100-50*(s32)(mode&&id))*65536;
            pal3_commute_draw_t fn=mode&&id?pal3_plane_half:pal3_plane_half_tiled_uv64;
            pal3_commute_submit(&r,fn,100,120,20*65536,70*65536,0,0,b,zero,zero,0,texture[id],64);
            fn(&ref,100,120,20*65536,70*65536,0,0,b,zero,zero,0,texture[id],64);
        }
        pal3_commute_end();CHECK(pal3_commute_cull_stats[2]==hidden_before);
        CHECK(!memcmp(pixels,expected,sizeof(pixels)) && !memcmp(depth,expected_z,sizeof(depth)));
        CHECK(depth[100*480+20]==100 && pixels[100*480+20]==0x1111);
    }
    puts("cull: 21 additional full-buffer dominance-chain, initial-depth, equal-Z and transparency checks passed");
#else
    CHECK(pal3_commute_stats[6]>0);
#endif
    printf("commute: %u checks, 122 complete color/depth comparisons, %u swaps, %u unsafe fallbacks passed\n",checks,pal3_commute_stats[6],pal3_commute_stats[7]);return 0;
}
