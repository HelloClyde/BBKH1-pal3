#include "pal3_performance_render.h"
#include "pal3_performance.h"

typedef struct effect_vertex { s32 x,y,z,u,v; } effect_vertex_t;
typedef struct effect_point { s32 x,y,q,uq,vq; } effect_point_t;

static s32 divide(long long value, s32 denominator)
{ return (s32)(value / denominator); }
#if defined(PAL3_EFFECT_EXACT_DIV) && PAL3_EFFECT_EXACT_DIV
#include "pal3_effect_exact_div.inc"
#endif

static effect_vertex_t camera_vertex(const pal3_effect_camera_t *camera,
                                    s32 x,s32 y,s32 z,s32 u,s32 v)
{
    effect_vertex_t p;
    x -= camera->eye_q4[0];
    y -= camera->eye_q4[1];
    z -= camera->eye_q4[2];
    p.x=divide((long long)x*camera->basis_q15[0]+
               (long long)y*camera->basis_q15[1]+
               (long long)z*camera->basis_q15[2],32768);
    p.y=divide((long long)x*camera->basis_q15[3]+
               (long long)y*camera->basis_q15[4]+
               (long long)z*camera->basis_q15[5],32768);
    p.z=divide((long long)x*camera->basis_q15[6]+
               (long long)y*camera->basis_q15[7]+
               (long long)z*camera->basis_q15[8],32768);
    p.u=u; p.v=v;
    return p;
}

/* Clip before division: large cylinders may cross the near plane. */
static u32 near_clip(const effect_vertex_t *input,u32 count,effect_vertex_t *output)
{
    u32 i,n=0;
    effect_vertex_t a=input[count-1];
    for(i=0;i<count;++i) {
        effect_vertex_t b=input[i];
        int ai=a.z>=480,bi=b.z>=480;
        if(ai!=bi) {
            effect_vertex_t p;
            s32 dz=b.z-a.z, distance=480-a.z;
            p.x=a.x+divide((long long)(b.x-a.x)*distance,dz);
            p.y=a.y+divide((long long)(b.y-a.y)*distance,dz);
            p.z=480;
            p.u=a.u+divide((long long)(b.u-a.u)*distance,dz);
            p.v=a.v+divide((long long)(b.v-a.v)*distance,dz);
            output[n++]=p;
        }
        if(bi) output[n++]=b;
        a=b;
    }
    return n;
}

static effect_point_t project(effect_vertex_t v,s32 focal,s32 center_y)
{
    effect_point_t p;
    p.x=PAL3_LOGICAL_WIDTH/2+divide((long long)v.x*focal,v.z);
    p.y=center_y-divide((long long)v.y*focal,v.z);
    p.q=16777216/v.z;
    p.uq=divide((long long)v.u*p.q,16);
    p.vq=divide((long long)v.v*p.q,16);
    return p;
}

static long long plane_distance(effect_vertex_t v,u32 plane,s32 focal,s32 center)
{
    if(plane==0u)return (long long)v.x*focal+(long long)v.z*(PAL3_LOGICAL_WIDTH/2+1);
    if(plane==1u)return (long long)v.z*(PAL3_LOGICAL_WIDTH/2+1)-(long long)v.x*focal;
    if(plane==2u)return (long long)v.z*(center+1)-(long long)v.y*focal;
    return (long long)v.z*((s32)PAL3_LOGICAL_HEIGHT+1-center)+(long long)v.y*focal;
}

static u32 screen_clip(effect_vertex_t *input,u32 count,effect_vertex_t *output,
                       u32 plane,s32 focal,s32 center)
{
    effect_vertex_t a;
    long long da;
    u32 i,n=0;
    if(!count)return 0;
    a=input[count-1];da=plane_distance(a,plane,focal,center);
    for(i=0;i<count;++i) {
        effect_vertex_t b=input[i];
        long long db=plane_distance(b,plane,focal,center);
        if((da>=0)!=(db>=0)) {
            effect_vertex_t p;
#define INTERPOLATE(F) p.F=a.F+(s32)(((long long)b.F-a.F)*da/(da-db))
            INTERPOLATE(x);INTERPOLATE(y);INTERPOLATE(z);INTERPOLATE(u);INTERPOLATE(v);
#undef INTERPOLATE
            output[n++]=p;
        }
        if(db>=0)output[n++]=b;
        a=b;da=db;
    }
    return n;
}

