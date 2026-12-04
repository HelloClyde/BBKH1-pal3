#include "bda_sdk.h"
#include "pal3_skill_visual.h"
#include "pal3_memory.h"

typedef struct skill_frame {u32 offset,size,count,crc;} skill_frame_t;
typedef struct native_key {u16 actor,action,frame,tick;} native_key_t;
typedef struct pool_row {
    u32 width,height,pixel_offset,pixel_size,pixel_bytes,pixel_crc;
    u32 alpha_offset,alpha_size,alpha_bytes,alpha_crc,codecs,reserved;
} pool_row_t;
typedef struct skill_state {
    u32 group,duration,loaded_age,geometry_offset,texture_count,format,scratch_size;
    char path[64];
    char movie[16];
    u32 movie_start;
    u32 control_frames,control_mask,control_actors,camera_variants,geometry_frames;
    pal3_skill_actor_sample_t *actors;
    u8 *cameras;
    native_key_t *native_keys;
    u32 native_count;
    s32 *bones;
    skill_frame_t *frames;
    pal3_performance_texture_t *textures;
    pal3_performance_quad_t *quads;
    u8 *packed,*alpha,*scratch;
    u16 *pixels;
} skill_state_t;
static skill_state_t skills[2];
_Static_assert(sizeof(pal3_skill_actor_sample_t)==32u,"skill Action sample format");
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
       !h.section_count || h.section_count>24u || *total>256u*1024u*1024u ||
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
    pal3_memory_free(s->actors);pal3_memory_free(s->cameras);
    pal3_memory_free(s->native_keys);
    pal3_memory_free(s->bones);
    bda_memset(s,0,sizeof(*s));
}
void pal3_skill_visual_release(void)
{for(u32 i=0;i<2u;++i)skill_release(skills+i);pool_release();}

static int controls_load(skill_state_t *s,const char *path,const pal3_pack_section_t *sections,u32 count)
{
    const pal3_pack_section_t *info=part(sections,count,0x20040u),*actors=part(sections,count,0x20041u),
        *cameras=part(sections,count,0x20042u),*checksum=part(sections,count,0x20043u),*native=part(sections,count,0x20044u),
        *bones=part(sections,count,0x20045u);
    u32 meta[8],expected,n=0,crc;
    if(!info)return !actors && !cameras && !checksum && !native && !bones;
    if(!shape(info,32u,32u) || info->count!=1u || !read_bytes(path,info->offset,meta,32u) ||
       !shape(checksum,4u,4u) || checksum->count!=1u || !read_bytes(path,checksum->offset,&expected,4u) ||
       meta[0]!=1u || !meta[2] || meta[2]>3600u || (meta[3]&~0x41fu) ||
       (meta[4]!=0u && meta[4]!=72u) || meta[5] || meta[6] || meta[7])return 0;
    /* The logical group was read before the optional controls. */
    if(meta[1]!=s->group)return 0;
    for(u32 mask=meta[3];mask;mask>>=1u)n+=mask&1u;
    if(!shape(actors,32u,3600u*6u*6u*32u) || actors->count!=meta[2]*6u*n ||
       !shape(cameras,32u,3600u*72u*32u) || cameras->count!=meta[2]*meta[4])return 0;
    if(actors->size) {s->actors=load_part(path,actors,32u,3600u*6u*6u*32u);if(!s->actors)return 0;}
    if(cameras->size) {s->cameras=load_part(path,cameras,32u,3600u*72u*32u);if(!s->cameras)return 0;}
    crc=skill_crc(skill_crc(skill_crc(0xffffffffu,meta,32u),s->actors,actors->size),s->cameras,cameras->size);
    if(native) {
        if(!shape(native,8u,256u*1024u))return 0;
        s->native_keys=load_part(path,native,8u,256u*1024u);if(!s->native_keys)return 0;
        s->native_count=native->count;crc=skill_crc(crc,s->native_keys,native->size);
        for(u32 i=0;i<s->native_count;++i) {
            const native_key_t *k=s->native_keys+i,*p=i?k-1:0;
            if(!k->actor || !k->action)return 0;
            if(!p || p->actor!=k->actor || p->action!=k->action) {
                if(k->frame || k->tick || (p && (k->actor<p->actor || (k->actor==p->actor && k->action<p->action))))return 0;
            } else if(k->frame!=(u32)p->frame+1u || k->tick<=p->tick)return 0;
        }
    }
    if(bones) {
        if(!shape(bones,96u,3600u*6u*6u*96u) || bones->count!=actors->count)return 0;
        s->bones=load_part(path,bones,96u,3600u*6u*6u*96u);if(!s->bones)return 0;
        crc=skill_crc(crc,s->bones,bones->size);
    }
    if(~crc!=expected)return 0;
    for(u32 i=0;i<actors->count;++i) {
        const pal3_skill_actor_sample_t *p=s->actors+i;
        if(!p->action || (p->flags&~7u) || p->fraction_q16>65536u)return 0;
    }
    for(u32 i=0;i<cameras->count;++i) {u16 flags;bda_memcpy(&flags,s->cameras+i*32u+30u,2u);if(flags>2u)return 0;}
    s->control_frames=meta[2];s->control_mask=meta[3];s->control_actors=n;s->camera_variants=meta[4];return 1;
}
static int controls_prepare(skill_state_t *s,const pal3_pack_section_t *sections,u32 count)
{
    char path[64]="A:\\PAL3\\retail\\battle\\";
    pal3_pack_section_t control_sections[24];u32 total,magic;
    if(part(sections,count,0x20040u))return controls_load(s,s->path,sections,count);
    u32 at=22u,source=23u;
    do {path[at++]=s->path[source];}while(s->path[source++] && at<sizeof(path));
    if(at>=sizeof(path))return 0;
    /* Old resource sets have no extra channels; malformed present packs are
     * rejected rather than partially applying a camera or actor track. */
    if(!read_bytes(path,0,&magic,4u))return 1;
    if(magic!=PAL3_MAGIC_IMAGE || !read_header(path,control_sections,&count,&total) ||
       !part(control_sections,count,0x20040u))return 0;
    return controls_load(s,path,control_sections,count);
}

