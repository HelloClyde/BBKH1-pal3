/* PAL3 lifecycle adapter for the existing H1 PS1 clock backend. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_clock_control.h"
#include "pal3_config.h"
#if PAL3_CPU_MHZ > 336
static unsigned clock_started,clock_engaged,restore_attempted;
static unsigned requested_mhz=PAL3_CPU_MHZ;
unsigned h1pal3_clock_requested_mhz(void){return requested_mhz;}
int h1pal3_clock_start(void)
{
    if(clock_started)return !clock_engaged || h1_clock_stats[2]==1u;
    pal3_config_t config;
    (void)pal3_config_load(&config);
    requested_mhz=pal3_config_cpu_mhz(&config);
    clock_started=1u;
    /* Off means no clock ownership: do not touch PLL, DMA or native PCM. */
    if(requested_mhz<=336u)return 1;
    /* Called before title/game PCM opens. Only the application's own PCM
     * channel is closed; the backend gates AIC/I2S during the transition. */
    bda_audio_stop();
#if defined(PAL3_CLOCK_START_DELAY_MS) && PAL3_CLOCK_START_DELAY_MS > 0
    u32 start=h1pal3_milliseconds();
    while((u32)(h1pal3_milliseconds()-start)<PAL3_CLOCK_START_DELAY_MS)h1pal3_pump();
#endif
    clock_engaged=1u;
    int ok=h1_clock_open(requested_mhz);
    if(!ok && h1_clock_stats[2]==4u) {
        /* open already attempted its rollback. Preserve that failure;
         * ordinary platform/emergency cleanup must not retune it again. */
        restore_attempted=1u;h1pal3_stats.error=41u;
    }
    return ok;
}
int h1pal3_clock_stop(void)
{
    if(!clock_started || !clock_engaged || restore_attempted)return h1_clock_stats[2]!=4u;
    restore_attempted=1u;
    bda_audio_stop();
    int ok=h1_clock_close();
    if(!ok)h1pal3_stats.error=41u;
    return ok;
}
#endif