static u16 blend(u16 background,u16 texel,u32 color,u32 alpha,u32 flags)
{
    u32 r=((texel>>11)&31u)*((color>>16)&255u)/255u;
    u32 g=((texel>>5)&63u)*((color>>8)&255u)/255u;
    u32 b=(texel&31u)*(color&255u)/255u;
    u32 br=(background>>11)&31u,bg=(background>>5)&63u,bb=background&31u;
    if(flags&PAL3_PERFORMANCE_ONE_ONE) {
        r+=br; g+=bg; b+=bb;
    } else if(flags&PAL3_PERFORMANCE_ADDITIVE) {
        r=r*alpha/255u+br; g=g*alpha/255u+bg; b=b*alpha/255u+bb;
    } else {
        r=(r*alpha+br*(255u-alpha))/255u;
        g=(g*alpha+bg*(255u-alpha))/255u;
        b=(b*alpha+bb*(255u-alpha))/255u;
    }
    if(r>31u)r=31u;
    if(g>63u)g=63u;
    if(b>31u)b=31u;
    return (u16)((r<<11)|(g<<5)|b);
}

static s32 edge(effect_point_t a,effect_point_t b,s32 x,s32 y)
{ return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x); }

/* Plane gradients preserve perspective UVs. Pixel loop is integer-only. */
static void __attribute__((optimize("O3"))) triangle(
    pal3_renderer_t *renderer,effect_point_t a,effect_point_t b,effect_point_t c,
    const pal3_performance_texture_t *texture,const u16 *pixels,const u8 *alphas,u32 color,u32 flags)
{
    s32 area=edge(a,b,c.x,c.y),minx,maxx,miny,maxy,x,y;
    s32 dxq,dyq,dxu,dyu,dxv,dyv,qrow,urow,vrow;
    s32 e0row,e1row,e2row,dx0,dx1,dx2,dy0,dy1,dy2;
    int top0,top1,top2;
    if(!area)return;
    if(area<0) {effect_point_t swap=b;b=c;c=swap;area=-area;}
    minx=a.x<b.x?a.x:b.x; if(c.x<minx)minx=c.x;
    maxx=a.x>b.x?a.x:b.x; if(c.x>maxx)maxx=c.x;
    miny=a.y<b.y?a.y:b.y; if(c.y<miny)miny=c.y;
    maxy=a.y>b.y?a.y:b.y; if(c.y>maxy)maxy=c.y;
    if(maxx<0||maxy<0||minx>=(s32)PAL3_LOGICAL_WIDTH||miny>=(s32)PAL3_LOGICAL_HEIGHT)return;
    if(minx<0)minx=0;
    if(miny<0)miny=0;
    if(maxx>=(s32)PAL3_LOGICAL_WIDTH)maxx=PAL3_LOGICAL_WIDTH-1;
    if(maxy>=(s32)PAL3_LOGICAL_HEIGHT)maxy=PAL3_LOGICAL_HEIGHT-1;
#define GRAD(F,D) divide(((long long)(b.F-a.F)*(c.D-a.D)-(long long)(c.F-a.F)*(b.D-a.D))*16,area)
    dxq=GRAD(q,y);dyq=-GRAD(q,x);
    dxu=GRAD(uq,y);dyu=-GRAD(uq,x);
    dxv=GRAD(vq,y);dyv=-GRAD(vq,x);
#undef GRAD
    qrow=a.q*16+dxq*(minx-a.x)+dyq*(miny-a.y);
    urow=a.uq*16+dxu*(minx-a.x)+dyu*(miny-a.y);
    vrow=a.vq*16+dxv*(minx-a.x)+dyv*(miny-a.y);
    e0row=edge(b,c,minx,miny); e1row=edge(c,a,minx,miny);e2row=edge(a,b,minx,miny);
    dx0=b.y-c.y;dx1=c.y-a.y;dx2=a.y-b.y;
    dy0=c.x-b.x;dy1=a.x-c.x;dy2=b.x-a.x;
    top0=(c.y<b.y)||(c.y==b.y&&c.x>b.x);
    top1=(a.y<c.y)||(a.y==c.y&&a.x>c.x);
    top2=(b.y<a.y)||(b.y==a.y&&b.x>a.x);
#if defined(PAL3_EFFECT_EXACT_DIV) && PAL3_EFFECT_EXACT_DIV
    s32 wrap_u=effect_wrap_shift(texture->width),wrap_v=effect_wrap_shift(texture->height);
    ++pal3_effect_fast_stats[2];
    if(wrap_u>=0 && wrap_v>=0)++pal3_effect_fast_stats[3];
#endif
    for(y=miny;y<=maxy;++y) {
        s32 e0=e0row,e1=e1row,e2=e2row,q=qrow,uq=urow,vq=vrow;
        for(x=minx;x<=maxx;++x) {
            if((e0>0||(e0==0&&top0))&&(e1>0||(e1==0&&top1))&&
               (e2>0||(e2==0&&top2))&&q>0) {
                u32 at=(u32)y*PAL3_LOGICAL_WIDTH+(u32)x;
#if defined(PAL3_EFFECT_EXACT_DIV) && PAL3_EFFECT_EXACT_DIV
                u32 reciprocal=0xffffffffu/(u32)q;
                u32 depth=effect_depth_q((u32)q,reciprocal);
#else
                u32 depth=(268435456u/(u32)q)/16u;
#endif
                if((flags&PAL3_PERFORMANCE_IGNORE_Z)||depth<=renderer->depth[at]) {
#if defined(PAL3_EFFECT_EXACT_DIV) && PAL3_EFFECT_EXACT_DIV
                    s32 u,v;
                    if((u32)uq+134217728u<=268435455u && (u32)vq+134217728u<=268435455u){
                        u=effect_quotient_s32((s32)((u32)uq<<4),(u32)q,reciprocal);
                        v=effect_quotient_s32((s32)((u32)vq<<4),(u32)q,reciprocal);
                    }else{u=divide((long long)uq*16,q);v=divide((long long)vq*16,q);}
                    s32 tx,ty;
                    if(wrap_u>=0 && wrap_v>=0){
                        tx=(s32)(((u32)u>>(u32)wrap_u)&(texture->width-1u));
                        ty=(s32)(((u32)v>>(u32)wrap_v)&(texture->height-1u));
                    }else{
                        tx=((u*(s32)texture->width)>>12)%(s32)texture->width;
                        ty=((v*(s32)texture->height)>>12)%(s32)texture->height;
                    }
#else
                    s32 u=divide((long long)uq*16,q),v=divide((long long)vq*16,q);
                    /* The authored atlases use the original WRAP sampler. */
                    s32 tx=((u*(s32)texture->width)>>12)%(s32)texture->width;
                    s32 ty=((v*(s32)texture->height)>>12)%(s32)texture->height;
#endif
                    u32 source;
                    if(tx<0)tx+=(s32)texture->width;
                    if(ty<0)ty+=(s32)texture->height;
                    source=(u32)ty*texture->width+(u32)tx;
                    u32 alpha=(u32)alphas[source]*(color>>24)/255u;
                    if(alpha||(flags&PAL3_PERFORMANCE_ONE_ONE))
                        renderer->pixels[at]=blend(renderer->pixels[at],pixels[source],color,alpha,flags);
                }
            }
            e0+=dx0;e1+=dx1;e2+=dx2;q+=dxq;uq+=dxu;vq+=dxv;
        }
        e0row+=dy0;e1row+=dy1;e2row+=dy2;qrow+=dyq;urow+=dyu;vrow+=dyv;
    }
}

