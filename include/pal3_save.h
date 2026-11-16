#ifndef PAL3_SAVE_H
#define PAL3_SAVE_H

#include "pal3_asset.h"
#include "pal3_game.h"
#include "pal3_sce_vm.h"

/* Logical PAL3 paths are mapped to the H1 game data directory. */
#define PAL3_SAVE_PATH "A:\\PAL3\\PAL3SAVE.DAT"
#define PAL3_SAVE_PATH_CAPACITY 24u

typedef enum pal3_save_result {
    PAL3_SAVE_OK = 0,
    PAL3_SAVE_ERR_ARGUMENT = 1,
    PAL3_SAVE_ERR_OPEN = 2,
    PAL3_SAVE_ERR_READ = 3,
    PAL3_SAVE_ERR_WRITE = 4,
    PAL3_SAVE_ERR_EMPTY = 5,
    PAL3_SAVE_ERR_SCENE = 6,
    PAL3_SAVE_ERR_POSITION = 7,
    PAL3_SAVE_ERR_GLOBALS = 8
} pal3_save_result_t;

pal3_save_result_t pal3_save_write(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm,
    const pal3_audio_t *audio
);
pal3_save_result_t pal3_save_read(
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_sce_vm_t *vm,
    pal3_audio_t *audio
);
const char *pal3_save_result_text(pal3_save_result_t result);
/* Twenty UI slots, retaining the legacy file as the latest-save entry. */
#define PAL3_UI_SAVE_SLOT_COUNT 20u
int pal3_save_slot_exists(u8 slot);
int pal3_save_slot_fingerprint(u8 slot,u32 *fingerprint);
/* Read previews beside the selected save; writes follow the resource drive. */
int pal3_save_slot_preview_path(u8 slot, int writing,
    char path[PAL3_SAVE_PATH_CAPACITY]);
pal3_save_result_t pal3_save_write_slot(u8 slot,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_sce_vm_t *vm,const pal3_audio_t *audio);
pal3_save_result_t pal3_save_read_slot(u8 slot,
    pal3_asset_bundle_t *assets,pal3_game_t *game,
    pal3_sce_vm_t *vm,pal3_audio_t *audio);

#endif
