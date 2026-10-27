#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/config.c"
static u8 file_data[64];static u32 file_size,position;static int exists,opened;
#define CHECK(c) do{if(!(c)){fprintf(stderr,"menu preference line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
int bda_fs_fopen_raw(const char *path,const char *mode){(void)path;if(mode[0]=='r' && !exists)return 0;opened=1;position=0;if(mode[0]=='w'){exists=1;file_size=0;}return 1;}
int bda_fs_file_is_valid(int file){return file==1 && opened;}
int bda_fs_close_raw(int file){CHECK(file==1 && opened);opened=0;return 0;}
int bda_fs_read_raw(int file,void *out,bda_size_t n){CHECK(file==1 && opened);if(n>file_size-position)n=file_size-position;memcpy(out,file_data+position,n);position+=n;return (int)n;}
int bda_fs_write_raw(int file,const void *in,bda_size_t n){CHECK(file==1 && opened);CHECK(n<=64);memcpy(file_data,in,n);file_size=n;return (int)n;}
int main(void){
    pal3_config_t config;pal3_config_disk_t old;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT && config.music_volume==10 && config.sfx_volume==10);
    memset(&old,0,sizeof(old));old.magic=PAL3_CONFIG_MAGIC;old.format_version=1;old.size=28;
    old.rotation=1;old.touch_opacity=87;old.edge_aa=1;old.bilinear_filter=1;
    old.payload_crc32=pal3_config_crc32(&old.rotation,16);
    memcpy(file_data,&old,28);file_size=28;exists=1;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK);
    CHECK(config.rotation==1 && config.touch_opacity==87 && config.edge_aa && config.bilinear_filter);
    CHECK(config.music_volume==10 && config.sfx_volume==10);
    config.music_volume=0;config.sfx_volume=37;
    CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK && file_size==36);
    memset(&config,0,sizeof(config));CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK);
    CHECK(config.music_volume==0 && config.sfx_volume==37 && config.rotation==1 && config.edge_aa);
    file_data[28]^=1;CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT);
    CHECK(config.music_volume==10 && config.sfx_volume==10);
    file_data[28]^=1;file_size=35;CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT);
    config.music_volume=101;CHECK(pal3_config_save(&config)==PAL3_CONFIG_ERR_WRITE && !opened);
    puts("V1 migration, V2 volume persistence, CRC/truncation/range rejection passed");return 0;
}
