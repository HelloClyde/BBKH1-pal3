#ifndef PAL3_FRONTEND_H
#define PAL3_FRONTEND_H
#include "pal3_asset.h"
#include "pal3_platform.h"

/* Matches the main loop's NEW=0, LOAD=1, EXIT=4 protocol. */
int pal3_frontend_run(pal3_platform_t *platform,
    pal3_asset_bundle_t *assets, const char *status);
u8 pal3_frontend_load_slot(void);
#endif
