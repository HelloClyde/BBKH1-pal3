#include "bda_sdk.h"
#include "pal3_skill_visual.h"
#include "pal3_memory.h"

typedef struct skill_frame {u32 offset,size,count,crc;} skill_frame_t;
typedef struct pool_row {
    u32 width,height,pixel_offset,pixel_size,pixel_bytes,pixel_crc;
    u32 alpha_offset,alpha_size,alpha_bytes,alpha_crc,codecs,reserved;
} pool_row_t;
typedef struct skill_state {
    u32 group,duration,loaded_age,geometry_offset,texture_count,format,scratch_size;
    char path[64];
    skill_frame_t *frames;
    pal3_performance_texture_t *textures;
    pal3_performance_quad_t *quads;
    u8 *packed,*alpha,*scratch;
    u16 *pixels;
} skill_state_t;
static skill_state_t skills[2];
static struct {pool_row_t *rows;u32 count,offset,size;u8 tag[32];} pool;
static const char pool_path[]="A:\\PAL3\\retail\\effects\\textures.p3i";
_Static_assert(sizeof(pool_row_t)==48u,"shared texture row format");

static u32 skill_crc(u32 crc,const void *data,u32 size)
{
    static const u32 table[16]={0,0x1db71064u,0x3b6e20c8u,0x26d930acu,
        0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,0xedb88320u,
        0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu};
    const u8 *p=data;
    for(u32 i=0;i<size;++i) {
        crc^=p[i];crc=(crc>>4)^table[crc&15u];crc=(crc>>4)^table[crc&15u];
    }
    return crc;
}
static int read_bytes(const char *path,u32 offset,void *out,u32 size)
{
    for(u32 at=0;at<size;) {
        u32 n=size-at;if(n>1048576u)n=1048576u;
        if(!pal3_asset_read_slice(path,offset+at,(u8 *)out+at,n,0))return 0;
        at+=n;
    }
    return 1;
}
static int read_header(const char *path,pal3_pack_section_t *sections,u32 *count,u32 *total)
{
    pal3_pack_header_t h;
    if(!pal3_asset_read_slice(path,0,&h,sizeof(h),total) ||
       h.magic!=PAL3_MAGIC_IMAGE || h.format_version!=1u || h.header_size!=64u ||
       h.flags || h.reserved || h.file_size!=*total || h.section_table_offset!=64u ||
       !h.section_count || h.section_count>16u || *total>256u*1024u*1024u ||
       !pal3_asset_read_slice(path,64u,sections,h.section_count*sizeof(*sections),0))return 0;
    for(u32 i=0;i<h.section_count;++i) {
        const pal3_pack_section_t *p=sections+i;
        if(p->flags || (p->offset&3u) || p->offset<64u+h.section_count*sizeof(*sections) ||
           p->offset>*total || p->size>*total-p->offset)return 0;
        for(u32 j=0;j<i;++j)
            if(p->type==sections[j].type || (p->offset<sections[j].offset+sections[j].size &&
               sections[j].offset<p->offset+p->size))return 0;
    }
    *count=h.section_count;return 1;
}
static const pal3_pack_section_t *part(const pal3_pack_section_t *sections,u32 count,u32 type)
{
    for(u32 i=0;i<count;++i)if(sections[i].type==type)return sections+i;
    return 0;
}
static int shape(const pal3_pack_section_t *p,u32 stride,u32 limit)
{return p && p->stride==stride && p->count<=limit/stride && p->size==p->count*stride;}
static void *load_part(const char *path,const pal3_pack_section_t *p,u32 stride,u32 limit)
{
    if(!shape(p,stride,limit))return 0;
    void *out=pal3_memory_alloc(p->size ? p->size : 4u);
    if(out && !read_bytes(path,p->offset,out,p->size)){pal3_memory_free(out);out=0;}
    return out;
}
static void pool_release(void)
{pal3_memory_free(pool.rows);bda_memset(&pool,0,sizeof(pool));}
static void skill_release(skill_state_t *s)
{
    pal3_memory_free(s->frames);pal3_memory_free(s->textures);
    pal3_memory_free(s->quads);pal3_memory_free(s->packed);
    pal3_memory_free(s->alpha);pal3_memory_free(s->pixels);pal3_memory_free(s->scratch);
    bda_memset(s,0,sizeof(*s));
}
void pal3_skill_visual_release(void)
{for(u32 i=0;i<2u;++i)skill_release(skills+i);pool_release();}

