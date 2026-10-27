/* Optional RAM-only compaction. Canonical source packs remain untouched. */
#if PAL3_DEFER_COMBO_DATA
static int pal3_combat_deferred_section(u32 type)
{
    return type>=0x70019u && type<=0x7001fu;
}

static int pal3_combat_deferred_complete(const pal3_pack_t *pack)
{
    static const u32 strides[7]={1u,32u,56u,8u,20u,16u,8u};
    if(!pack || !pack->data || !pack->header || !pack->sections)return 0;
    for(u32 index=0;index<7u;++index){
        const pal3_pack_section_t *s=pal3_pack_find_section(pack,0x70019u+index);
        if(!s || !s->count || s->stride!=strides[index] ||
            s->count>0xffffffffu/s->stride || s->size!=s->count*s->stride ||
            !pal3_range_valid(s->offset,s->size,pack->size))return 0;
    }
    return 1;
}

static int pal3_combat_deferred_core_equal(const pal3_pack_t *left,
    const pal3_pack_t *right)
{
    u32 left_count=0u,right_count=0u;
    for(u32 i=0;i<32u;++i)
        if(left->header->source_sha256[i]!=right->header->source_sha256[i])return 0;
    for(u32 i=0;i<right->header->section_count;++i)
        right_count+=!pal3_combat_deferred_section(right->sections[i].type);
    for(u32 i=0;i<left->header->section_count;++i){
        const pal3_pack_section_t *a=&left->sections[i],*b;
        if(pal3_combat_deferred_section(a->type))continue;
        ++left_count;b=pal3_pack_find_section(right,a->type);
        if(!b || a->flags!=b->flags || a->size!=b->size ||
            a->count!=b->count || a->stride!=b->stride)return 0;
        for(u32 byte=0;byte<a->size;++byte)
            if(left->data[a->offset+byte]!=right->data[b->offset+byte])return 0;
    }
    return left_count==right_count;
}

pal3_asset_result_t pal3_asset_bundle_compact_combat(pal3_asset_bundle_t *bundle)
{
    pal3_combat_asset_t replacement;
    pal3_pack_header_t *header;
    pal3_pack_section_t *sections;
    pal3_asset_result_t result;
    const pal3_pack_t *source;
    u32 kept=0u,size,cursor,at=0u;
    if(!bundle)return PAL3_ASSET_ERR_LAYOUT;
    if(bundle->combat_extensions_deferred)return PAL3_ASSET_OK;
    source=&bundle->combat.pack;
    if(!source->data || !source->header || !source->sections)
        return PAL3_ASSET_ERR_LAYOUT;
    /* Unknown/old or partial-extension packs retain their original behavior. */
    if(!pal3_combat_deferred_complete(source))return PAL3_ASSET_OK;
    for(u32 i=0;i<source->header->section_count;++i)
        kept+=!pal3_combat_deferred_section(source->sections[i].type);
    if(!kept)return PAL3_ASSET_ERR_SECTION;
    size=PAL3_PACK_HEADER_SIZE+kept*PAL3_PACK_SECTION_SIZE;
    for(u32 i=0;i<source->header->section_count;++i){
        const pal3_pack_section_t *s=&source->sections[i];
        if(pal3_combat_deferred_section(s->type))continue;
        if(size>0xfffffffcu)return PAL3_ASSET_ERR_SIZE;
        size=(size+3u)&~3u;
        if(s->size>0xffffffffu-size)return PAL3_ASSET_ERR_SIZE;
        size+=s->size;
    }
    bda_memset(&replacement,0,sizeof(replacement));
    replacement.pack.data=pal3_memory_alloc(size);
    if(!replacement.pack.data)return PAL3_ASSET_ERR_MEMORY;
    replacement.pack.size=size;
    bda_memset(replacement.pack.data,0,size);
    bda_memcpy(replacement.pack.data,source->data,PAL3_PACK_HEADER_SIZE);
    header=(pal3_pack_header_t *)replacement.pack.data;
    header->section_count=kept;header->section_table_offset=PAL3_PACK_HEADER_SIZE;
    header->file_size=size;
    sections=(pal3_pack_section_t *)(replacement.pack.data+PAL3_PACK_HEADER_SIZE);
    cursor=PAL3_PACK_HEADER_SIZE+kept*PAL3_PACK_SECTION_SIZE;
    for(u32 i=0;i<source->header->section_count;++i){
        const pal3_pack_section_t *s=&source->sections[i];
        if(pal3_combat_deferred_section(s->type))continue;
        cursor=(cursor+3u)&~3u;
        sections[at]=*s;sections[at].offset=cursor;
        bda_memcpy(replacement.pack.data+cursor,source->data+s->offset,s->size);
        cursor+=s->size;++at;
    }
    header->payload_crc32=pal3_crc32(replacement.pack.data+PAL3_PACK_HEADER_SIZE,
        size-PAL3_PACK_HEADER_SIZE);
    result=pal3_pack_validate(&replacement.pack,PAL3_MAGIC_COMBAT);
    if(result==PAL3_ASSET_OK)result=pal3_combat_bind(&replacement);
    if(result!=PAL3_ASSET_OK){pal3_pack_unload(&replacement.pack);return result;}
    /* Commit only after a fully valid replacement exists. No source pointers
     * are retained by the compact pack. Call only at lifecycle boundaries. */
    pal3_pack_unload(&bundle->combat.pack);
    bundle->combat=replacement;bundle->combat_extensions_deferred=1u;
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_ensure_combat_full(pal3_asset_bundle_t *bundle)
{
    pal3_combat_asset_t replacement;
    pal3_asset_result_t result;
    if(!bundle)return PAL3_ASSET_ERR_LAYOUT;
    if(!bundle->combat_extensions_deferred)return PAL3_ASSET_OK;
    bda_memset(&replacement,0,sizeof(replacement));
    result=pal3_pack_load(&replacement.pack,"A:\\PAL3\\combat\\PAL3.p3b",PAL3_MAGIC_COMBAT);
    if(result==PAL3_ASSET_OK)result=pal3_combat_bind(&replacement);
    if(result==PAL3_ASSET_OK && !pal3_combat_deferred_complete(&replacement.pack))
        result=PAL3_ASSET_ERR_SECTION;
    if(result==PAL3_ASSET_OK && !pal3_combat_deferred_core_equal(&bundle->combat.pack,&replacement.pack))
        result=PAL3_ASSET_ERR_CONTENT;
    if(result!=PAL3_ASSET_OK){pal3_pack_unload(&replacement.pack);return result;}
    pal3_pack_unload(&bundle->combat.pack);
    bundle->combat=replacement;bundle->combat_extensions_deferred=0u;
    return PAL3_ASSET_OK;
}
#endif
