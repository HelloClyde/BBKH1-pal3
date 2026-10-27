#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_CPU_MHZ 408
#include "../platform/clock_runtime.c"
volatile uint32_t h1_clock_stats[H1_CLOCK_STATS_WORDS];
volatile h1pal3_stats_t h1pal3_stats;
static unsigned mode,opens,closes,stops,pcm,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"clock lifecycle %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void bda_audio_stop(void){++stops;pcm=0;}
int h1_clock_open(unsigned rate){
    CHECK(rate==408 && !pcm);++opens;
    h1_clock_stats[2]=mode==1u?4u:mode==2u?3u:1u;
    return mode==0u || mode==3u;
}
int h1_clock_close(void){CHECK(!pcm);++closes;h1_clock_stats[2]=mode==3u?4u:2u;return mode!=3u;}
int main(void){
    for(mode=0;mode<4;++mode){
        clock_started=restore_attempted=opens=closes=stops=0;pcm=1;
        memset((void *)h1_clock_stats,0,sizeof(h1_clock_stats));memset((void *)&h1pal3_stats,0,sizeof(h1pal3_stats));
        int active=h1pal3_clock_start();CHECK(active==(mode==0u || mode==3u));CHECK(opens==1 && stops==1 && !pcm);
        (void)h1pal3_clock_start();CHECK(opens==1);
        pcm=1;int restored=h1pal3_clock_stop();(void)h1pal3_clock_stop();
        CHECK(restored==(mode==0u || mode==2u));
        CHECK(closes==(mode==1u?0u:1u));
        if(mode==1u || mode==3u)CHECK(h1pal3_stats.error==41u);
    }
    printf("clock lifecycle PASS: %u checks, PCM quiescence, idempotent cleanup and no retune after failed rollback\n",checks);
    return 0;
}
