/* Select a shader, never discard a span using sampled depths. Each shader
 * still performs the original exact depth comparison at every pixel. The
 * Release-1 batch shader wins mostly on occluded rows; visible rows retain
 * the original scalar loop. Unsigned arithmetic preserves Z wrap semantics. */
static __attribute__((always_inline)) inline int pal3_mxu_row_likely_occluded(
    const u16 *depth,u32 count,u32 z,u32 dz)
{
    u32 middle=count>>1,last=count-1u;
    return (u32)((s32)z>>16)>=depth[0] &&
        (u32)((s32)(z+dz*middle)>>16)>=depth[middle] &&
        (u32)((s32)(z+dz*last)>>16)>=depth[last];
}

/* Opaque-only bounded row dispatch; original small-row and tail arithmetic. */
static void PAL3_RENDER_HOT pal3_plane_half_tiled_mxu(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 texture_size)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
    u16 expected_pixels[480],expected_depth[480];
#endif
    s32 y;
    const u32 sx0=(u32)dx[0],sx1=(u32)dx[1],sx2=(u32)dx[2];
    const u32 sy0=(u32)dy[0],sy1=(u32)dy[1],sy2=(u32)dy[2];
    u32 mask=texture_size-1u,row_shift=texture_size==64u ? 15u:texture_size==128u ? 14u:13u;
    u32 tile_u_mask=(mask&~7u)<<3,tile_v_mask=(mask&~7u)*texture_size;
    u32 row_z,row_u,row_v;
    if(start<0){left=(s32)((u32)left-(u32)left_step*(u32)start);
        right=(s32)((u32)right-(u32)right_step*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    row_z=(u32)base[0]+sy0*(u32)(start-origin_y);
    row_u=(u32)base[1]+sy1*(u32)(start-origin_y);
    row_v=(u32)base[2]+sy2*(u32)(start-origin_y);
    for(y=start;y<end;++y) {
        s32 x0=left>>16,x1=right>>16;
        if(x0<0)x0=0;
        if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1) {
            u32 z=row_z+sx0*(u32)x0,u=row_u+sx1*(u32)x0;
            u32 v=row_v+sx2*(u32)x0,count=(u32)(x1-x0),index;
            u16 *pixels=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *depth=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            pal3_mxu_raster_stats[4]+=count;
            if(count>=PAL3_MXU_RASTER_MIN_SPAN && (texture_size==64u || texture_size==128u) && !(((u32)pixels^(u32)depth)&3u)
                && pal3_mxu_row_likely_occluded(depth,count,z,sx0)
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
                && !pal3_mxu_raster_verify[2]
#endif
            ){
                if((u32)pixels&2u){
                    u32 d=(u32)((s32)z>>16);
                    if(d<*depth){*pixels=texture[((u>>21)&7u)|((u>>18)&tile_u_mask)|((v>>18)&56u)|((v>>row_shift)&tile_v_mask)];*depth=(u16)d;}
                    ++pixels;++depth;--count;z+=sx0;u+=sx1;v+=sx2;
                }
                u32 batch=count&~3u;
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
                u32 verify=pal3_mxu_raster_verify[1]<512u;
                if(verify){u32 zz=z,uu=u,vv=v;
                    for(u32 i=0;i<batch;++i){u32 d=(u32)((s32)zz>>16);
                        expected_pixels[i]=pixels[i];expected_depth[i]=depth[i];
                        if(d<expected_depth[i]){expected_pixels[i]=texture[((uu>>21)&7u)|((uu>>18)&tile_u_mask)|((vv>>18)&56u)|((vv>>row_shift)&tile_v_mask)];expected_depth[i]=(u16)d;}
                        zz+=sx0;uu+=sx1;vv+=sx2;
                    }
                }
#endif
                if(texture_size==64u)pal3_mxu_tile_span64(pixels,depth,texture,batch,z,u,v,dx);
                else pal3_mxu_tile_span128(pixels,depth,texture,batch,z,u,v,dx);
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
                if(verify){
                    for(u32 i=0;i<batch;++i)if(pixels[i]!=expected_pixels[i] || depth[i]!=expected_depth[i]){
                        ++pal3_mxu_raster_verify[2];pal3_mxu_raster_verify[3]=i;
                        pal3_mxu_raster_verify[4]=pixels[i];pal3_mxu_raster_verify[5]=expected_pixels[i];
                        pal3_mxu_raster_verify[6]=depth[i];pal3_mxu_raster_verify[7]=expected_depth[i];
                        pal3_mxu_raster_verify[8]=z;pal3_mxu_raster_verify[9]=u;pal3_mxu_raster_verify[10]=v;
                        pal3_mxu_raster_verify[11]=sx0;pal3_mxu_raster_verify[12]=sx1;pal3_mxu_raster_verify[13]=sx2;
                        pal3_mxu_raster_verify[14]=texture_size;pal3_mxu_raster_verify[15]=batch;
                        bda_memcpy(pixels,expected_pixels,batch*2u);bda_memcpy(depth,expected_depth,batch*2u);break;
                    }
                    ++pal3_mxu_raster_verify[1];
                }
#endif
                ++pal3_mxu_raster_stats[2];pal3_mxu_raster_stats[3]+=batch;
                pixels+=batch;depth+=batch;count-=batch;z+=sx0*batch;u+=sx1*batch;v+=sx2*batch;
            }
            #pragma GCC unroll 4
            for(index=0;index<count;++index) {
                u32 d=(u32)((s32)z>>16);
                if(d<depth[index]) {
                    u16 color=texture[((u>>21)&7u)|((u>>18)&tile_u_mask)|((v>>18)&56u)|((v>>row_shift)&tile_v_mask)];
                    /* Both tiled mip levels were verified opaque once. */
                    pixels[index]=color;depth[index]=(u16)d;
                }
                z+=sx0;u+=sx1;v+=sx2;
            }
        }
        left=(s32)((u32)left+(u32)left_step);right=(s32)((u32)right+(u32)right_step);
        row_z+=sy0;row_u+=sy1;row_v+=sy2;
    }
    P3_MP_ADD(P3_MP_TILED,map_profile_start);
}