static int pool_prepare(const u8 *tag)
{
    pal3_pack_section_t sections[16];
    const pal3_pack_section_t *info,*rows,*data,*checksum;
    u32 count,total,meta[12],expected,crc;
    if(pool.rows) {
        for(u32 i=0;i<32u;++i)if(pool.tag[i]!=tag[i])return 0;
        return 1;
    }
    if(!read_header(pool_path,sections,&count,&total))return 0;
    info=part(sections,count,PAL3_SKILL_POOL_INFO);rows=part(sections,count,PAL3_SKILL_POOL_ROWS);
    data=part(sections,count,PAL3_SKILL_POOL_DATA);checksum=part(sections,count,PAL3_SKILL_POOL_CRC);
    if(!shape(info,48u,48u) || info->count!=1u || !shape(rows,48u,512u*48u) || !rows->count ||
       !shape(data,1u,128u*1024u*1024u) || !shape(checksum,4u,4u) || checksum->count!=1u ||
       !read_bytes(pool_path,info->offset,meta,48u) || !read_bytes(pool_path,checksum->offset,&expected,4u) ||
       meta[0]!=1u || meta[1]!=rows->count || meta[2] || meta[3])return 0;
    for(u32 i=0;i<32u;++i)if(((u8 *)(meta+4))[i]!=tag[i])return 0;
    pool.rows=load_part(pool_path,rows,48u,512u*48u);
    if(!pool.rows)return 0;
    crc=skill_crc(skill_crc(0xffffffffu,meta,48u),pool.rows,rows->size);
    if(~crc!=expected)goto bad;
    for(u32 i=0;i<rows->count;++i) {
        const pool_row_t *r=pool.rows+i;
        u32 n;
        if(!r->width || !r->height || r->width>2048u || r->height>2048u || r->reserved || (r->codecs&~3u))goto bad;
        n=r->width*r->height;
        if(r->pixel_bytes!=n*2u || r->alpha_bytes!=n ||
           r->pixel_offset>data->size || r->pixel_size>data->size-r->pixel_offset ||
           r->alpha_offset!=r->pixel_offset+r->pixel_size || r->alpha_offset>data->size ||
           r->alpha_size>data->size-r->alpha_offset || !r->pixel_size || !r->alpha_size ||
           ((r->codecs&1u) ? (r->pixel_size>=r->pixel_bytes || r->pixel_size>1048576u) : r->pixel_size!=r->pixel_bytes) ||
           ((r->codecs&2u) ? (r->alpha_size>=r->alpha_bytes || r->alpha_size>1048576u) : r->alpha_size!=r->alpha_bytes))goto bad;
    }
    pool.count=rows->count;pool.offset=data->offset;pool.size=data->size;
    bda_memcpy(pool.tag,tag,32u);return 1;
bad:pool_release();return 0;
}
static int texture_channel(const u8 *source,u32 size,void *out,u32 expected,u32 crc,u32 compressed)
{
    if(compressed)return pal3_performance_unpack_frame(source,size,out,expected,crc);
    if(size!=expected || ~skill_crc(0xffffffffu,source,size)!=crc)return 0;
    bda_memcpy(out,source,size);return 1;
}
static int texture_load(skill_state_t *s,const pool_row_t *r,u16 *pixels,u8 *alpha)
{
    if(r->pixel_size+r->alpha_size<=1048576u) {
        if(!read_bytes(pool_path,pool.offset+r->pixel_offset,s->packed,r->pixel_size+r->alpha_size))return 0;
        return texture_channel(s->packed,r->pixel_size,pixels,r->pixel_bytes,r->pixel_crc,r->codecs&1u) &&
            texture_channel(s->packed+r->pixel_size,r->alpha_size,alpha,r->alpha_bytes,r->alpha_crc,r->codecs&2u);
    }
    if(r->codecs&1u) {
        if(!read_bytes(pool_path,pool.offset+r->pixel_offset,s->packed,r->pixel_size) ||
           !texture_channel(s->packed,r->pixel_size,pixels,r->pixel_bytes,r->pixel_crc,1u))return 0;
    } else if(!read_bytes(pool_path,pool.offset+r->pixel_offset,pixels,r->pixel_bytes) ||
        ~skill_crc(0xffffffffu,pixels,r->pixel_bytes)!=r->pixel_crc)return 0;
    if(r->codecs&2u) {
        if(!read_bytes(pool_path,pool.offset+r->alpha_offset,s->packed,r->alpha_size) ||
           !texture_channel(s->packed,r->alpha_size,alpha,r->alpha_bytes,r->alpha_crc,1u))return 0;
    } else if(!read_bytes(pool_path,pool.offset+r->alpha_offset,alpha,r->alpha_bytes) ||
        ~skill_crc(0xffffffffu,alpha,r->alpha_bytes)!=r->alpha_crc)return 0;
    return 1;
}

