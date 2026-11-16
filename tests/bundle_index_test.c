#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define H1PAL3_NATIVE 1
#include "../src/asset.c"
extern char *strstr(const char *, const char *);

static unsigned checks, reads, seeks, opens, closes, live, position, length;
static unsigned fail_allocation, short_reads, truncate_at, b_drive_opens;
static unsigned a_drive_opens, b_manifest, b_pak, a_movie, b_movie;
static char last_drive;
static unsigned char data[65536];
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c); return 1; } } while (0)
void *bda_memset(void *p,int v,bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p,const void *q,bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_u32(const char *label,u32 value) { (void)label; (void)value; }
void *pal3_memory_alloc(u32 n) { void *p=fail_allocation?0:malloc(n); if(p)++live; return p; }
void pal3_memory_free(void *p) { if(p){--live;free(p);} }
int bda_fs_file_is_valid(int f) { return f>=1 && f<=3; }
int bda_fs_fopen_raw(const char *p,const char *m) {
    (void)m; ++opens; last_drive=p[0];
    if(p[0]=='B')++b_drive_opens;else ++a_drive_opens;
    if(strstr(p,"manifest.p3m"))return p[0]=='B' && b_manifest?2:-1;
    if(strstr(p,"pal3op.p3v"))return (p[0]=='B'?b_movie:a_movie)?3:-1;
    if(!strstr(p,"PAL3.PAK"))return -1;
    if(p[0]=='B' && !b_pak)return -1;
    position=0; return 1;
}
int bda_fs_close_raw(int f) { (void)f; ++closes; return 0; }
int bda_fs_tell_raw(int f) { (void)f;return (int)position; }
int bda_fs_seek_raw(int f,s32 offset,int whence) {
    (void)f; ++seeks;
    if(whence==BDA_SEEK_END)position=length+offset;
    else if(whence==BDA_SEEK_CUR)position+=offset;
    else position=offset;
    return (int)position;
}
int bda_fs_read_raw(int f,void *p,bda_size_t n) {
    unsigned available; (void)f; ++reads;
    if(position>=length || (truncate_at && position>=truncate_at))return 0;
    available=length-position; if(n>available)n=available;
    if(short_reads && position>=24 && n>13)n=13;
    memcpy(p,data+position,n);position+=(unsigned)n;return (int)n;
}
static void word(unsigned offset,unsigned value) {
    data[offset]=(u8)value;data[offset+1]=(u8)(value>>8);
    data[offset+2]=(u8)(value>>16);data[offset+3]=(u8)(value>>24);
}
static void prepare(void) {
    unsigned i, hash=pal3_resource_bundle_path_hash("A:\\PAL3\\scene\\test.p3s");
    pal3_resource_bundle_cache_close_all();
    g_resource_drive=0;
    reads=seeks=opens=closes=position=fail_allocation=short_reads=truncate_at=b_drive_opens=0;
    a_drive_opens=b_manifest=a_movie=b_movie=0;b_pak=1;last_drive=0;
    memset(data,0,sizeof data); length=24+128*12+128*16;
    word(0,PAL3_MAGIC_RESOURCE_BUNDLE);word(4,PAL3_RESOURCE_BUNDLE_VERSION);
    word(8,128);word(12,24);word(16,24+128*12);word(20,length);
    for(i=0;i<128;++i) { word(24+i*12,hash-64+i);word(28+i*12,24+128*12+i*16);word(32+i*12,16); }
}
int main(void) {
    u32 size=0; unsigned before_reads,before_seeks;
    prepare();
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==1 && size==16);
    CHECK(position==24+128*12+64*16 && live==1);
    before_reads=reads; before_seeks=seeks;
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==1);
    CHECK(reads==before_reads && seeks==before_seeks+1);
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\missing.p3s",'A',&size)==-1 && reads==before_reads);
    pal3_resource_bundle_cache_close_all(); CHECK(live==0 && closes==1);
    prepare();short_reads=1;
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==1);
    pal3_resource_bundle_cache_close_all();CHECK(live==0);
    prepare(); fail_allocation=1;
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==1 && live==0);
    prepare();word(24+12,pal3_read_u32_le(data+24));
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==-1 && live==0 && closes==1);
    prepare();word(28,0);
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==-1 && live==0);
    prepare();word(32,length);
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==-1 && live==0);
    prepare();short_reads=1;truncate_at=80;
    CHECK(pal3_resource_bundle_open("A:\\PAL3\\scene\\test.p3s",'A',&size)==-1 && live==0);
    prepare(); CHECK(pal3_asset_open_file("A:\\PAL3\\movie\\pal3op.p3v")==-1 && b_drive_opens==2);
    prepare(); { pal3_asset_result_t result;u8 shared;
        CHECK(pal3_resource_pack_open("A:\\PAL3\\scene\\test.p3s",&size,&result,&shared)==1);
        CHECK(result==PAL3_ASSET_OK && shared && b_drive_opens==2 && last_drive=='A');
        before_reads=reads;before_seeks=seeks;
        CHECK(pal3_resource_pack_open("A:\\PAL3\\scene\\test.p3s",&size,&result,&shared)==1);
        /* Missing manifest and loose member each try original + uppercase;
           the validated bundle is then reused without any further opens. */
        CHECK(reads==before_reads && seeks==before_seeks+1 && opens==5);
    }
    pal3_resource_bundle_cache_close_all();CHECK(live==0);
    /* SD installation wins when both drives contain a game. All subsequent
       asset, streaming-video and performance-slice reads stay on that drive. */
    prepare(); b_manifest=b_movie=a_movie=1;
    CHECK(pal3_asset_resource_drive()=='B' && closes==1);
    CHECK(pal3_asset_open_file("A:\\PAL3\\movie\\pal3op.p3v")==3 && last_drive=='B' && a_drive_opens==0);
    { pal3_asset_result_t result;u8 shared;u8 output[5];u32 total=0;
        CHECK(pal3_resource_pack_open("A:\\PAL3\\scene\\test.p3s",&size,&result,&shared)==1);
        CHECK(result==PAL3_ASSET_OK && shared && last_drive=='B' && a_drive_opens==0);
        word(24+128*12+64*16,0x12345678u);
        CHECK(pal3_asset_read_slice("A:\\PAL3\\scene\\test.p3s",1,output,5,&total));
        CHECK(total==16 && output[0]==0x56 && output[1]==0x34 && output[2]==0x12 && a_drive_opens==0);
    }
    pal3_resource_bundle_cache_close_all();CHECK(live==0);
    prepare();b_manifest=1;a_movie=1;
    CHECK(pal3_asset_open_file("A:\\PAL3\\movie\\pal3op.p3v")==-1 && a_drive_opens==0);
    prepare();b_manifest=1;b_pak=0;
    {pal3_asset_result_t result;u8 shared;
        CHECK(pal3_resource_pack_open("A:\\PAL3\\scene\\test.p3s",&size,&result,&shared)==-1);
        CHECK(result==PAL3_ASSET_ERR_OPEN && a_drive_opens==0 && live==0);
    }
    prepare();a_movie=1;
    CHECK(pal3_asset_resource_drive()=='A');
    CHECK(pal3_asset_open_file("A:\\PAL3\\movie\\pal3op.p3v")==3 && last_drive=='A' && b_drive_opens==2);
    printf("bundle index checks=%u\n",checks); return 0;
}
