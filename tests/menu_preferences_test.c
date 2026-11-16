#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/config.c"
static u8 file_data[64];static u32 file_size,position;static int exists,opened;
#define CHECK(c) do{if(!(c)){fprintf(stderr,"menu preference line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
char pal3_asset_resource_drive(void){return 'A';}
static int same(const char *a,const char *b){while(*a && *a==*b){++a;++b;}return *a==*b;}
int bda_fs_fopen_raw(const char *path,const char *mode){if(same(path,PAL3_CONFIG_LEGACY_PATH))return 0;CHECK(same(path,PAL3_CONFIG_PATH));if(mode[0]=='r' && !exists)return 0;opened=1;position=0;if(mode[0]=='w'){exists=1;file_size=0;}return 1;}
int bda_fs_file_is_valid(int file){return file==1 && opened;}
int bda_fs_close_raw(int file){CHECK(file==1 && opened);opened=0;return 0;}
int bda_fs_read_raw(int file,void *out,bda_size_t n){CHECK(file==1 && opened);if(n>file_size-position)n=file_size-position;memcpy(out,file_data+position,n);position+=n;return (int)n;}
int bda_fs_write_raw(int file,const void *in,bda_size_t n){CHECK(file==1 && opened);CHECK(n<=64);memcpy(file_data,in,n);file_size=n;return (int)n;}
int main(void){
    pal3_config_t config;pal3_config_disk_t old;
    const u8 default_level=PAL3_CPU_CLOCK_OFF;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT && config.music_volume==10 && config.sfx_volume==10);
    CHECK(config.cpu_clock_level==default_level);
    memset(&old,0,sizeof(old));old.magic=PAL3_CONFIG_MAGIC;old.format_version=1;old.size=28;
    old.rotation=1;old.touch_opacity=87;old.edge_aa=1;old.bilinear_filter=1;
    old.payload_crc32=pal3_config_crc32(&old.rotation,16);
    memcpy(file_data,&old,28);file_size=28;exists=1;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK);
    CHECK(config.rotation==1 && config.touch_opacity==87 && config.edge_aa && config.bilinear_filter);
    CHECK(config.music_volume==10 && config.sfx_volume==10 && config.cpu_clock_level==default_level);
    old.format_version=2;old.size=36;old.music_volume=0;old.sfx_volume=37;
    old.payload_crc32=pal3_config_crc32(&old.rotation,24);
    memcpy(file_data,&old,36);file_size=36;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK);
    CHECK(config.music_volume==0 && config.sfx_volume==37 && config.cpu_clock_level==default_level);
    for(u8 level=0;level<PAL3_CPU_CLOCK_LEVELS;++level){
        config.cpu_clock_level=level;
        CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK && file_size==40);
        memset(&config,0,sizeof(config));CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK);
        CHECK(config.music_volume==0 && config.sfx_volume==37 && config.rotation==1 && config.edge_aa);
        CHECK(config.cpu_clock_level==level);
        CHECK(pal3_config_cpu_mhz(&config)==(level==0 ? 336u:level==1 ? 384u:408u));
    }
    /* Removing a saved 408 MHz preference must recover without recreating it. */
    exists=0;CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT);
    CHECK(config.cpu_clock_level==PAL3_CPU_CLOCK_OFF && pal3_config_cpu_mhz(&config)==336u);
    CHECK(!exists && !opened);exists=1;
    file_data[28]^=1;CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT);
    CHECK(config.music_volume==10 && config.sfx_volume==10 && config.cpu_clock_level==default_level);
    file_data[28]^=1;file_size=39;CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT);
    CHECK(config.cpu_clock_level==PAL3_CPU_CLOCK_OFF);
    old.format_version=3;old.size=40;old.cpu_clock_level=3;
    old.payload_crc32=pal3_config_crc32(&old.rotation,28);
    memcpy(file_data,&old,40);file_size=40;
    CHECK(pal3_config_load(&config)==PAL3_CONFIG_DEFAULT && config.cpu_clock_level==default_level);
    config.music_volume=101;CHECK(pal3_config_save(&config)==PAL3_CONFIG_ERR_WRITE && !opened);
    config.music_volume=10;config.cpu_clock_level=3;
    CHECK(pal3_config_save(&config)==PAL3_CONFIG_ERR_WRITE && !opened);
    puts("V1/V2 migration, V3 clock/volume persistence, CRC/truncation/range rejection passed");return 0;
}
