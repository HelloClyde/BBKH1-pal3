/* Exact integer kernels. MXU leaves run bounded RAM-only batches and preserve
 * all extension registers, its control register and the caller's IRQ state. */
#include "pal3_accel.h"
volatile pal3_accel_stats_t pal3_accel_stats;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
extern void pal3_mxu_dot_pairs(s32 *,const u32 *,const u32 *,u32);
extern void pal3_mxu_rgb_row(u32 *,const u16 *,u32);
#if defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
extern void pal3_mxu_rgb_row_copy(u32 *,const u16 *,u32,u16 *);
#endif
extern void pal3_mxu_clear_row(u16 *,u16 *,u32,u32);
extern void pal3_mxu_idct4(s32 *);
extern void pal3_mxu_reconstruct(const pal3_accel_block_t *,u32);
#endif
#if defined(__mips__) && defined(H1PAL3_NATIVE)
__attribute__((optimize("O3")))
#endif
void pal3_accel_transform(const pal3_accel_camera_t *c,
    const pal3_accel_point_t *src,pal3_accel_point_t *dst,u32 n)
{
    u32 i=0,j,k,valid=1;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    u32 coeff[9],packed[72];s32 result[144];
    const s32 ex=c->eye[0],ey=c->eye[1],ez=c->eye[2];
    for(j=0;j<3;++j){
        u32 norm=0;
        for(k=0;k<3;++k){s32 v=c->basis[j*3+k];if(v<-32768||v>32767)valid=0;norm+=(u32)(v<0?-v:v);
            coeff[j*3+k]=(u16)v|((u32)(u16)v<<16);}
        if(norm>65535u)valid=0;
    }
    while(valid && i<n) {
        u32 batch=n-i;if(batch>48)batch=48;
        const pal3_accel_point_t *s=src+i;
        u32 *p=packed;
        for(j=0;j+1<batch;j+=2,s+=2,p+=3){
            const s32 x0=(s32)((u32)s[0].x-(u32)ex),y0=(s32)((u32)s[0].y-(u32)ey),z0=(s32)((u32)s[0].z-(u32)ez);
            const s32 x1=(s32)((u32)s[1].x-(u32)ex),y1=(s32)((u32)s[1].y-(u32)ey),z1=(s32)((u32)s[1].z-(u32)ez);
            if((u32)x0+32768u>65535u||(u32)y0+32768u>65535u||(u32)z0+32768u>65535u||
               (u32)x1+32768u>65535u||(u32)y1+32768u>65535u||(u32)z1+32768u>65535u){valid=0;break;}
            p[0]=(u16)x0|((u32)(u16)x1<<16);
            p[1]=(u16)y0|((u32)(u16)y1<<16);
            p[2]=(u16)z0|((u32)(u16)z1<<16);
        }
        if(!valid)break;
        if(j<batch){
            const s32 x=(s32)((u32)s->x-(u32)ex),y=(s32)((u32)s->y-(u32)ey),z=(s32)((u32)s->z-(u32)ez);
            if((u32)x+32768u>65535u||(u32)y+32768u>65535u||(u32)z+32768u>65535u){valid=0;break;}
            p[0]=(u16)x;p[1]=(u16)y;p[2]=(u16)z;
        }
        pal3_mxu_dot_pairs(result,packed,coeff,(batch+1)/2);
        pal3_accel_point_t *d=dst+i;
        const s32 *r=result;
        for(j=0;j+1<batch;j+=2,d+=2,r+=6){
            d[0].x=r[0]/32768;d[0].y=r[2]/32768;d[0].z=r[4]/32768;
            d[1].x=r[1]/32768;d[1].y=r[3]/32768;d[1].z=r[5]/32768;
        }
        if(j<batch){d->x=r[0]/32768;d->y=r[2]/32768;d->z=r[4]/32768;}
        ++pal3_accel_stats.transform_calls;pal3_accel_stats.transform_vertices+=batch;i+=batch;
    }
#else
    (void)valid;
#endif
    for(;i<n;++i){
        s32 v[3]={src[i].x-c->eye[0],src[i].y-c->eye[1],src[i].z-c->eye[2]};
        s32 *d=&dst[i].x;
        for(j=0;j<3;++j){u32 s=0;for(k=0;k<3;++k)s+=(u32)c->basis[j*3+k]*(u32)v[k];d[j]=(s32)s/32768;}
        ++pal3_accel_stats.scalar_vertices;
    }
}
void pal3_accel_rgb565(u32 *dst,const u16 *src,u32 n)
{
    u32 i=0;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    u32 batch=n&~3u;
    if(batch && !(((u32)dst|(u32)src)&3u)){
        pal3_mxu_rgb_row(dst,src,batch);i=batch;pal3_accel_stats.rgb_pixels+=batch;}
#endif
    for(;i<n;++i){u32 c=src[i],r=c>>11,g=(c>>5)&63,b=c&31;
        dst[i]=(((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|(b<<3)|(b>>2);}
}
#if defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
/* Exact RGB conversion plus the presenter's raw565 shadow. Source, target
 * and shadow are separate buffers. Preserve the existing 480-pixel IRQ bound. */
void pal3_accel_rgb565_copy(u32 *dst,const u16 *src,u32 n,u16 *shadow)
{
    u32 i=0;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    if(!(((u32)dst|(u32)src|(u32)shadow)&3u)){
        while(n-i>=4u){
            u32 batch=(n-i)&~3u;if(batch>480u)batch=480u;
            pal3_mxu_rgb_row_copy(dst+i,src+i,batch,shadow+i);
            i+=batch;pal3_accel_stats.rgb_pixels+=batch;
        }
    }
#endif
    for(;i<n;++i){u32 c=src[i],r=c>>11,g=(c>>5)&63,b=c&31;
        shadow[i]=(u16)c;
        dst[i]=(((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|(b<<3)|(b>>2);}
}
#endif
void pal3_accel_clear(u16 *pixels,u16 *depth,u16 color,u32 n)
{
    u32 i=0;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    u32 batch=n&~15u;
    if(batch && !(((u32)pixels|(u32)depth)&3u)){
        pal3_mxu_clear_row(pixels,depth,color|((u32)color<<16),batch);
        i=batch;pal3_accel_stats.clear_pixels+=batch;}
#endif
    for(;i<n;++i){pixels[i]=color;depth[i]=65535;}
}
int pal3_accel_idct4(s32 *data)
{
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    pal3_mxu_idct4(data);++pal3_accel_stats.idct_blocks;
#else
    u32 i;
    for(i=0;i<4;++i){s32 *p=data+i*4,a=p[0]+p[2],b=p[0]-p[2],c=(p[1]>>1)-p[3],d=p[1]+(p[3]>>1);
        p[0]=a+d;p[1]=b+c;p[2]=b-c;p[3]=a-d;}
    for(i=0;i<4;++i){s32 *p=data+i,a=p[0]+p[8],b=p[0]-p[8],c=(p[4]>>1)-p[12],d=p[4]+(p[12]>>1);
        p[0]=(a+d+32)>>6;p[4]=(b+c+32)>>6;p[8]=(b-c+32)>>6;p[12]=(a-d+32)>>6;}
#endif
    for(u32 i=0;i<16;++i)if((u32)(data[i]+512)>1023u)return 0;
    return 1;
}
void pal3_accel_reconstruct(const pal3_accel_block_t *blocks,u32 count)
{
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    /* One macroblock per critical leaf; firmware runs between macroblocks. */
    while(count){u32 n=count>24u?24u:count;pal3_mxu_reconstruct(blocks,n);
        pal3_accel_stats.reconstruction_blocks+=n;blocks+=n;count-=n;}
#else
    for(u32 i=0;i<count;++i)for(u32 y=0;y<4;++y)for(u32 x=0;x<4;++x){
        s32 v=blocks[i].prediction[y*blocks[i].prediction_stride+x];
        if(blocks[i].residual)v+=blocks[i].residual[y*4+x];
        blocks[i].target[y*blocks[i].target_stride+x]=(u8)(v<0?0:v>255?255:v);
    }
#endif
}