u32 pal3_skill_visual_prepare(u32 slot,u32 group)
{
    pal3_pack_section_t sections[16];
    const pal3_pack_section_t *clip_part,*frames,*geometry,*textures,*pixels,*alpha,*checksum,*refs_part,*tag_part;
    u32 count,total,clip[4],expected_crc,peak=0,packed_size=0,crc=0xffffffffu,pixel_count=0;
    u32 *refs=0;u8 tag[32];
    if(slot>=2u || !group || group>=65535u)return 0;
    skill_state_t *s=skills+slot;
    if(s->group==group)return s->duration;
    skill_release(s);
    bda_memcpy(s->path,"A:\\PAL3\\retail\\effects\\",23u);
    u32 digits=1u;for(u32 n=group;n>=10u;n/=10u)++digits;
    u32 at=23u+digits,n=group;
    bda_memcpy(s->path+at,".p3i",5u);
    while(digits){s->path[23u+--digits]=(char)('0'+n%10u);n/=10u;}
    if(!read_header(s->path,sections,&count,&total))goto bad;
    clip_part=part(sections,count,0x20015u);frames=part(sections,count,0x20020u);
    geometry=part(sections,count,0x20021u);textures=part(sections,count,0x20018u);
    pixels=part(sections,count,0x20019u);alpha=part(sections,count,0x2001au);
    checksum=part(sections,count,0x20022u);refs_part=part(sections,count,PAL3_SKILL_TEXTURE_REFS);
    tag_part=part(sections,count,PAL3_SKILL_TEXTURE_TAG);
    if(!shape(clip_part,16u,16u) || clip_part->count!=1u || !shape(checksum,4u,4u) || checksum->count!=1u ||
       !shape(geometry,1u,256u*1024u*1024u) || !read_bytes(s->path,clip_part->offset,clip,16u) ||
       !read_bytes(s->path,checksum->offset,&expected_crc,4u) ||
       (clip[0]!=6u && clip[0]!=7u) || clip[1]!=group || clip[2] || !clip[3] || clip[3]>3600u ||
       !shape(frames,16u,3600u*16u) || frames->count!=clip[3] || !shape(textures,24u,256u*24u))goto bad;
    s->format=clip[0];
    s->frames=load_part(s->path,frames,16u,3600u*16u);
    s->textures=load_part(s->path,textures,24u,256u*24u);
    if(!s->frames || !s->textures)goto bad;
    crc=skill_crc(crc,clip,16u);crc=skill_crc(crc,s->frames,frames->size);crc=skill_crc(crc,s->textures,textures->size);
    if(clip[0]==6u) {
        if(refs_part || tag_part)goto bad;
        s->pixels=load_part(s->path,pixels,2u,8u*1024u*1024u);
        s->alpha=load_part(s->path,alpha,1u,4u*1024u*1024u);
        if(!s->pixels || !s->alpha)goto bad;
        crc=skill_crc(crc,s->pixels,pixels->size);crc=skill_crc(crc,s->alpha,alpha->size);
    } else {
        if(pixels || alpha || !shape(refs_part,4u,256u*4u) || refs_part->count!=textures->count ||
           !shape(tag_part,32u,32u) || tag_part->count!=1u || !read_bytes(s->path,tag_part->offset,tag,32u))goto bad;
        refs=load_part(s->path,refs_part,4u,256u*4u);if(!refs)goto bad;
        crc=skill_crc(crc,refs,refs_part->size);crc=skill_crc(crc,tag,32u);
    }
    if(~crc!=expected_crc)goto bad;
    for(u32 i=0;i<clip[3];++i) {
        const skill_frame_t *f=s->frames+i;
        u32 stored=f->size&~PAL3_SKILL_FRAME_SHUFFLE32;
        if(f->count>8192u || f->offset>geometry->size || stored>geometry->size-f->offset ||
           stored>1048576u || (!f->count && (f->size || f->crc)) ||
           (f->count && (!stored || !textures->count)) ||
           (clip[0]==6u && stored!=f->size))goto bad;
        if(f->count>peak)peak=f->count;
        if(stored>packed_size)packed_size=stored;
        if(f->size&PAL3_SKILL_FRAME_SHUFFLE32) {
            n=(f->count*64u+2047u)&~2047u;
            if(n>s->scratch_size)s->scratch_size=n;
        }
    }
    if(refs && textures->count && !pool_prepare(tag))goto bad;
    for(u32 i=0;i<textures->count;++i) {
        const pal3_performance_texture_t *t=s->textures+i;
        if(!t->width || !t->height || t->width>2048u || t->height>2048u || t->flags || t->reserved)goto bad;
        n=t->width*t->height;
        if(refs) {
            const pool_row_t *r;
            if(refs[i]>=pool.count || n>4194304u-pixel_count ||
               t->first_pixel!=pixel_count || t->first_alpha!=pixel_count)goto bad;
            r=pool.rows+refs[i];pixel_count+=n;
            if(r->width!=t->width || r->height!=t->height)goto bad;
            n=r->pixel_size+r->alpha_size;
            if(n<=1048576u) {if(n>packed_size)packed_size=n;}
            else {
                if((r->codecs&1u) && r->pixel_size>packed_size)packed_size=r->pixel_size;
                if((r->codecs&2u) && r->alpha_size>packed_size)packed_size=r->alpha_size;
            }
        } else if(t->first_pixel>pixels->count || n>pixels->count-t->first_pixel ||
            t->first_alpha>alpha->count || n>alpha->count-t->first_alpha)goto bad;
    }
    if(refs) {
        s->pixels=pal3_memory_alloc(pixel_count ? pixel_count*2u : 4u);
        s->alpha=pal3_memory_alloc(pixel_count ? pixel_count : 4u);
        if(!s->pixels || !s->alpha)goto bad;
    }
    s->quads=pal3_memory_alloc(peak ? peak*sizeof(*s->quads) : 4u);
    s->packed=pal3_memory_alloc(packed_size ? packed_size : 4u);
    if(s->scratch_size)s->scratch=pal3_memory_alloc(s->scratch_size);
    if(!s->quads || !s->packed || (s->scratch_size && !s->scratch))goto bad;
    if(refs)for(u32 i=0;i<textures->count;++i) {
        const pal3_performance_texture_t *t=s->textures+i;
        if(!texture_load(s,pool.rows+refs[i],s->pixels+t->first_pixel,s->alpha+t->first_alpha))goto bad;
    }
    pal3_memory_free(refs);
    s->geometry_offset=geometry->offset;s->texture_count=textures->count;
    s->group=group;s->duration=clip[3];s->loaded_age=0xffffffffu;return s->duration;
bad:
    pal3_memory_free(refs);skill_release(s);
    if(!skills[0].duration && !skills[1].duration)pool_release();
    s->group=group;return 0;
}

