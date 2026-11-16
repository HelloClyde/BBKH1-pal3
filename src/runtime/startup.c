#include "h1_platform.h"
#include "pal3_diagnostics.h"
int bda_main(void);
int h1_app_main(void)
{
    int status;
#if defined(H1PAL3_NATIVE) && defined(PAL3_BOOT_TRACE) && PAL3_BOOT_TRACE
    pal3_log_reset();
    pal3_boot_checkpoint("STARTUP=ENTRY");
#endif
    h1pal3_platform_init();
    pal3_boot_checkpoint("STARTUP=TIMER_READY");
    status = bda_main();
    h1pal3_platform_shutdown();
    return status;
}
