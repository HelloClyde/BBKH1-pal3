/* Experimental offline interval proofs of the existing BVH test. No ray-sample culling,
 * occlusion assumptions, geometry changes or alternate triangle ordering. */
volatile u32 pal3_visibility_stats[6]; /* loaded,invalid,used,fallback,rejected,inside */
static u32 pal3_visibility_crc(const u8 *data,u32 size)
{
    u32 crc=0xffffffffu;
    while(size--){crc^=*data++;for(u32 bit=0;bit<8u;++bit)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);}
    return ~crc;
}
static void pal3_visibility_load(pal3_sector_bvh_t *b,const pal3_scene_asset_t *scene)
{
    static const char prefix[]="A:\\PAL3\\visibility\\",hex[]="0123456789abcdef";
    char path[48];u32 at=sizeof(prefix)-1u;u32 crc=scene->pack.header->payload_crc32;
    bda_memcpy(path,prefix,at);
    for(u32 i=0;i<8u;++i)path[at+i]=hex[(crc>>(28u-i*4u))&15u];
    bda_memcpy(path+at+8u,".p3i",5u);
    if(pal3_pack_load(&b->visibility,path,PAL3_MAGIC_IMAGE)!=PAL3_ASSET_OK)return;
    const pal3_pack_t *p=&b->visibility;
    const pal3_pack_section_t *meta=pal3_pack_find_section(p,0x20030u),*views=pal3_pack_find_section(p,0x20031u),
        *slots=pal3_pack_find_section(p,0x20032u),*masks=pal3_pack_find_section(p,0x20033u);
    int valid=meta && meta->count==1u && meta->stride==96u && views && views->count==32u && views->stride==108u &&
        slots && slots->count==b->node_count && slots->stride==1u && masks && masks->stride==1u;
    const u32 *m=valid?(const void *)(p->data+meta->offset):0;
    if(valid){
        valid=m[0]==1u && m[1]==crc && m[2]==b->sector_count && m[3]==b->node_count && m[4]==b->static_count && m[5]==32u &&
            m[8]==512u && m[9] && m[9]<=128u && m[10] && m[10]<=128u && m[11]==128u && m[12]==256u && m[13]==2u &&
            m[14]==(u32)pal3_scene_focal_length(scene->info) && m[15]==PAL3_LOGICAL_WIDTH/2u && m[16]==(u32)scene->info->screen_center_y &&
            m[17]==PAL3_LOGICAL_WIDTH && m[18]==PAL3_LOGICAL_HEIGHT && m[20] && m[20]<255u && m[19]==(m[20]+3u)/4u &&
            m[22]==m[9]*m[10]*m[13]*32u && masks->count==m[22]*m[19] && m[23]==0u;
        for(u32 i=0;valid && i<32u;++i)if(p->header->source_sha256[i]!=scene->pack.header->source_sha256[i])valid=0;
    }
    if(valid)valid=pal3_visibility_crc((const u8 *)b->nodes,b->node_count*sizeof(*b->nodes))==m[21];
    if(valid){
        const u8 *s=p->data+slots->offset;
        for(u32 i=0;i<b->node_count;++i)if(s[i]!=255u && s[i]>=m[20])valid=0;
        const s32 *v=(const void *)(p->data+views->offset);
        for(u32 i=0;i<32u*27u;i+=27u)for(u32 j=0;j<9u;++j)
            if(v[i+9u+j]<-32768 || v[i+18u+j]>32767 || v[i+j]<v[i+9u+j] || v[i+j]>v[i+18u+j])valid=0;
    }
    if(!valid){++pal3_visibility_stats[1];pal3_pack_unload(&b->visibility);return;}
    b->visibility_meta=m;b->visibility_views=(const void *)(p->data+views->offset);
    b->visibility_slots=p->data+slots->offset;b->visibility_masks=p->data+masks->offset;
    ++pal3_visibility_stats[0];
}
static const u8 *pal3_visibility_row(const pal3_sector_bvh_t *b,const pal3_scene_asset_t *scene,
    const pal3_game_t *game,const pal3_accel_camera_t *camera)
{
    const u32 *m=b->visibility_meta;
    if(!m)goto fallback;
    if(pal3_camera_focal_length(scene->info,game)!=(s32)m[14] || pal3_camera_center_x(game)!=(s32)m[15] ||
        pal3_camera_center_y(scene->info,game)!=(s32)m[16])goto fallback;
    long long x=(long long)camera->eye[0]-(s32)m[6],z=(long long)camera->eye[2]-(s32)m[7],y=(long long)camera->eye[1]-m[11];
    if(x<0 || z<0 || y<0 || x>=(long long)m[9]*512 || z>=(long long)m[10]*512 || y>=512)goto fallback;
    u32 best=0u;s32 score=(-2147483647-1);
    for(u32 view=0;view<32u;++view){const s32 *v=b->visibility_views+view*27u;
        s32 dot=camera->basis[0]*v[0]+camera->basis[2]*v[2];if(dot>score){best=view;score=dot;}}
    const s32 *v=b->visibility_views+best*27u;
    for(u32 j=0;j<9u;++j)if(camera->basis[j]<v[9u+j] || camera->basis[j]>v[18u+j])goto fallback;
    u32 index=((((u32)y/256u)*m[10]+(u32)z/512u)*m[9]+(u32)x/512u)*32u+best;
    ++pal3_visibility_stats[2];return b->visibility_masks+index*m[19];
fallback:
    ++pal3_visibility_stats[3];return 0;
}