int pal3_skill_visual_frame(u32 slot,u32 age,const pal3_performance_quad_t **quads,u32 *count)
{
    if(!quads || !count)return -1;
    *quads=0;*count=0;
    if(slot>=2u)return -1;
    skill_state_t *s=skills+slot;
    if(!s->duration || age>=s->duration)return 0;
    const skill_frame_t *f=s->frames+age;
    if(s->loaded_age!=age && f->count) {
        u32 n=f->size&~PAL3_SKILL_FRAME_SHUFFLE32;
        if(!read_bytes(s->path,s->geometry_offset+f->offset,s->packed,n))return -1;
        if(f->size&PAL3_SKILL_FRAME_SHUFFLE32) {
            if(!pal3_performance_unpack_frame32(s->packed,n,s->quads,f->count*sizeof(*s->quads),f->crc,s->scratch,s->scratch_size))return -1;
        } else if(!pal3_performance_unpack_frame(s->packed,n,s->quads,f->count*sizeof(*s->quads),f->crc))return -1;
        for(u32 i=0;i<f->count;++i)
            if(s->quads[i].texture>=s->texture_count || (s->quads[i].flags&~15u))return -1;
    }
    s->loaded_age=age;*quads=s->quads;*count=f->count;return 1;
}
const pal3_performance_texture_t *pal3_skill_visual_texture(u32 slot,u32 index)
{return slot<2u && index<skills[slot].texture_count ? skills[slot].textures+index : 0;}
const u16 *pal3_skill_visual_pixels(u32 slot){return slot<2u ? skills[slot].pixels : 0;}
const u8 *pal3_skill_visual_alpha(u32 slot){return slot<2u ? skills[slot].alpha : 0;}
