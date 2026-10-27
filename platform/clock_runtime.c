/* PAL3 lifecycle adapter for the existing H1 PS1 clock backend. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_clock_control.h"
#if PAL3_CPU_MHZ > 336
static unsigned clock_started,restore_attempted;
int h1pal3_clock_start(void)
{
    if(clock_started)return h1_clock_stats[2]==1u;
    /* Called before title/game PCM opens. Only the application's own PCM
     * channel is closed; the backend gates AIC/I2S during the transition. */
    bda_audio_stop();
#if defined(PAL3_CLOCK_START_DELAY_MS) && PAL3_CLOCK_START_DELAY_MS > 0
    u32 start=h1pal3_milliseconds();
    while((u32)(h1pal3_milliseconds()-start)<PAL3_CLOCK_START_DELAY_MS)h1pal3_pump();
#endif
    clock_started=1u;
    int ok=h1_clock_open(PAL3_CPU_MHZ);
    if(!ok && h1_clock_stats[2]==4u) {
        /* open already attempted its rollback. Preserve that failure;
         * ordinary platform/emergency cleanup must not retune it again. */
        restore_attempted=1u;h1pal3_stats.error=41u;
    }
    return ok;
}
int h1pal3_clock_stop(void)
{
    if(!clock_started || restore_attempted)return h1_clock_stats[2]!=4u;
    restore_attempted=1u;
    bda_audio_stop();
    int ok=h1_clock_close();
    if(!ok)h1pal3_stats.error=41u;
    return ok;
}
#endif
