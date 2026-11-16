#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_CPU_MHZ 408
#define H1PAL3_NATIVE 1
#include "../platform/clock_runtime.c"
#include "../src/config.c"
volatile uint32_t h1_clock_stats[H1_CLOCK_STATS_WORDS];
volatile h1pal3_stats_t h1pal3_stats;
static unsigned mode,opens,closes,stops,pcm,checks,expected_rate;
static u8 file_data[64];static u32 file_size,position;static int exists,opened;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"clock lifecycle %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
char pal3_asset_resource_drive(void){return 'A';}
int bda_fs_fopen_raw(const char *p,const char *m){(void)p;if(m[0]=='r'&&!exists)return 0;opened=1;position=0;if(m[0]=='w'){exists=1;file_size=0;}return 1;}
int bda_fs_file_is_valid(int f){return f==1&&opened;}
int bda_fs_close_raw(int f){CHECK(f==1&&opened);opened=0;return 0;}
int bda_fs_read_raw(int f,void *out,bda_size_t n){CHECK(f==1&&opened);if(n>file_size-position)n=file_size-position;memcpy(out,file_data+position,n);position+=n;return (int)n;}
int bda_fs_write_raw(int f,const void *in,bda_size_t n){CHECK(f==1&&opened&&n<=64);memcpy(file_data,in,n);file_size=n;return (int)n;}
void bda_audio_stop(void){++stops;pcm=0;}
int h1_clock_open(unsigned rate){
    CHECK(rate==expected_rate && !pcm);++opens;
    h1_clock_stats[2]=mode==1u?4u:mode==2u?3u:1u;
    return mode==0u || mode==3u;
}
int h1_clock_close(void){CHECK(!pcm);++closes;h1_clock_stats[2]=mode==3u?4u:2u;return mode!=3u;}
int main(void){
    for(unsigned level=0;level<PAL3_CPU_CLOCK_LEVELS;++level)for(mode=0;mode<4;++mode){
        pal3_config_t config;pal3_config_init(&config);config.cpu_clock_level=(u8)level;
        CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK);
        clock_started=clock_engaged=restore_attempted=opens=closes=stops=0;pcm=1;
        expected_rate=level==0 ? 336:level==1 ? 384:408;
        memset((void *)h1_clock_stats,0,sizeof(h1_clock_stats));memset((void *)&h1pal3_stats,0,sizeof(h1pal3_stats));
        int active=h1pal3_clock_start();
        CHECK(h1pal3_clock_requested_mhz()==expected_rate);
        if(!level){
            CHECK(active && h1pal3_clock_start() && h1pal3_clock_stop() && h1pal3_clock_stop());
            CHECK(!opens && !closes && !stops && pcm && !clock_engaged && !h1_clock_stats[2]);continue;
        }
        CHECK(active==(mode==0u || mode==3u));CHECK(opens==1 && stops==1 && !pcm);
        config.cpu_clock_level=PAL3_CPU_CLOCK_OFF;CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK);
        (void)h1pal3_clock_start();CHECK(opens==1 && h1pal3_clock_requested_mhz()==expected_rate);
        pcm=1;int restored=h1pal3_clock_stop();(void)h1pal3_clock_stop();
        CHECK(restored==(mode==0u || mode==2u));
        CHECK(closes==(mode==1u?0u:1u));
        if(mode==1u || mode==3u)CHECK(h1pal3_stats.error==41u);
    }
    printf("clock lifecycle PASS: %u checks, off has no clock/PCM writes, 384/408 selected at boot, restart-only changes and rollback ownership\n",checks);
    return 0;
}
