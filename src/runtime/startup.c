#include "h1_platform.h"
int bda_main(void);
int h1_app_main(void)
{
    int status;
    h1pal3_platform_init();
    status = bda_main();
    h1pal3_platform_shutdown();
    return status;
}
