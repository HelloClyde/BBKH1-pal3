#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pal3_save_preview.h"
static unsigned char files[20][2624];
static unsigned sizes[20],exists[20],position;
static unsigned stamp=0x12345678u;
static int active=-1;
static pal3_game_t game;
static u16 scene[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT];
#define CHECK(c) do{if(!(c)){fprintf(stderr,"preview line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
int pal3_game_actor_in_team(const pal3_game_t *g,u32 id){(void)g;return id==101u;}
int pal3_save_slot_fingerprint(u8 slot,u32 *out){CHECK(slot<20u);*out=stamp+slot;return 1;}
int pal3_save_slot_preview_path(u8 slot,int writing,char path[PAL3_SAVE_PATH_CAPACITY]){
    (void)writing;snprintf(path,PAL3_SAVE_PATH_CAPACITY,"A:\\PAL3\\PAL3P%03u.DAT",slot);return slot<20u;
}
int bda_fs_fopen_raw(const char *p,const char *mode){
    int slot=(p[14]-'0')*10+p[15]-'0';CHECK(active==-1 && slot>=0 && slot<20);
    CHECK(!memcmp(p,"A:\\PAL3\\PAL3P0",14u));
    if(mode[0]=='r' && !exists[slot])return 0;
    active=slot;position=0;
    if(mode[0]=='w'){exists[slot]=1;sizes[slot]=0;}return slot+1;
}
int bda_fs_file_is_valid(int f){return f>0 && f-1==active;}
int bda_fs_close_raw(int f){CHECK(bda_fs_file_is_valid(f));active=-1;return 0;}
int bda_fs_seek_raw(int f,s32 offset,int whence){
    int next;CHECK(bda_fs_file_is_valid(f));
    next=(whence==BDA_SEEK_END ? (int)sizes[active]:whence==BDA_SEEK_CUR ? (int)position:0)+offset;
    if(next<0 || next>2624)return -1;
    position=(unsigned)next;return next;
}
int bda_fs_read_raw(int f,void *p,bda_size_t n){CHECK(bda_fs_file_is_valid(f));if(n>sizes[active]-position)n=sizes[active]-position;memcpy(p,files[active]+position,n);position+=n;return (int)n;}
int bda_fs_write_raw(int f,const void *p,bda_size_t n){CHECK(bda_fs_file_is_valid(f) && position+n<=2624);memcpy(files[active]+position,p,n);position+=n;sizes[active]=position;return (int)n;}
int main(void){
    pal3_save_preview_t preview;u16 pixels[48*27];unsigned x,y;
    for(y=0;y<PAL3_LOGICAL_HEIGHT;++y)for(x=0;x<PAL3_LOGICAL_WIDTH;++x)
        scene[y*PAL3_LOGICAL_WIDTH+x]=x<PAL3_LOGICAL_WIDTH/2u ? 0xf800u:0x07e0u;
    pal3_save_preview_capture(pixels,scene);
    CHECK(pixels[0]==0xf800 && pixels[47]==0x07e0 && pixels[48*27-1]==0x07e0);
    game.money=12345;game.party_members[0].actor_id=101;game.party_members[0].level=7;
    CHECK(!pal3_save_preview_read(0,&preview));
    CHECK(pal3_save_preview_write(0,pixels,&game));
    CHECK(pal3_save_preview_read(0,&preview) && preview.money==12345 && preview.level==7);
    CHECK(!memcmp(pixels,preview.pixels,sizeof(pixels)));
    files[0][40]^=1;CHECK(!pal3_save_preview_read(0,&preview) && !preview.magic);files[0][40]^=1;
    sizes[0]--;CHECK(!pal3_save_preview_read(0,&preview));sizes[0]++;
    stamp++;CHECK(!pal3_save_preview_read(0,&preview));stamp--;
    game.money=99;CHECK(pal3_save_preview_write(19,pixels,&game));
    CHECK(pal3_save_preview_read(19,&preview) && preview.money==99);
    CHECK(pal3_save_preview_read(0,&preview) && preview.money==12345);
    CHECK(!pal3_save_preview_write(20,pixels,&game) && !pal3_save_preview_read(20,&preview));
    CHECK(active==-1);puts("Native scene capture, independent preview slots, CRC/truncation/stale-save rejection passed");return 0;
}