static int pool_prepare(const u8 *tag)
{
    pal3_pack_section_t sections[24];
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
    pal3_pack_section_t sections[24];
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
    if(!shape(clip_part,16u,16u) || clip_part->count!=1u ||
       !read_bytes(s->path,clip_part->offset,clip,16u))goto bad;
    if(clip[0]==8u) {
        const pal3_pack_section_t *movie=part(sections,count,0x20030u);
        u8 info[20];
        if(clip[1]!=group || clip[2] || !clip[3] || clip[3]>3600u ||
           !shape(movie,20u,20u) || movie->count!=1u ||
           !shape(checksum,4u,4u) || checksum->count!=1u ||
           !read_bytes(s->path,movie->offset,info,20u) ||
           !read_bytes(s->path,checksum->offset,&expected_crc,4u))goto bad;
        crc=skill_crc(skill_crc(crc,clip,16u),info,20u);
        if(~crc!=expected_crc || !info[0] || info[15])goto bad;
        u32 end=0;
        for(u32 i=0;i<16u;++i) {
            u8 ch=info[i];
            if(!ch)end=1u;
            else if(end || !((ch>='a' && ch<='z') || (ch>='0' && ch<='9') || ch=='_'))goto bad;
        }
        bda_memcpy(&s->movie_start,info+16u,4u);
        if(s->movie_start>=clip[3])goto bad;
        bda_memcpy(s->movie,info,16u);
        s->group=group;s->duration=clip[3];s->format=8u;return s->duration;
    }
    if(!shape(clip_part,16u,16u) || clip_part->count!=1u || !shape(checksum,4u,4u) || checksum->count!=1u ||
       !shape(geometry,1u,256u*1024u*1024u) ||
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
    pal3_memory_free(refs);refs=0;
    s->geometry_offset=geometry->offset;s->texture_count=textures->count;
    s->group=group;s->duration=clip[3];s->geometry_frames=clip[3];s->loaded_age=0xffffffffu;
    if(!controls_prepare(s,sections,count))goto bad;
    if(s->control_frames>s->duration)s->duration=s->control_frames;
    return s->duration;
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
    if(s->format==8u)return 0;
    if(!s->duration || age>=s->geometry_frames)return 0;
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
const char *pal3_skill_visual_movie(u32 slot,u32 *start_tick)
{
    if(slot>=2u || skills[slot].format!=8u)return 0;
    if(start_tick)*start_tick=skills[slot].movie_start;
    return skills[slot].movie;
}
int pal3_skill_actor_sample(u32 slot,u32 age,u32 role,u32 formation,pal3_skill_actor_sample_t *pose)
{
    if(slot>=2u || role>10u || formation<1u || formation>6u || !pose)return -1;
    const skill_state_t *s=skills+slot;
    if(age>=s->control_frames || !(s->control_mask&(1u<<role)))return 0;
    u32 index=0;
    for(u32 i=0;i<role;++i)index+=(s->control_mask>>i)&1u;
    const pal3_skill_actor_sample_t *row=s->actors+(age*6u+formation-1u)*s->control_actors+index;
    if(!(row->flags&1u))return 0;
    *pose=*row;return 1;
}
int pal3_skill_camera_sample(u32 slot,u32 age,u32 side,u32 source,u32 target,pal3_combo_camera_pose_t *pose)
{
    if(slot>=2u || side>1u || source>5u || target>5u || !pose)return -1;
    const skill_state_t *s=skills+slot;
    if(age>=s->control_frames || !s->camera_variants)return 0;
    const u8 *row=s->cameras+(age*72u+side*36u+source*6u+target)*32u;
    u16 active;bda_memcpy(&active,row+30u,2u);if(!active)return 0;
    bda_memset(pose,0,sizeof(*pose));bda_memcpy(pose,row,30u);return active;
}
int pal3_skill_actor_native_frame(u32 slot,u32 actor,pal3_skill_actor_sample_t *pose)
{
    if(slot>=2u || actor>65535u || !pose)return -1;
    const skill_state_t *s=skills+slot;
    u32 first=0,end=s->native_count;
    while(first<end) {
        u32 middle=first+(end-first)/2u;
        const native_key_t *k=s->native_keys+middle;
        if(k->actor<actor || (k->actor==actor && k->action<pose->action))first=middle+1u;
        else end=middle;
    }
    if(first==s->native_count || s->native_keys[first].actor!=actor || s->native_keys[first].action!=pose->action)return 0;
    end=first+1u;
    while(end<s->native_count && s->native_keys[end].actor==actor && s->native_keys[end].action==pose->action)++end;
    u32 tick=(u32)(((unsigned long long)pose->clip_seconds_q16*4800u+32768u)/65536u);
    u32 last=s->native_keys[end-1u].tick;
    if(tick>(last>3u?last-3u:0u))tick=last>3u?last-3u:0u;
    while(first+1u<end && s->native_keys[first+1u].tick<=tick)++first;
    pose->frame=s->native_keys[first].frame;pose->next_frame=pose->frame;pose->fraction_q16=0;
    if(first+1u<end) {
        pose->next_frame=s->native_keys[first+1u].frame;
        pose->fraction_q16=(tick-s->native_keys[first].tick)*65536u/(s->native_keys[first+1u].tick-s->native_keys[first].tick);
    }
    return 1;
}
const s32 *pal3_skill_actor_weapon(u32 slot,u32 age,u32 role,u32 formation)
{
    if(slot>=2u || role>10u || formation<1u || formation>6u)return 0;
    const skill_state_t *s=skills+slot;
    if(!s->bones || age>=s->control_frames || !(s->control_mask&(1u<<role)))return 0;
    u32 index=0;for(u32 i=0;i<role;++i)index+=(s->control_mask>>i)&1u;
    return s->bones+((age*6u+formation-1u)*s->control_actors+index)*24u;
}
int pal3_skill_camera_relative(const pal3_combo_camera_pose_t *base,pal3_combo_camera_pose_t *pose)
{
    s16 b[9],d[9],out[9];s32 eye[3],offset[3],result[3];
    if(!base || !pose)return 0;
    bda_memcpy(b,&base->right_x_q15,18u);bda_memcpy(d,&pose->right_x_q15,18u);
    bda_memcpy(eye,&base->eye_x_q16,12u);bda_memcpy(offset,&pose->eye_x_q16,12u);
    for(u32 axis=0;axis<3u;++axis) {
        long long v=eye[axis];long long sum=0;
        for(u32 k=0;k<3u;++k)sum+=(long long)b[k*3u+axis]*offset[k];
        v+=sum/32767;
        if(v<(-2147483647LL-1LL) || v>2147483647LL)return 0;
        result[axis]=(s32)v;
        for(u32 row=0;row<3u;++row) {
            sum=0;for(u32 k=0;k<3u;++k)sum+=(long long)d[row*3u+k]*b[k*3u+axis];
            sum/=32767;if(sum>32767)sum=32767;if(sum< -32767)sum= -32767;
            out[row*3u+axis]=(s16)sum;
        }
    }
    bda_memcpy(&pose->eye_x_q16,result,12u);bda_memcpy(&pose->right_x_q15,out,18u);return 1;
}
const pal3_performance_texture_t *pal3_skill_visual_texture(u32 slot,u32 index)
{return slot<2u && index<skills[slot].texture_count ? skills[slot].textures+index : 0;}
const u16 *pal3_skill_visual_pixels(u32 slot){return slot<2u ? skills[slot].pixels : 0;}
const u8 *pal3_skill_visual_alpha(u32 slot){return slot<2u ? skills[slot].alpha : 0;}