void pal3_renderer_effect_quad(pal3_renderer_t *renderer,
    const pal3_effect_camera_t *camera,const pal3_performance_quad_t *q,
    const pal3_performance_texture_t *t,const u16 *pixels,const u8 *alpha)
{
    effect_vertex_t input[4],clipped[12],scratch[12],center;
    effect_point_t points[12];
    u32 k,n,half;
    s32 cx=0,cy=0,cz=0;
    if(!t || !pixels || !alpha)return;
    if(q->flags&PAL3_PERFORMANCE_BILLBOARD) {
        for(k=0;k<4;++k) {cx+=q->xyz_q4[k*3];cy+=q->xyz_q4[k*3+1];cz+=q->xyz_q4[k*3+2];}
        cx/=4;cy/=4;cz/=4; center=camera_vertex(camera,cx,cy,cz,0,0);
    }
    for(k=0;k<4;++k) {
        s32 u=q->uv_q12[(k==1||k==2)?2:0],v=q->uv_q12[k>=2?3:1];
        if(q->flags&PAL3_PERFORMANCE_BILLBOARD) {
            input[k]=center; input[k].x+=q->xyz_q4[k*3]-cx;
            input[k].y+=q->xyz_q4[k*3+1]-cy;
            input[k].u=u;input[k].v=v;
        } else input[k]=camera_vertex(camera,q->xyz_q4[k*3],q->xyz_q4[k*3+1],q->xyz_q4[k*3+2],u,v);
    }
    for(half=0;half<2;++half) {
        effect_vertex_t face[3];
        /* Original gbDrawQuads uses the 1--3 diagonal; particle primitive
         * D3DPT_TRIANGLEFAN uses 0--2. Preserve it for curved grid cells. */
        if(q->flags&PAL3_PERFORMANCE_ONE_ONE) {
            face[0]=input[0];face[1]=input[half+1];face[2]=input[half+2];
        } else {
            face[0]=input[half?3:0];face[1]=input[1];face[2]=input[half?2:3];
        }
        n=near_clip(face,3,clipped);
        for(k=0;k<4;++k) {
            u32 j;
            n=screen_clip(clipped,n,scratch,k,camera->focal,camera->center_y);
            for(j=0;j<n;++j)clipped[j]=scratch[j];
        }
        for(k=0;k<n;++k)points[k]=project(clipped[k],camera->focal,camera->center_y);
        for(k=1;k+1<n;++k)triangle(renderer,points[0],points[k],points[k+1],t,pixels+t->first_pixel,alpha+t->first_alpha,q->color_argb,q->flags);
    }
}

