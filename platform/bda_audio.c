#include "bda_sdk.h"
#include "h1_platform.h"
static unsigned attenuation;
/* A source block is 512 signed 16-bit mono samples. No hardware volume override. */
void bda_audio_open_pcm(u32 rate,u32 bits,u32 channels) {
    if(bits!=16 || channels!=1 || rate<4000 || rate>48000) {h1pal3_stats.error=31;return;}
    if(!h1pal3_audio_open(rate))h1pal3_stats.error=32;
}
int bda_audio_ready(void) { return h1pal3_audio_ready(512); }
int bda_audio_write(const void *pcm,bda_size_t bytes) {
    const s16 *input=pcm;s16 scaled[512];unsigned count=bytes/2,i;
    if(!pcm || (bytes&1) || count>512 || !h1pal3_audio_ready(count))return -1;
    if(attenuation) {
        unsigned gain=attenuation>=63 ? 0 : 63-attenuation;
        for(i=0;i<count;++i)scaled[i]=(s16)((s32)input[i]*(s32)gain/63);
        input=scaled;
    }
    return h1pal3_audio_write(input,count)==(int)count ? (int)bytes : -1;
}
void bda_audio_stop(void) { h1pal3_audio_close(); }
int bda_audio_get_attenuation(void) { return (int)attenuation; }
void bda_audio_set_attenuation(u32 value) { attenuation=value>63 ? 63 : value; }
