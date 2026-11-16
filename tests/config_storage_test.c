#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/config.c"

enum { DATA_A, DATA_B, LEGACY, FILES };
static u8 data[FILES][64];
static u32 sizes[FILES], reads[FILES], writes[FILES], position, checks;
static int present[FILES], opened, write_fail, short_write;
static char selected_drive = 'A';
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"config storage line %d: %s\n",__LINE__,#c);exit(1);}}while(0)

void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
char pal3_asset_resource_drive(void){return selected_drive;}
static int same(const char *a,const char *b){while(*a && *a==*b){++a;++b;}return *a==*b;}
static int path_id(const char *path)
{
    if(same(path,PAL3_CONFIG_PATH))return DATA_A;
    if(same(path,"B:\\PAL3\\PAL3CFG.DAT"))return DATA_B;
    CHECK(same(path,PAL3_CONFIG_LEGACY_PATH));return LEGACY;
}
int bda_fs_fopen_raw(const char *path,const char *mode)
{
    int id=path_id(path);CHECK(!opened);position=0u;
    if(mode[0]=='r'){
        CHECK(same(mode,"rb"));++reads[id];if(!present[id])return 0;
    }else{
        CHECK(id!=LEGACY && same(mode,"wb"));
        if(write_fail)return 0;
        ++writes[id];present[id]=1;sizes[id]=0u;
    }
    opened=id+1;return opened;
}
int bda_fs_file_is_valid(int f){return f>0 && f==opened;}
int bda_fs_close_raw(int f){CHECK(f==opened && f>0);opened=0;return 0;}
int bda_fs_read_raw(int f,void *out,bda_size_t n)
{
    int id=f-1;CHECK(f==opened && id>=0 && id<FILES);
    if(n>sizes[id]-position)n=sizes[id]-position;
    memcpy(out,data[id]+position,n);position+=n;return (int)n;
}
int bda_fs_write_raw(int f,const void *in,bda_size_t n)
{
    int id=f-1;CHECK(f==opened && id>=0 && id<LEGACY && n<=64u);
    if(short_write && n)--n;
    memcpy(data[id],in,n);sizes[id]=n;return (int)n;
}

int main(void)
{
    pal3_config_t c;u8 legacy_bytes[40];
    selected_drive='B';
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_DEFAULT);
    CHECK(c.cpu_clock_level==PAL3_CPU_CLOCK_OFF && reads[DATA_A]==0u);
    CHECK(reads[DATA_B]==1u && reads[LEGACY]==1u && !present[DATA_B]);

    /* Prepare an old root preference with overclock enabled. */
    selected_drive='A';pal3_config_init(&c);
    c.music_volume=23u;c.sfx_volume=37u;c.rotation=1;c.cpu_clock_level=PAL3_CPU_CLOCK_408;
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_OK);
    memcpy(data[LEGACY],data[DATA_A],40u);sizes[LEGACY]=40u;present[LEGACY]=1;
    memcpy(legacy_bytes,data[LEGACY],40u);present[DATA_A]=0;
    selected_drive='B';
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_OK);
    CHECK(c.music_volume==23u && c.sfx_volume==37u && c.rotation==1);
    CHECK(c.cpu_clock_level==PAL3_CPU_CLOCK_OFF && !present[DATA_B]);

    /* Save/reload uses B only. Existing A data and root cannot override it. */
    c.cpu_clock_level=PAL3_CPU_CLOCK_384;
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_OK && sizes[DATA_B]==40u);
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_OK && c.cpu_clock_level==PAL3_CPU_CLOCK_384);
    selected_drive='A';c.music_volume=58u;c.cpu_clock_level=PAL3_CPU_CLOCK_408;
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_OK);
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_OK && c.music_volume==58u && c.cpu_clock_level==PAL3_CPU_CLOCK_408);
    selected_drive='B';u32 a_reads=reads[DATA_A],root_reads=reads[LEGACY];
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_OK && c.music_volume==23u && c.cpu_clock_level==PAL3_CPU_CLOCK_384);
    CHECK(reads[DATA_A]==a_reads && reads[LEGACY]==root_reads);

    /* Deleting B config must recover even with saved overclock on A/root. */
    present[DATA_B]=0;
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_OK && c.cpu_clock_level==PAL3_CPU_CLOCK_OFF);
    CHECK(c.music_volume==23u && !present[DATA_B] && reads[DATA_A]==a_reads);
    CHECK(!memcmp(data[LEGACY],legacy_bytes,40u) && writes[LEGACY]==0u);

    /* A damaged new config resets, without resurrecting old root settings. */
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_OK);
    data[DATA_B][28]^=1u;root_reads=reads[LEGACY];
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_DEFAULT && c.cpu_clock_level==PAL3_CPU_CLOCK_OFF);
    CHECK(c.music_volume==10u && reads[LEGACY]==root_reads);
    write_fail=1;
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_ERR_OPEN && writes[LEGACY]==0u);
    write_fail=0;short_write=1;
    CHECK(pal3_config_save(&c)==PAL3_CONFIG_ERR_WRITE);
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_DEFAULT && reads[LEGACY]==root_reads);
    short_write=0;

    /* Completely fresh A installation stays off and does not create files. */
    present[DATA_A]=present[LEGACY]=0;selected_drive='A';
    CHECK(pal3_config_load(&c)==PAL3_CONFIG_DEFAULT && c.cpu_clock_level==PAL3_CPU_CLOCK_OFF);
    CHECK(!present[DATA_A] && !present[LEGACY] && !opened);
    printf("config storage PASS: %u checks; A/B isolation, legacy read-only, deletion recovery, CRC and write failures\n",checks);
    return 0;
}
