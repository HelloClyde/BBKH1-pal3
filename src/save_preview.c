#include "pal3_save_preview.h"
#include "bda_sdk.h"

static u32 preview_crc(const pal3_save_preview_t *p)
{
    const u8 *bytes=(const void *)p;u32 crc=0xffffffffu,i,bit;
    for(i=0u;i<sizeof(*p);++i) {
        /* CRC field occupies bytes 28..31 and is excluded from itself. */
        crc^=i>=28u && i<32u ? 0u:bytes[i];
        for(bit=0u;bit<8u;++bit)crc=(crc>>1)^(0xedb88320u&(u32)-(s32)(crc&1u));
    }
    return ~crc;
}
static void preview_path(char path[20],u8 slot)
{
    static const char pattern[]="A:\\PAL3P000.DAT";u32 i;
    for(i=0u;i<sizeof(pattern);++i)path[i]=pattern[i];
    path[9]=(char)('0'+slot/10u);path[10]=(char)('0'+slot%10u);
}
void pal3_save_preview_capture(u16 *preview,const u16 *scene)
{
    u32 x,y;
    if(!preview || !scene)return;
    for(y=0u;y<PAL3_SAVE_PREVIEW_HEIGHT;++y)for(x=0u;x<PAL3_SAVE_PREVIEW_WIDTH;++x) {
        /* Box-filter the native scene, retaining the entire wide viewport. */
        u32 sx=x*PAL3_LOGICAL_WIDTH/PAL3_SAVE_PREVIEW_WIDTH;
        u32 ex=(x+1u)*PAL3_LOGICAL_WIDTH/PAL3_SAVE_PREVIEW_WIDTH;
        u32 sy=y*PAL3_LOGICAL_HEIGHT/PAL3_SAVE_PREVIEW_HEIGHT;
        u32 ey=(y+1u)*PAL3_LOGICAL_HEIGHT/PAL3_SAVE_PREVIEW_HEIGHT;
        u32 px,py,r=0,g=0,b=0,n=(ex-sx)*(ey-sy);
        for(py=sy;py<ey;++py)for(px=sx;px<ex;++px) {
            u16 c=scene[py*PAL3_LOGICAL_WIDTH+px];r+=c>>11;g+=(c>>5)&63u;b+=c&31u;
        }
        preview[y*PAL3_SAVE_PREVIEW_WIDTH+x]=(u16)(((r/n)<<11)|((g/n)<<5)|(b/n));
    }
}
int pal3_save_preview_write(u8 slot,const u16 *pixels,const pal3_game_t *game)
{
    pal3_save_preview_t p;char path[20];int file,ok;u32 member;
    if(!pixels || !game || slot>=PAL3_UI_SAVE_SLOT_COUNT)return 0;
    bda_memset(&p,0,sizeof(p));
    if(!pal3_save_slot_fingerprint(slot,&p.save_fingerprint))return 0;
    p.magic=PAL3_FOURCC('P','3','P','1');p.version=1u;p.money=game->money;
    for(member=0u;member<PAL3_PARTY_MEMBER_CAPACITY;++member)
        if(pal3_game_actor_in_team(game,game->party_members[member].actor_id)) {
            p.actor_id=game->party_members[member].actor_id;p.level=game->party_members[member].level;break;
        }
    bda_memcpy(p.pixels,pixels,sizeof(p.pixels));p.crc32=preview_crc(&p);preview_path(path,slot);
    file=bda_fs_fopen_raw(path,"wb");if(!bda_fs_file_is_valid(file))return 0;
    ok=bda_fs_write_raw(file,&p,sizeof(p))==(int)sizeof(p);(void)bda_fs_close_raw(file);return ok;
}
int pal3_save_preview_read(u8 slot,pal3_save_preview_t *p)
{
    char path[20];int file,ok;u32 fingerprint;
    if(!p || slot>=PAL3_UI_SAVE_SLOT_COUNT)return 0;
    bda_memset(p,0,sizeof(*p));preview_path(path,slot);file=bda_fs_fopen_raw(path,"rb");
    if(!bda_fs_file_is_valid(file))return 0;
    ok=bda_fs_seek_raw(file,0,BDA_SEEK_END)==(int)sizeof(*p) && bda_fs_seek_raw(file,0,BDA_SEEK_SET)==0 &&
        bda_fs_read_raw(file,p,sizeof(*p))==(int)sizeof(*p);(void)bda_fs_close_raw(file);
    if(!ok || p->magic!=PAL3_FOURCC('P','3','P','1') || p->version!=1u || p->crc32!=preview_crc(p) ||
       !pal3_save_slot_fingerprint(slot,&fingerprint) || fingerprint!=p->save_fingerprint) {
        bda_memset(p,0,sizeof(*p));return 0;
    }
    return 1;
}
