#include <stdio.h>
#include <string.h>
#include "pal3_asset.h"

static pal3_asset_bundle_t assets;
static pal3_script_asset_t script;
static pal3_script_procedure_disk_t procedures[5];
static const char names[] = "_m06_2\0_ylf_m06_2\0T_m06\0T_m01\0T_m060\0";
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static void set_name(char *target, const char *name)
{ memcpy(target, name, strlen(name) + 1); }

int main(void)
{
    unsigned index;
    unsigned offset = 0;
    script.procedures = procedures;
    script.procedure_count = 5;
    script.constants = (const u8 *)names;
    script.constants_size = sizeof names;
    for (index=0; index<5; ++index) {
        procedures[index].procedure_id = 900 + index;
        procedures[index].name_offset = offset;
        offset += (unsigned)strlen(names + offset) + 1;
    }
    assets.script = &script;
    set_name(assets.current_scene, "M06");
    set_name(assets.current_subscene, "2");
    CHECK(pal3_asset_scene_initializer(&assets) == 900);
    CHECK(pal3_asset_scene_navigation_hint(&assets) == 901);
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 902);
    /* The orb belongs to a maze, whereas the bee belongs to a subscene. */
    set_name(assets.current_subscene, "4");
    CHECK(pal3_asset_scene_navigation_hint(&assets) == 0);
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 902);
    set_name(assets.current_scene, "m01");
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 903);
    set_name(assets.current_scene, "M060");
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 904);
    set_name(assets.current_scene, "M17");
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 0);
    set_name(assets.current_scene, "../M06");
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 0);
    assets.script = 0;
    CHECK(pal3_asset_scene_maze_entrance(&assets) == 0);
    CHECK(pal3_asset_scene_maze_entrance(0) == 0);
    printf("field route checks=%u\n", checks);
    return 0;
}
