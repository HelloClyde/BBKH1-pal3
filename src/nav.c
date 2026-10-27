#include "pal3_nav.h"

pal3_nav_result_t pal3_nav_world_to_cell(
    const pal3_scene_asset_t *scene,
    u32 layer_index,
    s32 world_x_q16,
    s32 world_z_q16,
    u32 *cell_x,
    u32 *cell_z
)
{
    const pal3_nav_layer_disk_t *layer;
    s32 relative_x;
    s32 relative_z;
    u32 x;
    u32 z;
    if (!scene || !scene->nav_layers ||
        layer_index >= scene->nav_layer_count)
        return PAL3_NAV_BAD_LAYER;
    layer = &scene->nav_layers[layer_index];
    if (layer->step_x_q16 <= 0 || layer->step_z_q16 <= 0)
        return PAL3_NAV_BAD_LAYER;
    relative_x = world_x_q16 - layer->origin_x_q16;
    relative_z = world_z_q16 - layer->origin_z_q16;
    if (relative_x < 0 || relative_z < 0)
        return PAL3_NAV_OUTSIDE;
    x = (u32)relative_x / (u32)layer->step_x_q16;
    z = (u32)relative_z / (u32)layer->step_z_q16;
    if (x >= layer->width || z >= layer->height)
        return PAL3_NAV_OUTSIDE;
    if (cell_x)
        *cell_x = x;
    if (cell_z)
        *cell_z = z;
    return PAL3_NAV_OK;
}

pal3_nav_result_t pal3_nav_sample(
    const pal3_scene_asset_t *scene,
    u32 layer_index,
    s32 world_x_q16,
    s32 world_z_q16,
    s16 *height,
    u16 *distance_to_border
)
{
    const pal3_nav_layer_disk_t *layer;
    const pal3_nav_cell_disk_t *cell;
    u32 cell_x;
    u32 cell_z;
    u32 cell_index;
    pal3_nav_result_t coordinate_result;

    if (!scene || !scene->nav_layers || !scene->nav_cells ||
        layer_index >= scene->nav_layer_count)
        return PAL3_NAV_BAD_LAYER;
    layer = &scene->nav_layers[layer_index];
    coordinate_result = pal3_nav_world_to_cell(
        scene,
        layer_index,
        world_x_q16,
        world_z_q16,
        &cell_x,
        &cell_z
    );
    if (coordinate_result != PAL3_NAV_OK)
        return coordinate_result;
    if (cell_z > 0xffffffffu / layer->width)
        return PAL3_NAV_BAD_LAYER;
    cell_index = layer->first_cell + cell_z * layer->width + cell_x;
    if (cell_index >= scene->nav_cell_count)
        return PAL3_NAV_BAD_LAYER;
    cell = &scene->nav_cells[cell_index];
    if (height)
        *height = cell->height;
    if (distance_to_border)
        *distance_to_border = cell->distance_to_border;
    return cell->distance_to_border == 0u
        ? PAL3_NAV_BLOCKED : PAL3_NAV_OK;
}
