#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_TILE_UV_UNROLL 4
#define PAL3_COMMUTE_ORDER 1
#define PAL3_COMMUTE_PARTIAL 1
#include "../src/renderer.c"
static u8 visited[PAL3_FRAME_PIXELS];
static u16 colors[PAL3_FRAME_PIXELS],depths[PAL3_FRAME_PIXELS],reference[PAL3_FRAME_PIXELS],reference_z[PAL3_FRAME_PIXELS];
static u16 textures[3][16384];
static u32 seed=0x43e12ad9u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"partial line %d: %s, seed=%u\n",__LINE__,#c,seed);exit(1);}}while(0)
static u32 next(void){seed=1664525u*seed+1013904223u;return seed;}
static void mark(pal3_renderer_t *r,s32 start,s32 end,s32 left,s32 right,s32 ls,s32 rs,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 oy,const u16 *tex,u32 size)
{
    (void)r;(void)base;(void)dx;(void)dy;(void)oy;(void)tex;(void)size;
    for(s32 y=start;y<end;++y){s32 x0=left>>16,x1=right>>16;if(x0<0)x0=0;if(x1>pal3_view_width)x1=pal3_view_width;
        for(s32 x=x0;x<x1;++x)++visited[y*480+x];
        left=(s32)((u32)left+(u32)ls);right=(s32)((u32)right+(u32)rs);}
}
static int covered(const pal3_commute_half_t *p,s32 x,s32 y)
{
    if(y<p->start || y>=p->end)return 0;
    s32 l=pal3_partial_edge(p->left,p->left_step,y,p->start)>>16;
    s32 r=pal3_partial_edge(p->right,p->right_step,y,p->start)>>16;
    return x>=l && x<r;
}
static pal3_commute_half_t random_half(void)
{
    pal3_commute_half_t p={0};
    p.start=(s32)(next()%180)-50;p.end=p.start+1+(s32)(next()%230);
    p.left=(s32)(next()%42000000u)-6000000;p.right=p.left+(s32)(next()%20000000u);
    p.left_step=(s32)(next()%700000u)-350000;p.right_step=(s32)(next()%700000u)-350000;
    p.origin_y=p.start;
    p.base[0]=1200*65536;
    p.dx[0]=(s32)(next()%4001)-2000;p.dy[0]=(s32)(next()%4001)-2000;
    for(u32 k=1;k<3;++k){p.base[k]=(s32)next();p.dx[k]=(s32)next();p.dy[k]=(s32)next();}
    p.draw=mark;p.size=64;return p;
}
static void original(pal3_renderer_t *r,const pal3_commute_half_t *p)
{p->draw(r,p->start,p->end,p->left,p->right,p->left_step,p->right_step,p->base,p->dx,p->dy,p->origin_y,p->texture,p->size);}
static void submit(pal3_renderer_t *r,const pal3_commute_half_t *p)
{pal3_commute_submit(r,p->draw,p->start,p->end,p->left,p->right,p->left_step,p->right_step,p->base,p->dx,p->dy,p->origin_y,p->texture,p->size);}
static void initialize(u32 mode)
{
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){colors[i]=reference[i]=(u16)next();depths[i]=reference_z[i]=mode?(u16)next():65535;}
}
int main(void)
{
    pal3_renderer_t out={0},ref={0};out.pixels=colors;out.depth=depths;ref.pixels=reference;ref.depth=reference_z;
    pal3_world_planar=1;pal3_commute_owner=&out;
    for(u32 i=0;i<16384;++i){textures[0][i]=(u16)next();textures[1][i]=(u16)next();textures[2][i]=i%5?(u16)next():PAL3_ALPHA_KEY_RGB565;}
    u32 cases=0;
    for(u32 attempt=0;cases<1200;++attempt){
        CHECK(attempt<100000);
        pal3_commute_half_t b=random_half(),f=random_half();
        if(pal3_commute_bounds(&b)!=1 || pal3_commute_bounds(&f)!=1 || b.y0>f.y1 || f.y0>b.y1)continue;
        memset(visited,0,sizeof(visited));pal3_partial_draw(&b,&f);
        u32 score=0u;s32 y0=b.y0>f.y0?b.y0:f.y0,y1=b.y1<f.y1?b.y1:f.y1;
        for(s32 y=0;y<272;++y){u32 width=0u;
            for(s32 x=0;x<480;++x){int bc=covered(&b,x,y),fc=covered(&f,x,y);
                CHECK(visited[y*480+x]==(bc && !fc));width+=(bc && fc);}
#if defined(PAL3_PARTIAL_COVERAGE_SCORE) && PAL3_PARTIAL_COVERAGE_SCORE
            if(y>=y0 && y<=y1)CHECK(pal3_partial_overlap_width(&b,&f,y)==width);
            if(y==y0)score+=width;if(y==(y0+y1)/2)score+=2u*width;if(y==y1)score+=width;
#endif
        }
#if defined(PAL3_PARTIAL_COVERAGE_SCORE) && PAL3_PARTIAL_COVERAGE_SCORE
        CHECK(pal3_partial_coverage_score(&b,&f,y0,y1)==score*(u32)(y1-y0+1));
#endif
        ++cases;
    }
    /* Negative roots, exact integer crossings, half-row crossings, parallel
     * edges and extreme signed slopes are tested without a float oracle. */
    const s32 values[]={-2147483647,-65537,-65536,-1,0,1,65535,65536,2147483647};
    for(u32 ai=0;ai<9;++ai)for(u32 bi=0;bi<9;++bi)for(u32 si=0;si<9;++si)for(u32 ti=0;ti<9;++ti){
        s32 cuts[8]={0,272};u32 n=2;
        pal3_partial_cross(cuts,&n,0,272,values[ai],values[si],values[bi],values[ti]);CHECK(n<=4);
        for(u32 c=0;c+1<n;++c){
            long long d=(long long)values[ai]-values[bi],step=(long long)values[si]-values[ti];
            s32 lo=cuts[c],hi=cuts[c+1]-1;long long first=d+step*lo,last=d+step*hi;
            CHECK(!((first<0 && last>0)||(first>0 && last<0)));
            if(first==0 && lo<hi)CHECK(last==0);
        }
    }
    pal3_commute_half_t pa={0},pb={0};
    pa.end=pb.end=80;pa.right=pb.right=200*65536;pa.base[0]=1000*65536;pb.base[0]=pa.base[0]+65536;
    pa.dx[0]=pb.dx[0]=65536;pa.dy[0]=pb.dy[0]=-32768;
    CHECK(pal3_commute_bounds(&pa)==1 && pal3_commute_bounds(&pb)==1 && pa.z1>=pb.z0);
    CHECK(pal3_partial_nearer(&pa,&pb,0,199,0,79));
    pb.base[0]=pa.base[0]+65535;CHECK(pal3_commute_bounds(&pb)==1 && !pal3_partial_nearer(&pa,&pb,0,199,0,79));
    pb.base[0]=1200*65536;pb.dx[0]=-65536;CHECK(pal3_commute_bounds(&pb)==1 && !pal3_partial_nearer(&pa,&pb,0,199,0,79));
    u32 buffers=0;
    for(u32 attempt=0;buffers<300;++attempt){
        pal3_commute_half_t b=random_half(),f=random_half();
        f.base[0]=600*65536;b.base[0]=1200*65536;
        if(pal3_commute_bounds(&b)!=1 || pal3_commute_bounds(&f)!=1)continue;
        b.size=128;b.texture=textures[buffers%3];b.draw=buffers%3==2?pal3_plane_half:pal3_plane_half_tiled_uv128;
        f.size=64;f.texture=textures[0];f.draw=pal3_plane_half_tiled_uv64;
        initialize(buffers%2);pal3_commute_begin(&out);
        if(buffers%2){submit(&out,&f);submit(&out,&b);original(&ref,&f);original(&ref,&b);}
        else{submit(&out,&b);submit(&out,&f);original(&ref,&b);original(&ref,&f);}
        pal3_commute_end();CHECK(!memcmp(colors,reference,sizeof(colors)) && !memcmp(depths,reference_z,sizeof(depths)));++buffers;
    }
    static const u32 permutations[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
    for(u32 mode=0;mode<4;++mode)for(u32 perm=0;perm<6;++perm){
        initialize(mode&1);pal3_commute_begin(&out);
        for(u32 k=0;k<3;++k){u32 id=permutations[perm][k];pal3_commute_half_t p={0};
            p.start=40;p.end=180;p.left=(s32)(id*90)*65536;p.right=(s32)(id*90+250)*65536;
            p.base[0]=(mode==2?300:300-100*(s32)id)*65536;
            p.draw=mode==3 && id==2?pal3_plane_half:pal3_plane_half_tiled_uv64;p.texture=textures[id];p.size=64;
            submit(&out,&p);original(&ref,&p);}
        pal3_commute_end();CHECK(!memcmp(colors,reference,sizeof(colors)) && !memcmp(depths,reference_z,sizeof(depths)));++buffers;
    }
    /* Buffer-capacity boundaries remain original-order barriers. */
    initialize(0);pal3_commute_begin(&out);
    for(u32 i=0;i<400;++i){pal3_commute_half_t p=random_half();p.draw=pal3_plane_half_tiled_uv64;p.texture=textures[i%2];p.base[0]=(1600-(s32)i)*65536;
        submit(&out,&p);original(&ref,&p);}
    pal3_commute_end();CHECK(!memcmp(colors,reference,sizeof(colors)) && !memcmp(depths,reference_z,sizeof(depths)));++buffers;
    CHECK(pal3_partial_stats[2]>0 && !pal3_commute_owner && !pal3_commute_used);
    printf("partial: %u assertions; %u exact coverage masks; %u complete color/depth buffers; %u cut halves passed\n",checks,cases,buffers,pal3_partial_stats[2]);return 0;
}
