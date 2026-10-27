#include <stdio.h>
#include <stdlib.h>
#define PAL3_AUDIO_FAST_RESAMPLE 1
#include "../platform/h1_audio.c"
volatile h1pal3_stats_t h1pal3_stats;
#define CHECK(c) do{if(!(c)){fprintf(stderr,"resample line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static int16_t signal(unsigned n){return (int16_t)((n*97u+31u)&65535u);}
int main(void)
{
    static const unsigned rates[]={8000u,11025u,16000u,32000u},chunks[]={1u,17u,128u,257u};
    int16_t input[257];unsigned checks=0;
    for(unsigned r=0;r<4;++r){
        rate=rates[r];active=1;paused=playing=phase=queued=used=0;
        unsigned processed=0,total=0,iteration=0;
        while(processed<rate*3u){
            unsigned n=chunks[iteration++%4u];if(n>rate*3u-processed)n=rate*3u-processed;
            for(unsigned j=0;j<n;++j)input[j]=signal(processed+j);
            CHECK(gba_audio_write(input,n)==n);
            unsigned expected=(unsigned)(((uint64_t)(processed+n)*OUTPUT_RATE)/rate);
            CHECK(queued==expected-total && used==queued && !playing);
            for(unsigned j=0;j<queued;++j){
                unsigned source=(unsigned)(((uint64_t)(total+j+1u)*rate+OUTPUT_RATE-1u)/OUTPUT_RATE)-1u;
                CHECK(samples[0][j]==signal(source));++checks;
            }
            total=expected;processed+=n;
            CHECK(phase==(unsigned)(((uint64_t)processed*OUTPUT_RATE)%rate));
            used=queued=0;
        }
        CHECK(total==OUTPUT_RATE*3u && !phase && !dropped && !failures && !underruns);
    }
    printf("sample hold timing, pitch and batch continuity passed: %u samples\n",checks);
    return 0;
}