int pal3_performance_draw(pal3_renderer_t *renderer,const pal3_asset_bundle_t *assets,
                         const pal3_game_t *game)
{
    const pal3_performance_quad_t *quads;
    u32 count,i;
    s32 focal;pal3_effect_camera_t camera;
    if(!renderer||!assets||!assets->scene.info||!game||!game->combat.active||
       !game->combat.event_effect_ticks||game->combat.event_kind!=PAL3_COMBAT_EVENT_ALLY_COMBO||
       pal3_performance_current()!=game->combat.event_id)return 0;
    if(game->camera_mode!=PAL3_CAMERA_SCRIPT||
       pal3_performance_frame(game->combat.event_effect_age,&quads,&count)<0)return -1;
    focal=assets->scene.info->focal_length;
    if(focal<=400)focal=751*PAL3_LOGICAL_HEIGHT/240;
    camera.focal=focal;camera.center_y=assets->scene.info->screen_center_y;
    camera.eye_q4[0]=game->camera_eye_x_q16/4096;
    camera.eye_q4[1]=game->camera_eye_y_q16/4096;
    camera.eye_q4[2]=game->camera_eye_z_q16/4096;
    camera.basis_q15[0]=game->camera_right_x_q15;
    camera.basis_q15[1]=game->camera_right_y_q15;
    camera.basis_q15[2]=game->camera_right_z_q15;
    camera.basis_q15[3]=game->camera_up_x_q15;
    camera.basis_q15[4]=game->camera_up_y_q15;
    camera.basis_q15[5]=game->camera_up_z_q15;
    camera.basis_q15[6]=game->camera_forward_x_q15;
    camera.basis_q15[7]=game->camera_forward_y_q15;
    camera.basis_q15[8]=game->camera_forward_z_q15;
    for(i=0;i<count;++i){
        const pal3_performance_texture_t *t=pal3_performance_texture(quads[i].texture);
        if(!t)return -1;
        pal3_renderer_effect_quad(renderer,&camera,quads+i,t,pal3_performance_pixels(),pal3_performance_alpha());
    }
    return 1;
}
