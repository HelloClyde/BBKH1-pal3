#include "bda_sdk.h"
#include "pal3_diagnostics.h"
#include "pal3_save.h"

/* Scoped path override for synchronous, single-threaded slot I/O. */
static char g_save_slot_path[PAL3_SAVE_PATH_CAPACITY];
static const char *pal3_save_current_path(void)
{ return g_save_slot_path[0] ? g_save_slot_path : PAL3_SAVE_PATH; }

static void pal3_save_make_path(char path[PAL3_SAVE_PATH_CAPACITY],
    int slot, int preview, int legacy)
{
    const char *prefix=legacy ? "A:\\" : "A:\\PAL3\\";
    const char *name=slot<0 ? "PAL3SAVE.DAT" :
        preview ? "PAL3P000.DAT" : "PAL3S000.DAT";
    u32 i=0u,n=0u;
    while(prefix[i])path[n++]=prefix[i++];
    for(i=0u;name[i];++i)path[n+i]=name[i];
    path[n+i]='\0';
    if(!legacy && pal3_asset_resource_drive()=='B')path[0]='B';
    if(slot>=0) {
        path[n+6u]=(char)('0'+slot/10);
        path[n+7u]=(char)('0'+slot%10);
    }
}

/* Resolve once per load so all snapshot extensions use the same file. An
 * existing invalid new save remains an error, rather than loading stale data. */
static int pal3_save_select_read(int slot)
{
    int legacy,file;
    for(legacy=0;legacy<2;++legacy) {
        pal3_save_make_path(g_save_slot_path,slot,0,legacy);
        file=bda_fs_fopen_raw(g_save_slot_path,"rb");
        if(bda_fs_file_is_valid(file)) {
            (void)bda_fs_close_raw(file);return 1;
        }
    }
    if(slot==0)return pal3_save_select_read(-1);
    return 0;
}

int pal3_save_slot_preview_path(u8 slot,int writing,
    char path[PAL3_SAVE_PATH_CAPACITY])
{
    if(slot>=PAL3_UI_SAVE_SLOT_COUNT || !path)return 0;
    if(writing)pal3_save_make_path(path,slot,1,0);
    else {
        int found=pal3_save_select_read(slot);
        if(found) {
            int legacy=g_save_slot_path[7]!='\\';
            pal3_save_make_path(path,slot,1,legacy);
        }
        g_save_slot_path[0]='\0';
        if(!found)return 0;
    }
    return 1;
}

#define PAL3_SAVE_MAGIC PAL3_FOURCC('P', '3', 'V', '\0')
#define PAL3_SAVE_VERSION_V1 1u
#define PAL3_SAVE_VERSION_V2 2u
#define PAL3_SAVE_VERSION_V3 3u
#define PAL3_SAVE_VERSION_V4 4u
#define PAL3_SAVE_VERSION 5u
#define PAL3_SAVE_LEGACY_SWITCH_CAPACITY 32u
#define PAL3_SAVE_SWITCH_MAGIC PAL3_FOURCC('P', '3', 'S', '\0')
#define PAL3_SAVE_SWITCH_VERSION 1u
#define PAL3_SAVE_WORLD_MAGIC PAL3_FOURCC('P', '3', 'W', '\0')
#define PAL3_SAVE_WORLD_VERSION 1u
#define PAL3_SAVE_SLOT_COUNT 2u
#define PAL3_SAVE_EXTENSION_MAGIC \
    PAL3_FOURCC('P', '3', 'X', '\0')
#define PAL3_SAVE_EXTENSION_VERSION_V1 1u
#define PAL3_SAVE_EXTENSION_VERSION_V2 2u
#define PAL3_SAVE_EXTENSION_VERSION_V3 3u
#define PAL3_SAVE_EXTENSION_VERSION_V4 4u
#define PAL3_SAVE_EXTENSION_VERSION_V5 5u
#define PAL3_SAVE_EXTENSION_VERSION_V6 6u
#define PAL3_SAVE_EXTENSION_VERSION_V7 7u
#define PAL3_SAVE_EXTENSION_VERSION 8u
#define PAL3_SAVE_EQUIPMENT_MAGIC \
    PAL3_FOURCC('P', '3', 'E', '\0')
#define PAL3_SAVE_EQUIPMENT_VERSION_V1 1u
#define PAL3_SAVE_EQUIPMENT_VERSION_V2 2u
#define PAL3_SAVE_EQUIPMENT_VERSION 3u
#define PAL3_SAVE_PAWNSHOP_MAGIC \
    PAL3_FOURCC('P', '3', 'H', '\0')
#define PAL3_SAVE_PAWNSHOP_VERSION 1u
#define PAL3_SAVE_ROTATION_MAGIC \
    PAL3_FOURCC('P', '3', 'R', '\0')
#define PAL3_SAVE_ROTATION_VERSION 1u
#define PAL3_SAVE_PAWNSHOP_V2_INVESTMENT_MASK 0x0007ffffu
#define PAL3_SAVE_PAWNSHOP_V2_MANAGE_SHIFT 19u
#define PAL3_SAVE_PAWNSHOP_V2_PERIOD_SHIFT 21u
#define PAL3_SAVE_PAWNSHOP_V2_ACCRUAL_SHIFT 23u
#define PAL3_SAVE_PAWNSHOP_V2_UNHOCK_SHIFT 25u
#define PAL3_SAVE_PAWNSHOP_V2_VALUE_MASK 0x07ffffffu
#define PAL3_SAVE_PAWNSHOP_LEVEL_MASK 0x00000007u
#define PAL3_SAVE_PAWNSHOP_MANAGE_SHIFT 3u
#define PAL3_SAVE_PAWNSHOP_PERIOD_SHIFT 5u
#define PAL3_SAVE_PAWNSHOP_ACCRUAL_SHIFT 7u
#define PAL3_SAVE_PAWNSHOP_UNHOCK_SHIFT 9u
#define PAL3_SAVE_PAWNSHOP_DIVIDEND_SHIFT 11u
#define PAL3_SAVE_PAWNSHOP_STOCK_EPOCH_SHIFT 15u
#define PAL3_SAVE_PAWNSHOP_STOCK_MASK_SHIFT 19u
#define PAL3_SAVE_PAWNSHOP_STOCK_MASK 0x000003ffu
#define PAL3_SAVE_PAWNSHOP_VALUE_MASK 0x1fffffffu
#define PAL3_SAVE_FEATURE_SWORD_ENABLED 1u
#define PAL3_SAVE_FEATURE_JUSTICE_BOOK_ENABLED 2u
#define PAL3_SAVE_FEATURE_CAVE_WINS_SHIFT 2u
#define PAL3_SAVE_FEATURE_CAVE_WINS_MASK (7u << 2u)
#define PAL3_SAVE_FEATURE_SWORD_SKILL_ENABLED (1u << 5u)
#define PAL3_SAVE_FEATURE_MASK \
    (PAL3_SAVE_FEATURE_SWORD_ENABLED | \
     PAL3_SAVE_FEATURE_JUSTICE_BOOK_ENABLED | \
     PAL3_SAVE_FEATURE_CAVE_WINS_MASK | \
     PAL3_SAVE_FEATURE_SWORD_SKILL_ENABLED)
#define PAL3_SAVE_LEGACY_SKILL_CAPACITY 16u
#define PAL3_SAVE_LEGACY_INVENTORY_CAPACITY 96u
#define PAL3_SAVE_MUSIC_STATE_PRESENT 0x80000000u
#define PAL3_SAVE_MUSIC_STATE_VARIANT_A 0x00000100u
#define PAL3_SAVE_MUSIC_STATE_PAYLOAD_MASK 0x000001ffu

typedef struct __attribute__((packed, aligned(4)))
pal3_save_global_v1_disk {
    s32 id;
    s32 value;
} pal3_save_global_v1_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_payload_v1_disk {
    char scene[8];
    char subscene[8];
    s32 world_x_q16;
    s32 world_z_q16;
    s32 world_y;
    s32 facing_x_q15;
    s32 facing_z_q15;
    u32 nav_layer;
    u32 global_count;
    pal3_save_global_v1_disk_t globals[
        PAL3_SCE_GLOBAL_CAPACITY
    ];
} pal3_save_payload_v1_disk_t;

typedef struct __attribute__((packed))
pal3_save_global_v2_disk {
    s16 id;
    s32 value;
} pal3_save_global_v2_disk_t;

typedef struct __attribute__((packed))
pal3_save_switch_v2_disk {
    u32 scene_key;
    u16 object_id;
    u8 value;
    u8 reserved;
} pal3_save_switch_v2_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_payload_v2_disk {
    char scene[8];
    char subscene[8];
    s32 world_x_q16;
    s32 world_z_q16;
    s32 facing_x_q15;
    s32 facing_z_q15;
    u32 nav_layer;
    u32 global_count;
    u32 switch_count;
    pal3_save_global_v2_disk_t globals[
        PAL3_SCE_GLOBAL_CAPACITY
    ];
    pal3_save_switch_v2_disk_t switches[
        PAL3_SAVE_LEGACY_SWITCH_CAPACITY
    ];
} pal3_save_payload_v2_disk_t;

typedef struct __attribute__((packed))
pal3_save_switch_v3_disk {
    u32 scene_key;
    u8 object_id;
    u8 value;
} pal3_save_switch_v3_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_payload_v3_disk {
    char scene[8];
    char subscene[8];
    s32 world_x_q16;
    s32 world_z_q16;
    s32 facing_x_q15;
    s32 facing_z_q15;
    u32 nav_layer;
    u32 global_count;
    u32 switch_count;
    pal3_save_global_v2_disk_t globals[
        PAL3_SCE_GLOBAL_CAPACITY
    ];
    pal3_save_switch_v3_disk_t switches[
        PAL3_SAVE_LEGACY_SWITCH_CAPACITY
    ];
    u32 treasure_open_words[PAL3_TREASURE_STATE_WORDS];
} pal3_save_payload_v3_disk_t;

typedef union pal3_save_payload_disk {
    pal3_save_payload_v1_disk_t v1;
    pal3_save_payload_v2_disk_t v2;
    pal3_save_payload_v3_disk_t v3;
    u8 bytes[1068];
} pal3_save_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_payload_disk_t payload;
} pal3_save_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_file_disk {
    pal3_save_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_file_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_party_extension_v2_disk {
    u32 actor_id;
    u32 experience;
    s32 current_hp;
    s32 current_sp;
    s32 current_mp;
    s32 attributes[12];
    u32 skill_ids[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u8 skill_levels[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u8 level;
    u8 skill_count;
    u8 formation_slot;
    u8 reserved;
} pal3_save_party_extension_v2_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_party_extension_v3_disk {
    u32 actor_id;
    u32 experience;
    s32 current_hp;
    s32 current_sp;
    s32 current_mp;
    s32 attributes[12];
    u32 skill_ids[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u8 packed_skill_levels[
        PAL3_SAVE_LEGACY_SKILL_CAPACITY / 2u
    ];
    u32 persistent_status_mask;
    u32 status_reserved;
    u8 level;
    u8 skill_count;
    u8 formation_slot;
    u8 reserved;
} pal3_save_party_extension_v3_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_party_extension_v4_disk {
    u32 actor_id;
    u32 experience;
    s32 current_hp;
    s32 current_sp;
    s32 current_mp;
    s32 attributes[12];
    u16 skill_ids[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u8 packed_skill_levels[
        PAL3_SAVE_LEGACY_SKILL_CAPACITY / 2u
    ];
    u8 skill_usage_counts[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u32 persistent_status_mask;
    u8 future_reserved[20];
    u8 level;
    u8 skill_count;
    u8 formation_slot;
    u8 reserved;
} pal3_save_party_extension_v4_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_party_extension_v5_disk {
    u32 actor_id;
    u32 experience;
    s32 current_hp;
    s32 current_sp;
    s32 current_mp;
    s32 attributes[12];
    u16 skill_ids[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u8 packed_skill_levels[
        PAL3_SAVE_LEGACY_SKILL_CAPACITY / 2u
    ];
    u8 skill_usage_counts[PAL3_SAVE_LEGACY_SKILL_CAPACITY];
    u32 persistent_status_mask;
    s32 progression_values[5];
    u8 level;
    u8 skill_count;
    u8 formation_slot;
    u8 reserved;
} pal3_save_party_extension_v5_disk_t;

typedef pal3_save_party_extension_v5_disk_t
    pal3_save_party_extension_v6_disk_t;
typedef pal3_save_party_extension_v5_disk_t
    pal3_save_party_extension_v7_disk_t;
typedef pal3_save_party_extension_v5_disk_t
    pal3_save_party_extension_v8_disk_t;

typedef union pal3_save_party_extension_disk {
    pal3_save_party_extension_v2_disk_t v2;
    pal3_save_party_extension_v3_disk_t v3;
    pal3_save_party_extension_v4_disk_t v4;
    pal3_save_party_extension_v5_disk_t v5;
    pal3_save_party_extension_v6_disk_t v6;
    pal3_save_party_extension_v7_disk_t v7;
    pal3_save_party_extension_v8_disk_t v8;
    u8 bytes[152];
} pal3_save_party_extension_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_inventory_extension_disk {
    u32 item_id;
    u16 count;
    u16 reserved;
} pal3_save_inventory_extension_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_extension_payload_disk {
    u32 party_mask;
    u32 money;
    u32 inventory_count;
    pal3_save_party_extension_disk_t party[
        PAL3_PARTY_MEMBER_CAPACITY
    ];
    pal3_save_inventory_extension_disk_t inventory[
        PAL3_SAVE_LEGACY_INVENTORY_CAPACITY
    ];
} pal3_save_extension_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_extension_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_extension_payload_disk_t payload;
} pal3_save_extension_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_extension_file_disk {
    pal3_save_extension_slot_disk_t slots[
        PAL3_SAVE_SLOT_COUNT
    ];
} pal3_save_extension_file_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_equipment_payload_disk {
    u32 item_ids[
        PAL3_PARTY_MEMBER_CAPACITY
    ][PAL3_EQUIPMENT_SLOT_CAPACITY];
} pal3_save_equipment_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_equipment_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_equipment_payload_disk_t payload;
} pal3_save_equipment_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_equipment_file_disk {
    pal3_save_equipment_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_equipment_file_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_pawnshop_payload_disk {
    u32 seed;
    u32 bought_words[PAL3_PAWNSHOP_BOUGHT_WORD_COUNT];
    u8 stock_level;
    u8 reserved[3];
} pal3_save_pawnshop_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_pawnshop_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_pawnshop_payload_disk_t payload;
} pal3_save_pawnshop_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_pawnshop_file_disk {
    pal3_save_pawnshop_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_pawnshop_file_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_rotation_payload_disk {
    s16 world_rotation_q15[9];
    u8 active;
    u8 reserved;
} pal3_save_rotation_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_rotation_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_rotation_payload_disk_t payload;
} pal3_save_rotation_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_rotation_file_disk {
    pal3_save_rotation_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_rotation_file_disk_t;

/* Append-only state extension: legacy switch/inventory/skill arrays retain
 * their original sizes. V4 requires matching complete slots, so a torn write
 * cannot silently restore only the legacy-sized subset. */
typedef struct __attribute__((packed))
pal3_save_skill_disk {
    u32 skill_id;
    u8 level;
    u8 usage_count;
    u16 reserved;
} pal3_save_skill_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_skill_set_disk {
    u32 count;
    pal3_save_skill_disk_t entries[64];
} pal3_save_skill_set_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_switch_payload_disk {
    u32 count;
    pal3_save_switch_v2_disk_t entries[256];
    u32 inventory_count;
    pal3_save_inventory_extension_disk_t inventory[512];
    pal3_save_skill_set_disk_t skills[5];
    struct __attribute__((packed)) {
        u16 purified_mask;
        u16 attack;
        u16 skill_id;
        u8 sync_rate;
        u8 element;
        u16 charge;
        u16 reserved;
    } sword;
} pal3_save_switch_payload_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_switch_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_switch_payload_disk_t payload;
} pal3_save_switch_slot_disk_t;

typedef struct __attribute__((packed, aligned(4)))
pal3_save_switch_file_disk {
    pal3_save_switch_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_switch_file_disk_t;

/* V5 is separate from both V4 layouts. Upgrading never overwrites either
 * early V4 state slot, even if a write is interrupted during migration. */
typedef struct __attribute__((packed, aligned(4)))
pal3_save_world_payload_disk {
    pal3_save_switch_slot_disk_t state;
    u32 pickups[32];
    u32 encounters[32];
    u32 pickup_failures[64];
} pal3_save_world_payload_disk_t;
typedef struct __attribute__((packed, aligned(4)))
pal3_save_world_slot_disk {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sequence;
    u32 payload_size;
    u32 payload_crc32;
    u32 reserved;
    pal3_save_world_payload_disk_t payload;
} pal3_save_world_slot_disk_t;
typedef struct __attribute__((packed, aligned(4)))
pal3_save_world_file_disk {
    pal3_save_world_slot_disk_t slots[PAL3_SAVE_SLOT_COUNT];
} pal3_save_world_file_disk_t;

#define PAL3_SAVE_WORLD_OFFSET 23328
#define PAL3_SAVE_EARLY_V4_SLOT_SIZE 8756u

#define PAL3_SAVE_SWITCH_OFFSET ((s32)( \
    sizeof(pal3_save_file_disk_t) + \
    sizeof(pal3_save_extension_file_disk_t) + \
    sizeof(pal3_save_equipment_file_disk_t) + \
    sizeof(pal3_save_pawnshop_file_disk_t) + \
    sizeof(pal3_save_rotation_file_disk_t)))

_Static_assert(PAL3_MAZE_SWITCH_CAPACITY == 256u &&
    PAL3_INVENTORY_CAPACITY == 512u && PAL3_LEARNED_SKILL_CAPACITY == 64u &&
    PAL3_PARTY_MEMBER_CAPACITY == 5u,
    "Update the versioned V4 state format before changing capacities");
_Static_assert(sizeof(pal3_save_switch_slot_disk_t) == 8768u,
    "PAL3 V4 state slot layout changed");
_Static_assert(sizeof(pal3_save_world_slot_disk_t) == 9304u &&
    PAL3_PICKUP_STATE_WORDS == 32u && PAL3_ENCOUNTER_STATE_WORDS == 32u &&
    PAL3_PICKUP_FAILURE_WORDS == 64u,
    "PAL3 V5 world state slot layout changed");

_Static_assert(
    sizeof(pal3_save_payload_v1_disk_t) == 1068u,
    "PAL3 v1 save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_global_v2_disk_t) == 6u,
    "PAL3 v2 save global layout changed"
);
_Static_assert(
    sizeof(pal3_save_switch_v2_disk_t) == 8u,
    "PAL3 v2 save switch layout changed"
);
_Static_assert(
    sizeof(pal3_save_payload_v2_disk_t) == 1068u,
    "PAL3 v2 save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_switch_v3_disk_t) == 6u,
    "PAL3 v3 save switch layout changed"
);
_Static_assert(
    sizeof(pal3_save_payload_v3_disk_t) == 1068u,
    "PAL3 v3 save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_slot_disk_t) == 1092u,
    "PAL3 save slot layout changed"
);
_Static_assert(
    sizeof(pal3_save_file_disk_t) == 2184u,
    "PAL3 save compatible prefix layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v2_disk_t) == 152u,
    "PAL3 v1/v2 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v3_disk_t) == 152u,
    "PAL3 v3 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v4_disk_t) == 152u,
    "PAL3 v4 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v5_disk_t) == 152u,
    "PAL3 v5 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v6_disk_t) == 152u,
    "PAL3 v6 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v7_disk_t) == 152u,
    "PAL3 v7 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_v8_disk_t) == 152u,
    "PAL3 v8 save party extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_party_extension_disk_t) == 152u,
    "PAL3 save party extension union layout changed"
);
_Static_assert(
    sizeof(pal3_save_inventory_extension_disk_t) == 8u,
    "PAL3 save inventory extension layout changed"
);
_Static_assert(
    sizeof(pal3_save_extension_payload_disk_t) == 1540u,
    "PAL3 save extension payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_extension_slot_disk_t) == 1564u,
    "PAL3 save extension slot layout changed"
);
_Static_assert(
    sizeof(pal3_save_extension_file_disk_t) == 3128u,
    "PAL3 save extension file layout changed"
);
_Static_assert(
    sizeof(pal3_save_equipment_payload_disk_t) == 120u,
    "PAL3 equipment save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_equipment_slot_disk_t) == 144u,
    "PAL3 equipment save slot layout changed"
);
_Static_assert(
    sizeof(pal3_save_equipment_file_disk_t) == 288u,
    "PAL3 equipment save file layout changed"
);
_Static_assert(
    sizeof(pal3_save_pawnshop_payload_disk_t) == 28u,
    "PAL3 pawnshop save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_pawnshop_slot_disk_t) == 52u,
    "PAL3 pawnshop save slot layout changed"
);
_Static_assert(
    sizeof(pal3_save_pawnshop_file_disk_t) == 104u,
    "PAL3 pawnshop save file layout changed"
);
_Static_assert(
    sizeof(pal3_save_rotation_payload_disk_t) == 20u,
    "PAL3 rotation save payload layout changed"
);
_Static_assert(
    sizeof(pal3_save_rotation_slot_disk_t) == 44u,
    "PAL3 rotation save slot layout changed"
);
_Static_assert(
    sizeof(pal3_save_rotation_file_disk_t) == 88u,
    "PAL3 rotation save file layout changed"
);

static u32 pal3_save_crc32(const void *data, u32 size)
{
    const u8 *bytes = (const u8 *)data;
    u32 crc = 0xffffffffu;
    u32 index;
    for (index = 0u; index < size; ++index) {
        u32 bit;
        crc ^= bytes[index];
        for (bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1) ^
                (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* H1's FAT interface refuses a seek beyond EOF. Extend only the missing
 * bytes before placing the V5 world block, leaving all existing snapshots
 * intact. The base record remains the last commit after world data closes. */
static int pal3_save_seek_for_write(int file, s32 offset)
{
    static const u8 zeros[512] = {0};
    s32 end;
    if (offset < 0) return 0;
    end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
    if (end < 0) return 0;
    while (end < offset) {
        u32 count = (u32)(offset - end);
        if (count > sizeof(zeros)) count = sizeof(zeros);
        if (bda_fs_write_raw(file, zeros, count) != (int)count) return 0;
        end += (s32)count;
    }
    return bda_fs_seek_raw(file, offset, BDA_SEEK_SET) == offset;
}

static u32 __attribute__((noinline, optimize("Os")))
pal3_save_music_pack(const pal3_audio_t *audio)
{
    const char *name;
    u32 number;
    if (!audio || !audio->music.active)
        return PAL3_SAVE_MUSIC_STATE_PRESENT;
    name = audio->music.name;
    if (name[0] != 'p' || name[1] != 'i' ||
        name[2] < '0' || name[2] > '9' ||
        name[3] < '0' || name[3] > '9' ||
        (name[4] != '\0' &&
         (name[4] != 'a' || name[5] != '\0')))
        return PAL3_SAVE_MUSIC_STATE_PRESENT;
    number = (u32)(name[2] - '0') * 10u +
        (u32)(name[3] - '0');
    if (number == 0u)
        return PAL3_SAVE_MUSIC_STATE_PRESENT;
    return PAL3_SAVE_MUSIC_STATE_PRESENT | number |
        (name[4] == 'a' ? PAL3_SAVE_MUSIC_STATE_VARIANT_A : 0u);
}

static int __attribute__((noinline, optimize("Os")))
pal3_save_music_unpack(u32 state, char *name)
{
    u32 number;
    if (state == 0u)
        return 0;
    if ((state & PAL3_SAVE_MUSIC_STATE_PRESENT) == 0u ||
        (state & ~(PAL3_SAVE_MUSIC_STATE_PRESENT |
                   PAL3_SAVE_MUSIC_STATE_PAYLOAD_MASK)) != 0u)
        return -1;
    number = state & 0xffu;
    if (number > 99u)
        return -1;
    if (!name)
        return 1;
    if (number == 0u) {
        name[0] = '\0';
        return 1;
    }
    name[0] = 'p';
    name[1] = 'i';
    name[2] = (char)('0' + number / 10u);
    name[3] = (char)('0' + number % 10u);
    if (state & PAL3_SAVE_MUSIC_STATE_VARIANT_A) {
        name[4] = 'a';
        name[5] = '\0';
    } else {
        name[4] = '\0';
    }
    return 1;
}

static int pal3_save_equipment_slot_valid(
    const pal3_save_equipment_slot_disk_t *slot
)
{
    u32 investment;
    u32 manage;
    u32 period;
    u32 accrual;
    u32 unhock;
    u32 level;
    u32 expected_crc;
    if (!slot ||
        slot->magic != PAL3_SAVE_EQUIPMENT_MAGIC ||
        (slot->format_version != PAL3_SAVE_EQUIPMENT_VERSION_V1 &&
         slot->format_version != PAL3_SAVE_EQUIPMENT_VERSION_V2 &&
         slot->format_version != PAL3_SAVE_EQUIPMENT_VERSION) ||
        slot->header_size !=
            (u16)(sizeof(*slot) - sizeof(slot->payload)) ||
        slot->sequence == 0u ||
        slot->payload_size != sizeof(slot->payload))
        return 0;
    if (slot->format_version == PAL3_SAVE_EQUIPMENT_VERSION_V1)
        return slot->reserved == 0u &&
            slot->payload_crc32 == pal3_save_crc32(
                &slot->payload, sizeof(slot->payload)
            );
    if (slot->format_version == PAL3_SAVE_EQUIPMENT_VERSION_V2) {
        if ((slot->reserved & ~PAL3_SAVE_PAWNSHOP_V2_VALUE_MASK) != 0u)
            return 0;
        investment = slot->reserved &
            PAL3_SAVE_PAWNSHOP_V2_INVESTMENT_MASK;
        manage = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_V2_MANAGE_SHIFT) & 3u;
        period = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_V2_PERIOD_SHIFT) & 3u;
        accrual = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_V2_ACCRUAL_SHIFT) & 3u;
        unhock = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_V2_UNHOCK_SHIFT) & 3u;
        if (investment > 500000u || manage > 3u || period > 2u ||
            accrual > 2u || unhock > 2u)
            return 0;
    } else {
        if ((slot->reserved & ~PAL3_SAVE_PAWNSHOP_VALUE_MASK) != 0u)
            return 0;
        level = slot->reserved & PAL3_SAVE_PAWNSHOP_LEVEL_MASK;
        manage = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_MANAGE_SHIFT) & 3u;
        period = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_PERIOD_SHIFT) & 3u;
        accrual = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_ACCRUAL_SHIFT) & 3u;
        unhock = (slot->reserved >>
            PAL3_SAVE_PAWNSHOP_UNHOCK_SHIFT) & 3u;
        if (level > 4u || manage > 3u || period > 2u ||
            accrual > 2u || unhock > 2u)
            return 0;
    }
    expected_crc = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    ) ^ slot->reserved;
    return slot->payload_crc32 == expected_crc;
}

static int pal3_save_equipment_assets_valid(
    const pal3_save_equipment_slot_disk_t *slot,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    u32 member;
    if (!pal3_save_equipment_slot_valid(slot) ||
        !game || !assets)
        return 0;
    for (member = 0u;
         member < PAL3_PARTY_MEMBER_CAPACITY;
         ++member) {
        u32 equipment_slot;
        for (equipment_slot = 0u;
             equipment_slot < PAL3_EQUIPMENT_SLOT_CAPACITY;
             ++equipment_slot) {
            u32 item_id =
                slot->payload.item_ids[member][equipment_slot];
            if (item_id != 0u &&
                !pal3_game_equipment_item_applicable(
                    game,
                    assets,
                    (u8)member,
                    (u8)equipment_slot,
                    item_id
                ))
                return 0;
        }
    }
    return 1;
}

static u16 pal3_save_pawnshop_legacy_mask(const pal3_game_t *game)
{
    u32 index;
    u32 manage;
    u16 mask = 0u;
    if (!game)
        return 0u;
    if (game->pawnshop_stock_level !=
        game->pawnshop_investment / 125000u)
        return (u16)(game->pawnshop_stock_bought_mask &
            PAL3_SAVE_PAWNSHOP_STOCK_MASK);
    manage = game->pawnshop_manage_type & 3u;
    for (index = 0u; index < 10u; ++index) {
        u32 bit = manage * PAL3_PAWNSHOP_CATALOG_CAPACITY + index;
        if ((game->pawnshop_stock_bought_words[bit / 32u] &
             (1u << (bit % 32u))) != 0u)
            mask = (u16)(mask | (1u << index));
    }
    return mask;
}

static void pal3_save_prepare_equipment(
    pal3_save_equipment_slot_disk_t *slot,
    const pal3_game_t *game,
    u32 sequence
)
{
    u32 member;
    if (!slot || !game)
        return;
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_EQUIPMENT_MAGIC;
    slot->format_version = PAL3_SAVE_EQUIPMENT_VERSION;
    slot->header_size =
        (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = sequence;
    slot->payload_size = sizeof(slot->payload);
    for (member = 0u;
         member < PAL3_PARTY_MEMBER_CAPACITY;
         ++member)
        bda_memcpy(
            slot->payload.item_ids[member],
            game->party_members[member].equipment_item_ids,
            sizeof(slot->payload.item_ids[member])
        );
    slot->reserved =
        ((game->pawnshop_investment / 125000u) &
            PAL3_SAVE_PAWNSHOP_LEVEL_MASK) |
        ((u32)(game->pawnshop_manage_type & 3u) <<
            PAL3_SAVE_PAWNSHOP_MANAGE_SHIFT) |
        ((u32)(game->pawnshop_period_type & 3u) <<
            PAL3_SAVE_PAWNSHOP_PERIOD_SHIFT) |
        ((u32)(game->pawnshop_accrual_type & 3u) <<
            PAL3_SAVE_PAWNSHOP_ACCRUAL_SHIFT) |
        ((u32)(game->pawnshop_unhock_type & 3u) <<
            PAL3_SAVE_PAWNSHOP_UNHOCK_SHIFT) |
        ((u32)(game->pawnshop_dividend_mask & 15u) <<
            PAL3_SAVE_PAWNSHOP_DIVIDEND_SHIFT) |
        ((u32)((game->pawnshop_stock_level ==
                game->pawnshop_investment / 125000u
            ? game->pawnshop_stock_level
            : game->pawnshop_stock_epoch) & 15u) <<
            PAL3_SAVE_PAWNSHOP_STOCK_EPOCH_SHIFT) |
        ((u32)pal3_save_pawnshop_legacy_mask(game) <<
            PAL3_SAVE_PAWNSHOP_STOCK_MASK_SHIFT);
    slot->payload_crc32 = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    ) ^ slot->reserved;
}

static void pal3_save_apply_equipment(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_save_equipment_slot_disk_t *slot
)
{
    u32 member;
    if (!pal3_save_equipment_assets_valid(
            slot, game, assets
        ))
        return;
    for (member = 0u;
         member < PAL3_PARTY_MEMBER_CAPACITY;
         ++member) {
        bda_memcpy(
            game->party_members[member].equipment_item_ids,
            slot->payload.item_ids[member],
            sizeof(slot->payload.item_ids[member])
        );
    }
    if (slot->format_version == PAL3_SAVE_EQUIPMENT_VERSION) {
        game->pawnshop_investment =
            (slot->reserved & PAL3_SAVE_PAWNSHOP_LEVEL_MASK) *
            125000u;
        game->pawnshop_manage_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_MANAGE_SHIFT) & 3u
        );
        game->pawnshop_period_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_PERIOD_SHIFT) & 3u
        );
        game->pawnshop_accrual_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_ACCRUAL_SHIFT) & 3u
        );
        game->pawnshop_unhock_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_UNHOCK_SHIFT) & 3u
        );
        game->pawnshop_dividend_mask = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_DIVIDEND_SHIFT) & 15u
        );
        game->pawnshop_stock_epoch = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_STOCK_EPOCH_SHIFT) &
            15u
        );
        game->pawnshop_stock_bought_mask = (u16)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_STOCK_MASK_SHIFT) &
            PAL3_SAVE_PAWNSHOP_STOCK_MASK
        );
    } else if (slot->format_version ==
               PAL3_SAVE_EQUIPMENT_VERSION_V2) {
        game->pawnshop_investment = slot->reserved &
            PAL3_SAVE_PAWNSHOP_V2_INVESTMENT_MASK;
        game->pawnshop_manage_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_V2_MANAGE_SHIFT) & 3u
        );
        game->pawnshop_period_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_V2_PERIOD_SHIFT) & 3u
        );
        game->pawnshop_accrual_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_V2_ACCRUAL_SHIFT) & 3u
        );
        game->pawnshop_unhock_type = (u8)(
            (slot->reserved >> PAL3_SAVE_PAWNSHOP_V2_UNHOCK_SHIFT) & 3u
        );
    }
}

static int pal3_save_pawnshop_slot_valid(
    const pal3_save_pawnshop_slot_disk_t *slot
)
{
    u32 index;
    if (!slot ||
        slot->magic != PAL3_SAVE_PAWNSHOP_MAGIC ||
        slot->format_version != PAL3_SAVE_PAWNSHOP_VERSION ||
        slot->header_size !=
            (u16)(sizeof(*slot) - sizeof(slot->payload)) ||
        slot->sequence == 0u ||
        slot->payload_size != sizeof(slot->payload) ||
        slot->reserved != 0u ||
        slot->payload.seed == 0u ||
        slot->payload.stock_level > 4u ||
        slot->payload_crc32 != pal3_save_crc32(
            &slot->payload, sizeof(slot->payload)
        ))
        return 0;
    for (index = 0u;
         index < sizeof(slot->payload.reserved);
         ++index)
        if (slot->payload.reserved[index] != 0u)
            return 0;
    return 1;
}

static void pal3_save_prepare_pawnshop(
    pal3_save_pawnshop_slot_disk_t *slot,
    const pal3_game_t *game,
    u32 sequence
)
{
    u8 stock_level;
    if (!slot || !game)
        return;
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_PAWNSHOP_MAGIC;
    slot->format_version = PAL3_SAVE_PAWNSHOP_VERSION;
    slot->header_size =
        (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = sequence;
    slot->payload_size = sizeof(slot->payload);
    slot->payload.seed = game->pawnshop_stock_seed != 0u
        ? game->pawnshop_stock_seed : PAL3_PAWNSHOP_INITIAL_SEED;
    stock_level = (u8)(game->pawnshop_investment / 125000u);
    slot->payload.stock_level = stock_level;
    if (game->pawnshop_stock_level == stock_level)
        bda_memcpy(
            slot->payload.bought_words,
            game->pawnshop_stock_bought_words,
            sizeof(slot->payload.bought_words)
        );
    slot->payload_crc32 = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    );
}

static void pal3_save_apply_pawnshop(
    pal3_game_t *game,
    const pal3_save_pawnshop_slot_disk_t *slot
)
{
    if (!game || !pal3_save_pawnshop_slot_valid(slot))
        return;
    game->pawnshop_stock_seed = slot->payload.seed;
    game->pawnshop_stock_level = slot->payload.stock_level;
    game->pawnshop_stock_visit = 0u;
    game->pawnshop_stock_reserved = 0u;
    bda_memcpy(
        game->pawnshop_stock_bought_words,
        slot->payload.bought_words,
        sizeof(game->pawnshop_stock_bought_words)
    );
    game->pawnshop_stock_epoch = game->pawnshop_stock_level;
    game->pawnshop_stock_bought_mask =
        pal3_save_pawnshop_legacy_mask(game);
}

static void pal3_save_migrate_legacy_pawnshop(pal3_game_t *game)
{
    u32 index;
    u32 manage;
    if (!game)
        return;
    game->pawnshop_stock_seed = PAL3_PAWNSHOP_INITIAL_SEED;
    game->pawnshop_stock_level = (u8)(
        game->pawnshop_investment / 125000u
    );
    game->pawnshop_stock_visit = 0u;
    game->pawnshop_stock_reserved = 0u;
    bda_memset(
        game->pawnshop_stock_bought_words,
        0,
        sizeof(game->pawnshop_stock_bought_words)
    );
    manage = game->pawnshop_manage_type & 3u;
    for (index = 0u; index < 10u; ++index) {
        u32 bit;
        if ((game->pawnshop_stock_bought_mask & (1u << index)) == 0u)
            continue;
        bit = manage * PAL3_PAWNSHOP_CATALOG_CAPACITY + index;
        game->pawnshop_stock_bought_words[bit / 32u] |=
            1u << (bit % 32u);
    }
}

static int pal3_save_rotation_slot_valid(
    const pal3_save_rotation_slot_disk_t *slot
)
{
    u32 index;
    if (!slot ||
        slot->magic != PAL3_SAVE_ROTATION_MAGIC ||
        slot->format_version != PAL3_SAVE_ROTATION_VERSION ||
        slot->header_size !=
            (u16)(sizeof(*slot) - sizeof(slot->payload)) ||
        slot->sequence == 0u ||
        slot->payload_size != sizeof(slot->payload) ||
        slot->reserved != 0u ||
        slot->payload.active > 1u ||
        slot->payload.reserved != 0u ||
        slot->payload_crc32 != pal3_save_crc32(
            &slot->payload, sizeof(slot->payload)
        ))
        return 0;
    for (index = 0u; index < 9u; ++index)
        if (slot->payload.world_rotation_q15[index] == (s16)-32768)
            return 0;
    return 1;
}

static void pal3_save_prepare_rotation(
    pal3_save_rotation_slot_disk_t *slot,
    const pal3_game_t *game,
    u32 sequence
)
{
    if (!slot || !game)
        return;
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_ROTATION_MAGIC;
    slot->format_version = PAL3_SAVE_ROTATION_VERSION;
    slot->header_size =
        (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = sequence;
    slot->payload_size = sizeof(slot->payload);
    bda_memcpy(
        slot->payload.world_rotation_q15,
        game->world_rotation_q15,
        sizeof(slot->payload.world_rotation_q15)
    );
    slot->payload.active = game->world_rotation_active ? 1u : 0u;
    slot->payload_crc32 = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    );
}

static void pal3_save_apply_rotation(
    pal3_game_t *game,
    const pal3_save_rotation_slot_disk_t *slot
)
{
    if (!game || !pal3_save_rotation_slot_valid(slot))
        return;
    bda_memcpy(
        game->world_rotation_q15,
        slot->payload.world_rotation_q15,
        sizeof(game->world_rotation_q15)
    );
    game->world_rotation_active = slot->payload.active;
}

static void pal3_save_clamp_party_resources(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 member;
    if (!game || !assets)
        return;
    for (member = 0u;
         member < PAL3_PARTY_MEMBER_CAPACITY;
         ++member) {
        u32 attribute;
        pal3_party_member_state_t *party_member =
            &game->party_members[member];
        for (attribute = 0u; attribute < 3u; ++attribute) {
            s32 maximum = pal3_game_party_attribute_effective(
                game, assets, (u8)member, (u8)attribute
            );
            s32 *current = attribute == 0u
                ? &party_member->current_hp
                : attribute == 1u
                ? &party_member->current_sp
                : &party_member->current_mp;
            if (*current > maximum)
                *current = maximum;
        }
    }
}

static int pal3_save_string_valid(const char value[8])
{
    u32 index;
    for (index = 0u; index < 8u; ++index) {
        char character = value[index];
        if (character == '\0')
            return index != 0u;
        if (!((character >= 'A' && character <= 'Z') ||
              (character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9')))
            return 0;
    }
    return 0;
}

static int pal3_save_slot_valid(
    const pal3_save_slot_disk_t *slot
)
{
    u32 index;
    u32 global_count;
    if (!slot ||
        slot->magic != PAL3_SAVE_MAGIC ||
        (slot->format_version != PAL3_SAVE_VERSION_V1 &&
         slot->format_version != PAL3_SAVE_VERSION_V2 &&
         slot->format_version != PAL3_SAVE_VERSION_V3 &&
         slot->format_version != PAL3_SAVE_VERSION_V4 &&
         slot->format_version != PAL3_SAVE_VERSION) ||
        slot->header_size !=
            (u16)(sizeof(*slot) - sizeof(slot->payload)) ||
        slot->sequence == 0u ||
        slot->payload_size != sizeof(slot->payload) ||
        (slot->format_version < PAL3_SAVE_VERSION_V3
            ? slot->reserved != 0u
            : pal3_save_music_unpack(slot->reserved, 0) < 0) ||
        slot->payload_crc32 != pal3_save_crc32(
            &slot->payload, sizeof(slot->payload)
        ))
        return 0;
    if (slot->format_version == PAL3_SAVE_VERSION_V1) {
        if (!pal3_save_string_valid(slot->payload.v1.scene) ||
            !pal3_save_string_valid(
                slot->payload.v1.subscene
            ) ||
            slot->payload.v1.global_count >
                PAL3_SCE_GLOBAL_CAPACITY)
            return 0;
        global_count = slot->payload.v1.global_count;
    } else {
        if (!pal3_save_string_valid(slot->payload.v2.scene) ||
            !pal3_save_string_valid(
                slot->payload.v2.subscene
            ) ||
            slot->payload.v2.global_count >
                PAL3_SCE_GLOBAL_CAPACITY ||
            slot->payload.v2.switch_count >
                PAL3_SAVE_LEGACY_SWITCH_CAPACITY)
            return 0;
        global_count = slot->payload.v2.global_count;
    }
    for (index = 0u;
         index < global_count;
         ++index) {
        u32 other;
        s32 id = slot->format_version == PAL3_SAVE_VERSION_V1
            ? slot->payload.v1.globals[index].id
            : slot->payload.v2.globals[index].id;
        if (id < -32768 || id > -1)
            return 0;
        for (other = 0u; other < index; ++other) {
            s32 other_id =
                slot->format_version == PAL3_SAVE_VERSION_V1
                    ? slot->payload.v1.globals[other].id
                    : slot->payload.v2.globals[other].id;
            if (other_id == id)
                return 0;
        }
    }
    if (slot->format_version == PAL3_SAVE_VERSION_V2) {
        for (index = 0u;
             index < slot->payload.v2.switch_count;
             ++index) {
            const pal3_save_switch_v2_disk_t *entry =
                &slot->payload.v2.switches[index];
            u32 other;
            if (entry->scene_key == 0u ||
                entry->value > 1u ||
                entry->reserved != 0u)
                return 0;
            for (other = 0u; other < index; ++other) {
                const pal3_save_switch_v2_disk_t *previous =
                    &slot->payload.v2.switches[other];
                if (previous->scene_key == entry->scene_key &&
                    previous->object_id == entry->object_id)
                    return 0;
            }
        }
    } else if (slot->format_version >= PAL3_SAVE_VERSION_V3) {
        for (index = 0u;
             index < slot->payload.v3.switch_count;
             ++index) {
            const pal3_save_switch_v3_disk_t *entry =
                &slot->payload.v3.switches[index];
            u32 other;
            if (entry->scene_key == 0u || entry->value > 1u)
                return 0;
            for (other = 0u; other < index; ++other) {
                const pal3_save_switch_v3_disk_t *previous =
                    &slot->payload.v3.switches[other];
                if (previous->scene_key == entry->scene_key &&
                    previous->object_id == entry->object_id)
                    return 0;
            }
        }
    }
    return 1;
}

static u8 pal3_save_packed_skill_level(
    const u8 *packed_skill_levels,
    u32 skill_index
)
{
    u8 packed;
    if (!packed_skill_levels ||
        skill_index >= PAL3_SAVE_LEGACY_SKILL_CAPACITY)
        return 0u;
    packed = packed_skill_levels[skill_index / 2u];
    return (u8)(
        (packed >> ((skill_index & 1u) * 4u)) & 0x0fu
    );
}

static void pal3_save_set_packed_skill_level(
    u8 *packed_skill_levels,
    u32 skill_index,
    u8 level
)
{
    u32 byte_index;
    u32 shift;
    u8 mask;
    if (!packed_skill_levels ||
        skill_index >= PAL3_SAVE_LEGACY_SKILL_CAPACITY)
        return;
    byte_index = skill_index / 2u;
    shift = (skill_index & 1u) * 4u;
    mask = (u8)(0x0fu << shift);
    packed_skill_levels[byte_index] = (u8)(
        (packed_skill_levels[byte_index] & ~mask) |
        ((level & 0x0fu) << shift)
    );
}

static s32 *pal3_save_compose_value(
    pal3_save_extension_slot_disk_t *slot, u32 index
)
{
    u32 member_index;
    u32 value_index;
    if (!slot || index >= PAL3_COMPOSE_CAPACITY)
        return 0;
    if (index < 4u) {
        member_index = 1u;
        value_index = index + 1u;
    } else {
        u32 remainder = index - 4u;
        member_index = 2u + remainder / 5u;
        value_index = remainder % 5u;
    }
    return &slot->payload.party[member_index].v6.
        progression_values[value_index];
}

static const s32 *pal3_save_compose_value_const(
    const pal3_save_extension_slot_disk_t *slot, u32 index
)
{
    u32 member_index;
    u32 value_index;
    if (!slot || index >= PAL3_COMPOSE_CAPACITY)
        return 0;
    if (index < 4u) {
        member_index = 1u;
        value_index = index + 1u;
    } else {
        u32 remainder = index - 4u;
        member_index = 2u + remainder / 5u;
        value_index = remainder % 5u;
    }
    return &slot->payload.party[member_index].v6.
        progression_values[value_index];
}

static s32 *pal3_save_progression_cell(
    pal3_save_extension_slot_disk_t *slot, u32 index
)
{
    if (!slot || index >= 20u)
        return 0;
    return &slot->payload.party[1u + index / 5u].v7.
        progression_values[index % 5u];
}

static const s32 *pal3_save_progression_cell_const(
    const pal3_save_extension_slot_disk_t *slot, u32 index
)
{
    if (!slot || index >= 20u)
        return 0;
    return &slot->payload.party[1u + index / 5u].v7.
        progression_values[index % 5u];
}

static u32 pal3_save_world_map_word(
    const pal3_save_extension_slot_disk_t *slot, u32 word_index
)
{
    const s32 *low;
    const s32 *high;
    if (!slot || word_index >= 3u)
        return 0u;
    low = pal3_save_progression_cell_const(
        slot, word_index * 2u
    );
    high = pal3_save_progression_cell_const(
        slot, word_index * 2u + 1u
    );
    if (!low || !high)
        return 0u;
    return (((u32)*low >> 16) & 0xffffu) |
        (((u32)*high >> 16) << 16);
}

static u8 pal3_save_extension_formation_slot(
    const pal3_save_extension_slot_disk_t *slot,
    u32 member_index
)
{
    if (!slot || member_index >= PAL3_PARTY_MEMBER_CAPACITY)
        return 0xffu;
    if (slot->format_version >=
        PAL3_SAVE_EXTENSION_VERSION_V5)
        return slot->payload.party[member_index].
            v6.formation_slot;
    if (slot->format_version ==
        PAL3_SAVE_EXTENSION_VERSION_V4)
        return slot->payload.party[member_index].
            v4.formation_slot;
    if (slot->format_version ==
        PAL3_SAVE_EXTENSION_VERSION_V3)
        return slot->payload.party[member_index].
            v3.formation_slot;
    return slot->payload.party[member_index].
        v2.formation_slot;
}

static int pal3_save_extension_slot_valid(
    const pal3_save_extension_slot_disk_t *slot
)
{
    static const u32 actor_ids[PAL3_PARTY_MEMBER_CAPACITY] = {
        101u, 104u, 106u, 107u, 102u
    };
    u32 index;
    if (!slot ||
        slot->magic != PAL3_SAVE_EXTENSION_MAGIC ||
        (slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V1 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V2 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V3 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V4 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V5 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V6 &&
         slot->format_version !=
             PAL3_SAVE_EXTENSION_VERSION_V7 &&
         slot->format_version != PAL3_SAVE_EXTENSION_VERSION) ||
        slot->header_size !=
            (u16)(sizeof(*slot) - sizeof(slot->payload)) ||
        slot->sequence == 0u ||
        slot->payload_size != sizeof(slot->payload) ||
        slot->reserved != 0u ||
        slot->payload_crc32 != pal3_save_crc32(
            &slot->payload, sizeof(slot->payload)
        ) ||
        (slot->payload.party_mask & ~0x3fu) != 0u ||
        slot->payload.inventory_count >
            PAL3_SAVE_LEGACY_INVENTORY_CAPACITY)
        return 0;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        const pal3_save_party_extension_disk_t *member =
            &slot->payload.party[index];
        u32 actor_id;
        const s32 *attributes;
        s32 current_hp;
        s32 current_sp;
        s32 current_mp;
        u8 skill_count;
        u8 formation_slot;
        u8 reserved;
        u32 skill_index;
        if (slot->format_version >=
                PAL3_SAVE_EXTENSION_VERSION_V5) {
            const pal3_save_party_extension_v6_disk_t *v6 =
                &member->v6;
            u32 progression_index;
            actor_id = v6->actor_id;
            attributes = v6->attributes;
            current_hp = v6->current_hp;
            current_sp = v6->current_sp;
            current_mp = v6->current_mp;
            skill_count = v6->skill_count;
            formation_slot = v6->formation_slot;
            reserved = v6->reserved;
            if ((v6->persistent_status_mask &
                 ~PAL3_PERSISTENT_STATUS_MASK) != 0u)
                return 0;
            for (progression_index = 0u;
                 progression_index < 5u;
                 ++progression_index) {
                s32 value =
                    v6->progression_values[progression_index];
                if (slot->format_version ==
                        PAL3_SAVE_EXTENSION_VERSION_V5 &&
                    index != 0u && value != 0)
                    return 0;
                if (index == 0u &&
                    (value < -32768 || value > 32767))
                    return 0;
                if (slot->format_version ==
                        PAL3_SAVE_EXTENSION_VERSION_V6 &&
                    index != 0u &&
                    (value < 0 || value > 0xffff))
                    return 0;
                if (index != 0u &&
                    slot->format_version >=
                        PAL3_SAVE_EXTENSION_VERSION_V7) {
                    u32 cell_index =
                        (index - 1u) * 5u +
                        progression_index;
                    u32 high =
                        ((u32)value >> 16) & 0xffffu;
                    if (slot->format_version ==
                            PAL3_SAVE_EXTENSION_VERSION_V7) {
                        if (cell_index >= 6u && high != 0u)
                            return 0;
                    } else if (
                        cell_index == 6u
                    ) {
                        if ((high & ~PAL3_SAVE_FEATURE_MASK) != 0u)
                            return 0;
                    } else if (
                        slot->format_version ==
                            PAL3_SAVE_EXTENSION_VERSION &&
                        cell_index >= 7u +
                            PAL3_JUSTICE_BOOK_WORD_COUNT &&
                        high != 0u
                    ) {
                        return 0;
                    }
                }
            }
        } else if (slot->format_version ==
                   PAL3_SAVE_EXTENSION_VERSION_V4) {
            const pal3_save_party_extension_v4_disk_t *v4 =
                &member->v4;
            u32 reserved_index;
            actor_id = v4->actor_id;
            attributes = v4->attributes;
            current_hp = v4->current_hp;
            current_sp = v4->current_sp;
            current_mp = v4->current_mp;
            skill_count = v4->skill_count;
            formation_slot = v4->formation_slot;
            reserved = v4->reserved;
            if ((v4->persistent_status_mask &
                 ~PAL3_PERSISTENT_STATUS_MASK) != 0u)
                return 0;
            for (reserved_index = 0u;
                 reserved_index < sizeof(v4->future_reserved);
                 ++reserved_index) {
                if (v4->future_reserved[reserved_index] != 0u)
                    return 0;
            }
        } else if (slot->format_version ==
                   PAL3_SAVE_EXTENSION_VERSION_V3) {
            const pal3_save_party_extension_v3_disk_t *v3 =
                &member->v3;
            actor_id = v3->actor_id;
            attributes = v3->attributes;
            current_hp = v3->current_hp;
            current_sp = v3->current_sp;
            current_mp = v3->current_mp;
            skill_count = v3->skill_count;
            formation_slot = v3->formation_slot;
            reserved = v3->reserved;
            if (v3->status_reserved != 0u ||
                (v3->persistent_status_mask &
                 ~PAL3_PERSISTENT_STATUS_MASK) != 0u)
                return 0;
        } else {
            const pal3_save_party_extension_v2_disk_t *v2 =
                &member->v2;
            actor_id = v2->actor_id;
            attributes = v2->attributes;
            current_hp = v2->current_hp;
            current_sp = v2->current_sp;
            current_mp = v2->current_mp;
            skill_count = v2->skill_count;
            formation_slot = v2->formation_slot;
            reserved = v2->reserved;
        }
        if (actor_id != actor_ids[index] ||
            attributes[0] <= 0 ||
            attributes[1] < 0 ||
            attributes[2] < 0 ||
            current_hp < 0 ||
            current_sp < 0 ||
            current_mp < 0 ||
            skill_count > PAL3_SAVE_LEGACY_SKILL_CAPACITY ||
            (slot->format_version == PAL3_SAVE_EXTENSION_VERSION
                ? (reserved & ~PAL3_COMBAT_AI_SETTING_MASK) != 0u
                : reserved != 0u) ||
            (slot->format_version ==
                 PAL3_SAVE_EXTENSION_VERSION_V1 &&
             formation_slot != 0u) ||
            (slot->format_version !=
                 PAL3_SAVE_EXTENSION_VERSION_V1 &&
             formation_slot >=
                 PAL3_FORMATION_POSITION_COUNT))
            return 0;
        if (slot->format_version !=
                PAL3_SAVE_EXTENSION_VERSION_V1) {
            u32 other;
            for (other = 0u; other < index; ++other) {
                if (pal3_save_extension_formation_slot(
                        slot, other
                    ) == formation_slot)
                    return 0;
            }
        }
        for (skill_index = 0u;
             skill_index < PAL3_SAVE_LEGACY_SKILL_CAPACITY;
             ++skill_index) {
            u32 skill_id;
            u8 skill_level;
            u8 usage_count = 0u;
            u32 other;
            if (slot->format_version >=
                    PAL3_SAVE_EXTENSION_VERSION_V5) {
                skill_id = member->v6.skill_ids[skill_index];
                skill_level = pal3_save_packed_skill_level(
                    member->v6.packed_skill_levels,
                    skill_index
                );
                usage_count =
                    member->v6.skill_usage_counts[skill_index];
            } else if (slot->format_version ==
                       PAL3_SAVE_EXTENSION_VERSION_V4) {
                skill_id = member->v4.skill_ids[skill_index];
                skill_level = pal3_save_packed_skill_level(
                    member->v4.packed_skill_levels,
                    skill_index
                );
                usage_count =
                    member->v4.skill_usage_counts[skill_index];
            } else if (slot->format_version ==
                       PAL3_SAVE_EXTENSION_VERSION_V3) {
                skill_id = member->v3.skill_ids[skill_index];
                skill_level = pal3_save_packed_skill_level(
                    member->v3.packed_skill_levels,
                    skill_index
                );
            } else {
                skill_id = member->v2.skill_ids[skill_index];
                skill_level =
                    member->v2.skill_levels[skill_index];
            }
            if (skill_level > 4u)
                return 0;
            if (skill_index < skill_count) {
                if (skill_id == 0u || skill_level == 0u)
                    return 0;
                for (other = 0u;
                     other < skill_index;
                     ++other) {
                    u32 other_skill_id;
                    if (slot->format_version >=
                            PAL3_SAVE_EXTENSION_VERSION_V5)
                        other_skill_id =
                            member->v6.skill_ids[other];
                    else if (slot->format_version ==
                             PAL3_SAVE_EXTENSION_VERSION_V4)
                        other_skill_id =
                            member->v4.skill_ids[other];
                    else if (slot->format_version ==
                             PAL3_SAVE_EXTENSION_VERSION_V3)
                        other_skill_id =
                            member->v3.skill_ids[other];
                    else
                        other_skill_id =
                            member->v2.skill_ids[other];
                    if (other_skill_id == skill_id)
                        return 0;
                }
            } else if (skill_id != 0u ||
                       skill_level != 0u ||
                       usage_count != 0u) {
                return 0;
            }
        }
    }
    if (slot->format_version >=
            PAL3_SAVE_EXTENSION_VERSION_V6) {
        u32 compose_count = (u32)
            slot->payload.party[1].v6.progression_values[0] &
            0xffffu;
        u32 compose_index;
        if (compose_count > PAL3_COMPOSE_CAPACITY)
            return 0;
        for (compose_index = 0u;
             compose_index < PAL3_COMPOSE_CAPACITY;
             ++compose_index) {
            const s32 *value_pointer =
                pal3_save_compose_value_const(
                    slot, compose_index
                );
            u32 item_id;
            u32 other;
            if (!value_pointer)
                return 0;
            item_id = (u32)*value_pointer & 0xffffu;
            if (compose_index < compose_count) {
                if (item_id == 0u)
                    return 0;
                for (other = 0u;
                     other < compose_index;
                     ++other) {
                    const s32 *other_pointer =
                        pal3_save_compose_value_const(
                            slot, other
                        );
                    if (!other_pointer ||
                        ((u32)*other_pointer & 0xffffu) ==
                            item_id)
                        return 0;
                }
            } else if (item_id != 0u) {
                return 0;
            }
        }
    }
    if (slot->format_version >=
            PAL3_SAVE_EXTENSION_VERSION_V7) {
        u32 region;
        for (region = 0u;
             region < PAL3_WORLD_MAP_REGION_COUNT;
             ++region) {
            u32 word = pal3_save_world_map_word(
                slot, region / 16u
            );
            if (((word >> ((region % 16u) * 2u)) & 3u) > 2u)
                return 0;
        }
        if ((pal3_save_world_map_word(slot, 2u) &
             0xfffff000u) != 0u)
            return 0;
    }
    for (index = 0u;
         index < PAL3_SAVE_LEGACY_INVENTORY_CAPACITY;
         ++index) {
        const pal3_save_inventory_extension_disk_t *entry =
            &slot->payload.inventory[index];
        u32 other;
        if (index < slot->payload.inventory_count) {
            if (entry->item_id == 0u ||
                entry->count == 0u ||
                entry->reserved != 0u)
                return 0;
            for (other = 0u; other < index; ++other) {
                if (slot->payload.inventory[other].item_id ==
                    entry->item_id)
                    return 0;
            }
        } else if (entry->item_id != 0u ||
                   entry->count != 0u ||
                   entry->reserved != 0u) {
            return 0;
        }
    }
    return 1;
}

static void pal3_save_prepare_extension(
    pal3_save_extension_slot_disk_t *slot,
    const pal3_game_t *game,
    u32 sequence
)
{
    u32 index;
    if (!slot || !game)
        return;
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_EXTENSION_MAGIC;
    slot->format_version = PAL3_SAVE_EXTENSION_VERSION;
    slot->header_size =
        (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = sequence;
    slot->payload_size = sizeof(slot->payload);
    slot->payload.party_mask = game->party_mask;
    slot->payload.money = game->money;
    slot->payload.inventory_count = game->inventory_count >
        PAL3_SAVE_LEGACY_INVENTORY_CAPACITY
            ? PAL3_SAVE_LEGACY_INVENTORY_CAPACITY : game->inventory_count;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        const pal3_party_member_state_t *source =
            &game->party_members[index];
        pal3_save_party_extension_v8_disk_t *destination =
            &slot->payload.party[index].v8;
        u32 value_index;
        destination->actor_id = source->actor_id;
        destination->experience = source->experience;
        destination->current_hp = source->current_hp;
        destination->current_sp = source->current_sp;
        destination->current_mp = source->current_mp;
        destination->level = source->level;
        destination->skill_count = source->skill_count >
            PAL3_SAVE_LEGACY_SKILL_CAPACITY
                ? PAL3_SAVE_LEGACY_SKILL_CAPACITY : source->skill_count;
        destination->formation_slot = source->formation_slot;
        destination->reserved = (u8)(
            source->ai_settings & PAL3_COMBAT_AI_SETTING_MASK
        );
        destination->persistent_status_mask =
            source->persistent_status_mask &
            PAL3_PERSISTENT_STATUS_MASK;
        for (value_index = 0u;
             value_index < 12u;
             ++value_index)
            destination->attributes[value_index] =
                source->attributes[value_index];
        for (value_index = 0u;
             value_index < PAL3_SAVE_LEGACY_SKILL_CAPACITY;
             ++value_index) {
            destination->skill_ids[value_index] =
                source->skill_ids[value_index] <= 0xffffu
                    ? (u16)source->skill_ids[value_index] : 0u;
            pal3_save_set_packed_skill_level(
                destination->packed_skill_levels,
                value_index,
                source->skill_levels[value_index]
            );
            destination->skill_usage_counts[value_index] =
                source->skill_usage_counts[value_index];
        }
    }
    for (index = 1u;
         index < PAL3_FAVOR_CAPACITY;
         ++index)
        slot->payload.party[0].v6.
            progression_values[index - 1u] =
                game->favor[index];
    slot->payload.party[1].v6.progression_values[0] =
        game->compose_count;
    for (index = 0u;
         index < game->compose_count &&
         index < PAL3_COMPOSE_CAPACITY;
         ++index) {
        s32 *value = pal3_save_compose_value(slot, index);
        if (value)
            *value = game->learned_compose_ids[index];
    }
    {
        u32 words[3] = {0u, 0u, 0u};
        u32 region;
        for (region = 0u;
             region < PAL3_WORLD_MAP_REGION_COUNT;
             ++region) {
            words[region / 16u] |=
                ((u32)game->world_map_regions[region] & 3u) <<
                ((region % 16u) * 2u);
        }
        for (index = 0u; index < 6u; ++index) {
            s32 *cell = pal3_save_progression_cell(slot, index);
            u32 half = (
                words[index / 2u] >>
                ((index & 1u) * 16u)
            ) & 0xffffu;
            if (cell)
                *cell = (s32)(
                    ((u32)*cell & 0xffffu) | (half << 16)
                );
        }
    }
    {
        s32 *cell = pal3_save_progression_cell(slot, 6u);
        u32 flags =
            (game->sword_enabled
                ? PAL3_SAVE_FEATURE_SWORD_ENABLED : 0u) |
            (game->justice_book_enabled
                ? PAL3_SAVE_FEATURE_JUSTICE_BOOK_ENABLED : 0u) |
            (game->sword_skill_enabled
                ? PAL3_SAVE_FEATURE_SWORD_SKILL_ENABLED : 0u) |
            ((u32)game->cave_game_wins <<
             PAL3_SAVE_FEATURE_CAVE_WINS_SHIFT);
        if (cell)
            *cell = (s32)(
                ((u32)*cell & 0xffffu) | (flags << 16)
            );
    }
    for (index = 0u;
         index < PAL3_JUSTICE_BOOK_WORD_COUNT;
         ++index) {
        s32 *cell = pal3_save_progression_cell(
            slot, 7u + index
        );
        if (cell)
            *cell = (s32)(
                ((u32)*cell & 0xffffu) |
                ((u32)game->justice_book_entries[index] << 16)
            );
    }
    for (index = 0u;
         index < game->inventory_count &&
         index < PAL3_SAVE_LEGACY_INVENTORY_CAPACITY;
         ++index) {
        slot->payload.inventory[index].item_id =
            game->inventory[index].item_id;
        slot->payload.inventory[index].count =
            game->inventory[index].count;
    }
    slot->payload_crc32 = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    );
}

static void pal3_save_apply_extension(
    pal3_game_t *game,
    const pal3_save_extension_slot_disk_t *slot
)
{
    u32 index;
    if (!game || !slot)
        return;
    game->party_mask = (u8)slot->payload.party_mask;
    game->money = slot->payload.money;
    game->inventory_count =
        (u16)slot->payload.inventory_count;
    game->sword_enabled = game->sword_skill_enabled =
        game->justice_book_enabled = game->cave_game_wins =
        game->compose_count = 0u;
    bda_memset(game->favor, 0, sizeof(game->favor));
    bda_memset(
        game->learned_compose_ids,
        0,
        sizeof(game->learned_compose_ids)
    );
    bda_memset(
        game->world_map_regions,
        0,
        sizeof(game->world_map_regions)
    );
    bda_memset(
        game->justice_book_entries,
        0,
        sizeof(game->justice_book_entries)
    );
    bda_memset(game->inventory, 0, sizeof(game->inventory));
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        pal3_party_member_state_t *destination =
            &game->party_members[index];
        const pal3_save_party_extension_disk_t *source =
            &slot->payload.party[index];
        const s32 *source_attributes;
        u32 source_actor_id;
        u32 source_experience;
        s32 source_current_hp;
        s32 source_current_sp;
        s32 source_current_mp;
        u8 source_level;
        u8 source_skill_count;
        u8 source_formation_slot;
        u32 value_index;
        if (slot->format_version >=
                PAL3_SAVE_EXTENSION_VERSION_V5) {
            source_attributes = source->v6.attributes;
            source_actor_id = source->v6.actor_id;
            source_experience = source->v6.experience;
            source_current_hp = source->v6.current_hp;
            source_current_sp = source->v6.current_sp;
            source_current_mp = source->v6.current_mp;
            source_level = source->v6.level;
            source_skill_count = source->v6.skill_count;
            source_formation_slot = source->v6.formation_slot;
        } else if (slot->format_version ==
                   PAL3_SAVE_EXTENSION_VERSION_V4) {
            source_attributes = source->v4.attributes;
            source_actor_id = source->v4.actor_id;
            source_experience = source->v4.experience;
            source_current_hp = source->v4.current_hp;
            source_current_sp = source->v4.current_sp;
            source_current_mp = source->v4.current_mp;
            source_level = source->v4.level;
            source_skill_count = source->v4.skill_count;
            source_formation_slot = source->v4.formation_slot;
        } else if (slot->format_version ==
                   PAL3_SAVE_EXTENSION_VERSION_V3) {
            source_attributes = source->v3.attributes;
            source_actor_id = source->v3.actor_id;
            source_experience = source->v3.experience;
            source_current_hp = source->v3.current_hp;
            source_current_sp = source->v3.current_sp;
            source_current_mp = source->v3.current_mp;
            source_level = source->v3.level;
            source_skill_count = source->v3.skill_count;
            source_formation_slot = source->v3.formation_slot;
        } else {
            source_attributes = source->v2.attributes;
            source_actor_id = source->v2.actor_id;
            source_experience = source->v2.experience;
            source_current_hp = source->v2.current_hp;
            source_current_sp = source->v2.current_sp;
            source_current_mp = source->v2.current_mp;
            source_level = source->v2.level;
            source_skill_count = source->v2.skill_count;
            source_formation_slot = source->v2.formation_slot;
        }
        bda_memset(destination, 0, sizeof(*destination));
        destination->actor_id = source_actor_id;
        destination->experience = source_experience;
        destination->current_hp = source_current_hp;
        destination->current_sp = source_current_sp;
        destination->current_mp = source_current_mp;
        destination->level = source_level;
        destination->skill_count = source_skill_count;
        destination->formation_slot =
            slot->format_version ==
                PAL3_SAVE_EXTENSION_VERSION_V1
            ? (u8)index : source_formation_slot;
        destination->persistent_status_mask =
            slot->format_version >=
                PAL3_SAVE_EXTENSION_VERSION_V5
            ? source->v6.persistent_status_mask
            : slot->format_version ==
                PAL3_SAVE_EXTENSION_VERSION_V4
            ? source->v4.persistent_status_mask
            : slot->format_version ==
                PAL3_SAVE_EXTENSION_VERSION_V3
            ? source->v3.persistent_status_mask : 0u;
        destination->ai_settings =
            slot->format_version == PAL3_SAVE_EXTENSION_VERSION
            ? (u8)(source->v8.reserved &
                PAL3_COMBAT_AI_SETTING_MASK)
            : 0u;
        for (value_index = 0u;
             value_index < 12u;
             ++value_index)
            destination->attributes[value_index] =
                source_attributes[value_index];
        for (value_index = 0u;
             value_index < PAL3_SAVE_LEGACY_SKILL_CAPACITY;
             ++value_index) {
            if (slot->format_version >=
                    PAL3_SAVE_EXTENSION_VERSION_V5) {
                destination->skill_ids[value_index] =
                    source->v6.skill_ids[value_index];
                destination->skill_levels[value_index] =
                    pal3_save_packed_skill_level(
                        source->v6.packed_skill_levels,
                        value_index
                    );
                destination->skill_usage_counts[value_index] =
                    source->v6.skill_usage_counts[value_index];
            } else if (slot->format_version ==
                       PAL3_SAVE_EXTENSION_VERSION_V4) {
                destination->skill_ids[value_index] =
                    source->v4.skill_ids[value_index];
                destination->skill_levels[value_index] =
                    pal3_save_packed_skill_level(
                        source->v4.packed_skill_levels,
                        value_index
                    );
                destination->skill_usage_counts[value_index] =
                    source->v4.skill_usage_counts[value_index];
            } else if (slot->format_version ==
                       PAL3_SAVE_EXTENSION_VERSION_V3) {
                destination->skill_ids[value_index] =
                    source->v3.skill_ids[value_index];
                destination->skill_levels[value_index] =
                    pal3_save_packed_skill_level(
                        source->v3.packed_skill_levels,
                        value_index
                    );
            } else {
                destination->skill_ids[value_index] =
                    source->v2.skill_ids[value_index];
                destination->skill_levels[value_index] =
                    source->v2.skill_levels[value_index];
            }
        }
    }
    if (slot->format_version >=
            PAL3_SAVE_EXTENSION_VERSION_V5) {
        for (index = 1u;
             index < PAL3_FAVOR_CAPACITY;
             ++index)
            game->favor[index] = slot->payload.party[0].v6.
                progression_values[index - 1u];
    }
    if (slot->format_version >=
            PAL3_SAVE_EXTENSION_VERSION_V6) {
        game->compose_count = (u8)(
            (u32)slot->payload.party[1].v6.
                progression_values[0] & 0xffffu
        );
        for (index = 0u;
             index < game->compose_count &&
             index < PAL3_COMPOSE_CAPACITY;
             ++index) {
            const s32 *value =
                pal3_save_compose_value_const(slot, index);
            if (value)
                game->learned_compose_ids[index] =
                    (u16)((u32)*value & 0xffffu);
        }
    }
    if (slot->format_version >=
            PAL3_SAVE_EXTENSION_VERSION_V7) {
        for (index = 0u;
             index < PAL3_WORLD_MAP_REGION_COUNT;
             ++index) {
            u32 word = pal3_save_world_map_word(
                slot, index / 16u
            );
            game->world_map_regions[index] = (u8)(
                (word >> ((index % 16u) * 2u)) & 3u
            );
        }
    }
    if (slot->format_version == PAL3_SAVE_EXTENSION_VERSION) {
        const s32 *cell =
            pal3_save_progression_cell_const(slot, 6u);
        if (cell) {
            u32 flags = (u32)*cell >> 16;
            game->sword_enabled = (u8)(
                (flags &
                 PAL3_SAVE_FEATURE_SWORD_ENABLED) != 0u
            );
            game->justice_book_enabled = (u8)(
                (flags &
                 PAL3_SAVE_FEATURE_JUSTICE_BOOK_ENABLED) != 0u
            );
            game->sword_skill_enabled = (u8)(
                (flags &
                 PAL3_SAVE_FEATURE_SWORD_SKILL_ENABLED) != 0u
            );
            game->cave_game_wins = (u8)(
                (flags & PAL3_SAVE_FEATURE_CAVE_WINS_MASK) >>
                PAL3_SAVE_FEATURE_CAVE_WINS_SHIFT
            );
        }
    }
    if (slot->format_version == PAL3_SAVE_EXTENSION_VERSION) {
        for (index = 0u;
             index < PAL3_JUSTICE_BOOK_WORD_COUNT;
             ++index) {
            const s32 *cell = pal3_save_progression_cell_const(
                slot, 7u + index
            );
            if (cell)
                game->justice_book_entries[index] =
                    (u16)((u32)*cell >> 16);
        }
    }
    for (index = 0u;
         index < game->inventory_count;
         ++index) {
        game->inventory[index].item_id =
            slot->payload.inventory[index].item_id;
        game->inventory[index].count =
            slot->payload.inventory[index].count;
        game->inventory[index].reserved = 0u;
    }
}

static void pal3_save_copy_name(
    char destination[8], const char source[8]
)
{
    u32 index;
    for (index = 0u; index < 8u; ++index)
        destination[index] = source[index];
}

static int pal3_save_name_equal(
    const char left[8], const char right[8]
)
{
    u32 index;
    for (index = 0u; index < 8u; ++index) {
        if (left[index] != right[index])
            return 0;
        if (left[index] == '\0')
            return 1;
    }
    return 1;
}

static void pal3_save_read_file(pal3_save_file_disk_t *save_file)
{
    int file;
    int read;
    if (!save_file)
        return;
    bda_memset(save_file, 0, sizeof(*save_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return;
    read = bda_fs_read_raw(file, save_file, sizeof(*save_file));
    (void)bda_fs_close_raw(file);
    if (read != (int)sizeof(*save_file))
        bda_memset(save_file, 0, sizeof(*save_file));
}

static int pal3_save_read_extension_file(
    pal3_save_extension_file_disk_t *extension_file
)
{
    int file;
    int read;
    s32 offset = (s32)sizeof(pal3_save_file_disk_t);
    if (!extension_file)
        return 0;
    bda_memset(extension_file, 0, sizeof(*extension_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return 0;
    if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
        (void)bda_fs_close_raw(file);
        return 0;
    }
    read = bda_fs_read_raw(
        file, extension_file, sizeof(*extension_file)
    );
    (void)bda_fs_close_raw(file);
    if (read != (int)sizeof(*extension_file))
        bda_memset(
            extension_file, 0, sizeof(*extension_file)
        );
    return read == (int)sizeof(*extension_file);
}

static int pal3_save_read_equipment_file(
    pal3_save_equipment_file_disk_t *equipment_file
)
{
    int file;
    int read;
    s32 offset = (s32)(
        sizeof(pal3_save_file_disk_t) +
        sizeof(pal3_save_extension_file_disk_t)
    );
    if (!equipment_file)
        return 0;
    bda_memset(equipment_file, 0, sizeof(*equipment_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return 0;
    if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
        (void)bda_fs_close_raw(file);
        return 0;
    }
    read = bda_fs_read_raw(
        file, equipment_file, sizeof(*equipment_file)
    );
    (void)bda_fs_close_raw(file);
    if (read != (int)sizeof(*equipment_file))
        bda_memset(equipment_file, 0, sizeof(*equipment_file));
    return read == (int)sizeof(*equipment_file);
}

static int pal3_save_read_pawnshop_file(
    pal3_save_pawnshop_file_disk_t *pawnshop_file
)
{
    int file;
    int read;
    s32 offset = (s32)(
        sizeof(pal3_save_file_disk_t) +
        sizeof(pal3_save_extension_file_disk_t) +
        sizeof(pal3_save_equipment_file_disk_t)
    );
    if (!pawnshop_file)
        return 0;
    bda_memset(pawnshop_file, 0, sizeof(*pawnshop_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return 0;
    if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
        (void)bda_fs_close_raw(file);
        return 0;
    }
    read = bda_fs_read_raw(
        file, pawnshop_file, sizeof(*pawnshop_file)
    );
    (void)bda_fs_close_raw(file);
    if (read != (int)sizeof(*pawnshop_file))
        bda_memset(pawnshop_file, 0, sizeof(*pawnshop_file));
    return read == (int)sizeof(*pawnshop_file);
}

static int pal3_save_read_rotation_file(
    pal3_save_rotation_file_disk_t *rotation_file
)
{
    int file;
    int read;
    s32 offset = (s32)(
        sizeof(pal3_save_file_disk_t) +
        sizeof(pal3_save_extension_file_disk_t) +
        sizeof(pal3_save_equipment_file_disk_t) +
        sizeof(pal3_save_pawnshop_file_disk_t)
    );
    if (!rotation_file)
        return 0;
    bda_memset(rotation_file, 0, sizeof(*rotation_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return 0;
    if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
        (void)bda_fs_close_raw(file);
        return 0;
    }
    read = bda_fs_read_raw(
        file, rotation_file, sizeof(*rotation_file)
    );
    (void)bda_fs_close_raw(file);
    if (read != (int)sizeof(*rotation_file))
        bda_memset(rotation_file, 0, sizeof(*rotation_file));
    return read == (int)sizeof(*rotation_file);
}

static int pal3_save_read_switch_file(
    pal3_save_switch_file_disk_t *switch_file
)
{
    int file;
    u32 index;
    int present = 0;
    bda_memset(switch_file, 0, sizeof(*switch_file));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file))
        return 0;
    for (index = 0u; index < PAL3_SAVE_SLOT_COUNT; ++index) {
        pal3_save_switch_slot_disk_t *slot = &switch_file->slots[index];
        u32 layout;
        for (layout = 0u; layout < 2u; ++layout) {
            u32 size = layout ? PAL3_SAVE_EARLY_V4_SLOT_SIZE : sizeof(*slot);
            s32 offset = PAL3_SAVE_SWITCH_OFFSET + (s32)(index * size);
            bda_memset(slot, 0, sizeof(*slot));
            if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset ||
                bda_fs_read_raw(file, slot, size) != (int)size ||
                slot->magic != PAL3_SAVE_SWITCH_MAGIC ||
                slot->header_size != 24u || slot->payload_size != size - 24u ||
                slot->payload_crc32 != pal3_save_crc32(&slot->payload, size - 24u))
                continue;
            if (layout) {
                /* The first V4 layout ended immediately before sword. */
                slot->payload.sword.attack = 35u;
                slot->payload.sword.sync_rate = 10u;
                slot->payload.sword.skill_id = 2224u;
                slot->payload_size = sizeof(slot->payload);
                slot->payload_crc32 = pal3_save_crc32(&slot->payload, sizeof(slot->payload));
            }
            present = 1;
            break;
        }
        if (layout == 2u) bda_memset(slot, 0, sizeof(*slot));
    }
    (void)bda_fs_close_raw(file);
    return present;
}

static int pal3_save_read_world_file(pal3_save_world_file_disk_t *world,
    pal3_save_switch_file_disk_t *state, const pal3_save_file_disk_t *base)
{
    int file, read;
    u32 i;
    bda_memset(world, 0, sizeof(*world));
    file = bda_fs_fopen_raw(pal3_save_current_path(), "rb");
    if (!bda_fs_file_is_valid(file)) return 0;
    if (bda_fs_seek_raw(file, PAL3_SAVE_WORLD_OFFSET, BDA_SEEK_SET) != PAL3_SAVE_WORLD_OFFSET) {
        (void)bda_fs_close_raw(file); return 0;
    }
    read = bda_fs_read_raw(file, world, sizeof(*world));
    (void)bda_fs_close_raw(file);
    for (i = 0u; i < PAL3_SAVE_SLOT_COUNT; ++i) {
        if (read < (int)((i + 1u) * sizeof(world->slots[0])))
            bda_memset(&world->slots[i], 0, sizeof(world->slots[i]));
        if (base->slots[i].format_version == PAL3_SAVE_VERSION) {
            state->slots[i] = world->slots[i].payload.state;
            /* P3W owns this header word for the purple-powder timer. The
             * embedded P3S payload and its checksum keep the V4 layout. */
            state->slots[i].reserved = 0u;
        }
    }
    return read > 0;
}

static int pal3_save_switch_slot_valid(
    const pal3_save_switch_slot_disk_t *slot
)
{
    u32 index;
    if (slot->magic != PAL3_SAVE_SWITCH_MAGIC ||
        slot->format_version != PAL3_SAVE_SWITCH_VERSION ||
        slot->header_size != sizeof(*slot) - sizeof(slot->payload) ||
        slot->sequence == 0u || slot->reserved != 0u ||
        slot->payload_size != sizeof(slot->payload) ||
        slot->payload.count > PAL3_MAZE_SWITCH_CAPACITY ||
        slot->payload.inventory_count > PAL3_INVENTORY_CAPACITY ||
        slot->payload.sword.purified_mask > 0x3ffu ||
        slot->payload.sword.attack < 35u || slot->payload.sword.attack > 220u ||
        slot->payload.sword.skill_id < 2201u || slot->payload.sword.skill_id > 2224u ||
        slot->payload.sword.sync_rate < 1u || slot->payload.sword.sync_rate > 20u ||
        slot->payload.sword.element > 4u || slot->payload.sword.charge > PAL3_SWORD_CHARGE_MAX ||
        slot->payload.sword.reserved != 0u ||
        slot->payload_crc32 != pal3_save_crc32(
            &slot->payload, sizeof(slot->payload)))
        return 0;
    for (index = 0u; index < slot->payload.count; ++index) {
        const pal3_save_switch_v2_disk_t *entry =
            &slot->payload.entries[index];
        u32 previous;
        if (entry->scene_key == 0u || entry->value > 1u ||
            entry->reserved != 0u)
            return 0;
        for (previous = 0u; previous < index; ++previous) {
            const pal3_save_switch_v2_disk_t *other =
                &slot->payload.entries[previous];
            if (other->scene_key == entry->scene_key &&
                other->object_id == entry->object_id)
                return 0;
        }
    }
    for (index = 0u; index < slot->payload.inventory_count; ++index) {
        const pal3_save_inventory_extension_disk_t *entry =
            &slot->payload.inventory[index];
        u32 previous;
        if (entry->item_id == 0u || entry->count == 0u || entry->reserved != 0u)
            return 0;
        for (previous = 0u; previous < index; ++previous)
            if (slot->payload.inventory[previous].item_id == entry->item_id)
                return 0;
    }
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        const pal3_save_skill_set_disk_t *skills = &slot->payload.skills[index];
        u32 skill_index;
        if (skills->count > PAL3_LEARNED_SKILL_CAPACITY)
            return 0;
        for (skill_index = 0u; skill_index < skills->count; ++skill_index) {
            const pal3_save_skill_disk_t *skill = &skills->entries[skill_index];
            u32 previous;
            if (skill->skill_id == 0u || skill->level == 0u ||
                skill->level > 4u || skill->reserved != 0u)
                return 0;
            for (previous = 0u; previous < skill_index; ++previous)
                if (skills->entries[previous].skill_id == skill->skill_id)
                    return 0;
        }
    }
    return 1;
}

static int pal3_save_complete_slot_valid(
    const pal3_save_slot_disk_t *slot,
    const pal3_save_switch_slot_disk_t *switch_slot
)
{
    u32 index;
    u32 prefix_count;
    if (!pal3_save_slot_valid(slot))
        return 0;
    if (slot->format_version < PAL3_SAVE_VERSION_V4)
        return 1;
    if (!pal3_save_switch_slot_valid(switch_slot) ||
        switch_slot->sequence != slot->sequence)
        return 0;
    prefix_count = switch_slot->payload.count;
    if (prefix_count > PAL3_SAVE_LEGACY_SWITCH_CAPACITY)
        prefix_count = PAL3_SAVE_LEGACY_SWITCH_CAPACITY;
    if (slot->payload.v3.switch_count != prefix_count)
        return 0;
    for (index = 0u; index < prefix_count; ++index) {
        const pal3_save_switch_v2_disk_t *entry =
            &switch_slot->payload.entries[index];
        const pal3_save_switch_v3_disk_t *prefix =
            &slot->payload.v3.switches[index];
        if (prefix->scene_key != entry->scene_key ||
            prefix->object_id != (u8)entry->object_id ||
            prefix->value != entry->value)
            return 0;
    }
    return 1;
}

static void pal3_save_prepare_switches(
    pal3_save_switch_slot_disk_t *slot,
    const pal3_game_t *game,
    u32 sequence
)
{
    u32 index;
    pal3_sword_state_t sword = pal3_sword_current(game);
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_SWITCH_MAGIC;
    slot->format_version = PAL3_SAVE_SWITCH_VERSION;
    slot->header_size = (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = sequence;
    slot->payload_size = sizeof(slot->payload);
    for (index = 0u; index < game->maze_switch_count; ++index) {
        const pal3_maze_switch_t *source = &game->maze_switches[index];
        pal3_save_switch_v2_disk_t *destination;
        if (!source->used)
            continue;
        destination = &slot->payload.entries[slot->payload.count++];
        destination->scene_key = source->scene_key;
        destination->object_id = source->object_id;
        destination->value = source->value;
    }
    slot->payload.inventory_count = game->inventory_count;
    for (index = 0u; index < game->inventory_count; ++index) {
        slot->payload.inventory[index].item_id = game->inventory[index].item_id;
        slot->payload.inventory[index].count = game->inventory[index].count;
    }
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        const pal3_party_member_state_t *member = &game->party_members[index];
        pal3_save_skill_set_disk_t *skills = &slot->payload.skills[index];
        u32 skill_index;
        skills->count = member->skill_count;
        for (skill_index = 0u; skill_index < skills->count; ++skill_index) {
            skills->entries[skill_index].skill_id = member->skill_ids[skill_index];
            skills->entries[skill_index].level = member->skill_levels[skill_index];
            skills->entries[skill_index].usage_count = member->skill_usage_counts[skill_index];
        }
    }
    slot->payload.sword.purified_mask = sword.purified_mask;
    slot->payload.sword.attack = sword.attack;
    slot->payload.sword.skill_id = sword.skill_id;
    slot->payload.sword.sync_rate = sword.sync_rate;
    slot->payload.sword.element = sword.element;
    slot->payload.sword.charge = sword.charge;
    slot->payload.sword.reserved = sword.reserved;
    slot->payload_crc32 = pal3_save_crc32(&slot->payload, sizeof(slot->payload));
}

static void pal3_save_apply_full_progression(
    pal3_game_t *game, const pal3_save_switch_slot_disk_t *slot
)
{
    u32 index;
    game->sword.purified_mask = slot->payload.sword.purified_mask;
    game->sword.attack = slot->payload.sword.attack;
    game->sword.skill_id = slot->payload.sword.skill_id;
    game->sword.sync_rate = slot->payload.sword.sync_rate;
    game->sword.element = slot->payload.sword.element;
    game->sword.charge = slot->payload.sword.charge;
    game->sword.reserved = 0u;
    game->inventory_count = (u16)slot->payload.inventory_count;
    bda_memset(game->inventory, 0, sizeof(game->inventory));
    for (index = 0u; index < game->inventory_count; ++index) {
        game->inventory[index].item_id = slot->payload.inventory[index].item_id;
        game->inventory[index].count = slot->payload.inventory[index].count;
    }
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        pal3_party_member_state_t *member = &game->party_members[index];
        const pal3_save_skill_set_disk_t *skills = &slot->payload.skills[index];
        u32 skill_index;
        member->skill_count = (u8)skills->count;
        bda_memset(member->skill_ids, 0, sizeof(member->skill_ids));
        bda_memset(member->skill_levels, 0, sizeof(member->skill_levels));
        bda_memset(member->skill_usage_counts, 0, sizeof(member->skill_usage_counts));
        for (skill_index = 0u; skill_index < skills->count; ++skill_index) {
            member->skill_ids[skill_index] = skills->entries[skill_index].skill_id;
            member->skill_levels[skill_index] = skills->entries[skill_index].level;
            member->skill_usage_counts[skill_index] = skills->entries[skill_index].usage_count;
        }
    }
}

/* V5's existing world-state word formerly held only lure milliseconds.
 * Bit 31 marks a five-flag field-effect value, with the common remaining
 * milliseconds in bits 0..15. Old 0..60000 values retain their old meaning. */
static int pal3_save_field_word_valid(u32 word)
{
    if (!(word & 0x80000000u)) return word<=60000u;
    return !(word & 0x7fe00000u) && (word & 0x001f0000u) &&
        (word & 0xffffu)>0u && (word & 0xffffu)<=60000u;
}
static u32 pal3_save_field_word(const pal3_game_t *game)
{
    if(!game->field_effects_mask && !game->field_effects_ms)
        return game->encounter_lure_ms;
    if(!game->field_effects_mask ||
        (game->field_effects_mask & ~PAL3_FIELD_EFFECT_MASK) ||
        !game->field_effects_ms || game->field_effects_ms>60000u ||
        game->encounter_lure_ms!=((game->field_effects_mask & PAL3_FIELD_LURE)
            ? game->field_effects_ms : 0u))return 0xffffffffu;
    return 0x80000000u | ((u32)game->field_effects_mask<<16u) | game->field_effects_ms;
}
static void pal3_save_apply_field_word(pal3_game_t *game,u32 word)
{
    game->field_effects_ms=(u16)word;
    game->field_effects_mask=(word & 0x80000000u)
        ? (u8)((word>>16u)&PAL3_FIELD_EFFECT_MASK) : word ? PAL3_FIELD_LURE : 0u;
    game->encounter_lure_ms=(game->field_effects_mask & PAL3_FIELD_LURE)
        ? game->field_effects_ms : 0u;
}

static int pal3_save_snapshot_valid(
    u32 index,
    const pal3_save_file_disk_t *base,
    const pal3_save_switch_file_disk_t *state,
    const pal3_save_extension_file_disk_t *progression,
    const pal3_save_equipment_file_disk_t *equipment,
    const pal3_save_pawnshop_file_disk_t *pawnshop,
    const pal3_save_rotation_file_disk_t *rotation,
    const pal3_save_world_file_disk_t *world
)
{
    const pal3_save_slot_disk_t *slot = &base->slots[index];
    if (!pal3_save_complete_slot_valid(slot, &state->slots[index]))
        return 0;
    if (slot->format_version < PAL3_SAVE_VERSION_V4)
        return 1;
    if (slot->format_version == PAL3_SAVE_VERSION) {
        const pal3_save_world_slot_disk_t *w = &world->slots[index];
        if (w->magic != PAL3_SAVE_WORLD_MAGIC ||
            w->format_version != PAL3_SAVE_WORLD_VERSION ||
            w->header_size != 24u || w->sequence != slot->sequence ||
            w->reserved || !pal3_save_field_word_valid(w->payload.state.reserved) ||
            w->payload_size != sizeof(w->payload) ||
            w->payload_crc32 != pal3_save_crc32(&w->payload, sizeof(w->payload)))
            return 0;
    }
    return pal3_save_extension_slot_valid(&progression->slots[index]) &&
        progression->slots[index].sequence == slot->sequence &&
        pal3_save_equipment_slot_valid(&equipment->slots[index]) &&
        equipment->slots[index].sequence == slot->sequence &&
        pal3_save_pawnshop_slot_valid(&pawnshop->slots[index]) &&
        pawnshop->slots[index].sequence == slot->sequence &&
        pal3_save_rotation_slot_valid(&rotation->slots[index]) &&
        rotation->slots[index].sequence == slot->sequence;
}

static pal3_save_result_t __attribute__((optimize("Os", "no-inline-functions")))
pal3_save_write_current(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm,
    const pal3_audio_t *audio
)
{
    pal3_save_file_disk_t save_file;
    pal3_save_file_disk_t empty_prefix;
    pal3_save_extension_file_disk_t extension_file;
    pal3_save_equipment_file_disk_t equipment_file;
    pal3_save_pawnshop_file_disk_t pawnshop_file;
    pal3_save_rotation_file_disk_t rotation_file;
    pal3_save_switch_file_disk_t switch_file;
    pal3_save_world_file_disk_t world_file;
    pal3_save_slot_disk_t *slot;
    pal3_save_extension_slot_disk_t *extension_slot;
    pal3_save_equipment_slot_disk_t *equipment_slot;
    pal3_save_pawnshop_slot_disk_t *pawnshop_slot;
    pal3_save_rotation_slot_disk_t *rotation_slot;
    pal3_save_switch_slot_disk_t *switch_slot;
    pal3_save_world_slot_disk_t *world_slot;
    u32 valid_first;
    u32 valid_second;
    u32 slot_index;
    u32 maximum_sequence = 0u;
    u32 global_index;
    u32 switch_index;
    int extension_present;
    int equipment_present;
    int pawnshop_present;
    int rotation_present;
    int world_present;
    int file;
    int written;
    if (!assets || !game || !vm || !audio ||
        vm->state != PAL3_SCE_VM_IDLE)
        return PAL3_SAVE_ERR_ARGUMENT;
    if (game->maze_switch_count > PAL3_MAZE_SWITCH_CAPACITY ||
        game->inventory_count > PAL3_INVENTORY_CAPACITY ||
        game->encounter_lure_ms > 60000u ||
        !pal3_save_field_word_valid(pal3_save_field_word(game)) ||
        vm->global_count > PAL3_SCE_GLOBAL_CAPACITY)
        return PAL3_SAVE_ERR_GLOBALS;
    for (global_index = 0u; global_index < PAL3_PARTY_MEMBER_CAPACITY; ++global_index)
        if (game->party_members[global_index].skill_count > PAL3_LEARNED_SKILL_CAPACITY)
            return PAL3_SAVE_ERR_GLOBALS;
    pal3_save_read_file(&save_file);
    extension_present = pal3_save_read_extension_file(
        &extension_file
    );
    equipment_present = pal3_save_read_equipment_file(
        &equipment_file
    );
    pawnshop_present = pal3_save_read_pawnshop_file(
        &pawnshop_file
    );
    rotation_present = pal3_save_read_rotation_file(
        &rotation_file
    );
    (void)pal3_save_read_switch_file(&switch_file);
    world_present = pal3_save_read_world_file(&world_file, &switch_file, &save_file);
    valid_first = (u32)pal3_save_snapshot_valid(0u, &save_file,
        &switch_file, &extension_file, &equipment_file, &pawnshop_file, &rotation_file, &world_file);
    valid_second = (u32)pal3_save_snapshot_valid(1u, &save_file,
        &switch_file, &extension_file, &equipment_file, &pawnshop_file, &rotation_file, &world_file);
    if (valid_first)
        maximum_sequence = save_file.slots[0].sequence;
    if (valid_second &&
        save_file.slots[1].sequence > maximum_sequence)
        maximum_sequence = save_file.slots[1].sequence;
    if (!valid_first)
        slot_index = 0u;
    else if (!valid_second)
        slot_index = 1u;
    else
        slot_index = save_file.slots[0].sequence <=
            save_file.slots[1].sequence ? 0u : 1u;
    slot = &save_file.slots[slot_index];
    bda_memset(slot, 0, sizeof(*slot));
    slot->magic = PAL3_SAVE_MAGIC;
    slot->format_version = PAL3_SAVE_VERSION;
    slot->header_size =
        (u16)(sizeof(*slot) - sizeof(slot->payload));
    slot->sequence = maximum_sequence + 1u;
    if (slot->sequence == 0u)
        slot->sequence = 1u;
    slot->payload_size = sizeof(slot->payload);
    slot->reserved = pal3_save_music_pack(audio);
    pal3_save_copy_name(
        slot->payload.v3.scene, assets->current_scene
    );
    pal3_save_copy_name(
        slot->payload.v3.subscene, assets->current_subscene
    );
    slot->payload.v3.world_x_q16 = game->player.world_x_q16;
    slot->payload.v3.world_z_q16 = game->player.world_z_q16;
    slot->payload.v3.facing_x_q15 = game->player.facing_x_q15;
    slot->payload.v3.facing_z_q15 = game->player.facing_z_q15;
    slot->payload.v3.nav_layer = game->player.nav_layer;
    for (global_index = 0u;
         global_index < vm->global_count;
        ++global_index) {
        const pal3_sce_global_t *source = &vm->globals[global_index];
        pal3_save_global_v2_disk_t *destination;
        if (!source->used)
            continue;
        if (slot->payload.v3.global_count >=
            PAL3_SCE_GLOBAL_CAPACITY)
            return PAL3_SAVE_ERR_GLOBALS;
        destination = &slot->payload.v3.globals[
            slot->payload.v3.global_count++
        ];
        destination->id = source->id;
        destination->value = source->value;
    }
    for (switch_index = 0u;
         switch_index < game->maze_switch_count;
         ++switch_index) {
        const pal3_maze_switch_t *source =
            &game->maze_switches[switch_index];
        pal3_save_switch_v3_disk_t *destination;
        if (!source->used)
            continue;
        if (slot->payload.v3.switch_count >=
            PAL3_SAVE_LEGACY_SWITCH_CAPACITY)
            break;
        destination = &slot->payload.v3.switches[
            slot->payload.v3.switch_count++
        ];
        destination->scene_key = source->scene_key;
        destination->object_id = (u8)source->object_id;
        destination->value = source->value;
    }
    bda_memcpy(
        slot->payload.v3.treasure_open_words,
        game->treasure_open_words,
        sizeof(game->treasure_open_words)
    );
    slot->payload_crc32 = pal3_save_crc32(
        &slot->payload, sizeof(slot->payload)
    );
    extension_slot = &extension_file.slots[slot_index];
    pal3_save_prepare_extension(
        extension_slot, game, slot->sequence
    );
    if (!pal3_save_extension_slot_valid(extension_slot))
        return PAL3_SAVE_ERR_GLOBALS;
    equipment_slot = &equipment_file.slots[slot_index];
    pal3_save_prepare_equipment(
        equipment_slot, game, slot->sequence
    );
    if (!pal3_save_equipment_slot_valid(equipment_slot))
        return PAL3_SAVE_ERR_GLOBALS;
    pawnshop_slot = &pawnshop_file.slots[slot_index];
    pal3_save_prepare_pawnshop(
        pawnshop_slot, game, slot->sequence
    );
    if (!pal3_save_pawnshop_slot_valid(pawnshop_slot))
        return PAL3_SAVE_ERR_GLOBALS;
    rotation_slot = &rotation_file.slots[slot_index];
    pal3_save_prepare_rotation(
        rotation_slot, game, slot->sequence
    );
    if (!pal3_save_rotation_slot_valid(rotation_slot))
        return PAL3_SAVE_ERR_GLOBALS;
    switch_slot = &switch_file.slots[slot_index];
    pal3_save_prepare_switches(switch_slot, game, slot->sequence);
    if (!pal3_save_complete_slot_valid(slot, switch_slot))
        return PAL3_SAVE_ERR_GLOBALS;
    world_slot = &world_file.slots[slot_index];
    bda_memset(world_slot, 0, sizeof(*world_slot));
    world_slot->magic = PAL3_SAVE_WORLD_MAGIC;
    world_slot->format_version = PAL3_SAVE_WORLD_VERSION;
    world_slot->header_size = 24u;
    world_slot->sequence = slot->sequence;
    world_slot->payload_size = sizeof(world_slot->payload);
    world_slot->payload.state = *switch_slot;
    world_slot->payload.state.reserved = pal3_save_field_word(game);
    bda_memcpy(world_slot->payload.pickups, game->pickup_taken_words,
        sizeof(world_slot->payload.pickups));
    bda_memcpy(world_slot->payload.encounters, game->encounter_defeated_words,
        sizeof(world_slot->payload.encounters));
    bda_memcpy(world_slot->payload.pickup_failures, game->pickup_failure_words,
        sizeof(world_slot->payload.pickup_failures));
    world_slot->payload_crc32 = pal3_save_crc32(&world_slot->payload,
        sizeof(world_slot->payload));
    file = bda_fs_fopen_raw(
        pal3_save_current_path(),
        valid_first || valid_second || extension_present ||
            equipment_present || pawnshop_present || rotation_present
            ? "r+b" : "wb"
    );
    if (!bda_fs_file_is_valid(file))
        return PAL3_SAVE_ERR_OPEN;
    if (!valid_first && !valid_second) {
        bda_memset(&empty_prefix, 0, sizeof(empty_prefix));
        written = bda_fs_write_raw(
            file, &empty_prefix, sizeof(empty_prefix)
        );
        if (written != (int)sizeof(empty_prefix)) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
    }
    if (extension_present) {
        s32 offset = (s32)(
            sizeof(pal3_save_file_disk_t) +
            slot_index * sizeof(*extension_slot)
        );
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
        written = bda_fs_write_raw(
            file, extension_slot, sizeof(*extension_slot)
        );
        if (written != (int)sizeof(*extension_slot)) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
    } else {
        s32 offset = (s32)sizeof(pal3_save_file_disk_t);
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
        written = bda_fs_write_raw(
            file, &extension_file, sizeof(extension_file)
        );
        if (written != (int)sizeof(extension_file)) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
    }
    {
        s32 offset = (s32)(
            sizeof(pal3_save_file_disk_t) +
            sizeof(pal3_save_extension_file_disk_t) +
            (equipment_present
                ? slot_index * sizeof(*equipment_slot) : 0u)
        );
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
        if (equipment_present) {
            written = bda_fs_write_raw(
                file, equipment_slot, sizeof(*equipment_slot)
            );
            if (written != (int)sizeof(*equipment_slot)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        } else {
            written = bda_fs_write_raw(
                file, &equipment_file, sizeof(equipment_file)
            );
            if (written != (int)sizeof(equipment_file)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        }
    }
    {
        s32 offset = (s32)(
            sizeof(pal3_save_file_disk_t) +
            sizeof(pal3_save_extension_file_disk_t) +
            sizeof(pal3_save_equipment_file_disk_t) +
            (pawnshop_present
                ? slot_index * sizeof(*pawnshop_slot) : 0u)
        );
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
        if (pawnshop_present) {
            written = bda_fs_write_raw(
                file, pawnshop_slot, sizeof(*pawnshop_slot)
            );
            if (written != (int)sizeof(*pawnshop_slot)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        } else {
            written = bda_fs_write_raw(
                file, &pawnshop_file, sizeof(pawnshop_file)
            );
            if (written != (int)sizeof(pawnshop_file)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        }
    }
    {
        s32 offset = (s32)(
            sizeof(pal3_save_file_disk_t) +
            sizeof(pal3_save_extension_file_disk_t) +
            sizeof(pal3_save_equipment_file_disk_t) +
            sizeof(pal3_save_pawnshop_file_disk_t) +
            (rotation_present
                ? slot_index * sizeof(*rotation_slot) : 0u)
        );
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
        if (rotation_present) {
            written = bda_fs_write_raw(
                file, rotation_slot, sizeof(*rotation_slot)
            );
            if (written != (int)sizeof(*rotation_slot)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        } else {
            written = bda_fs_write_raw(
                file, &rotation_file, sizeof(rotation_file)
            );
            if (written != (int)sizeof(rotation_file)) {
                (void)bda_fs_close_raw(file);
                return PAL3_SAVE_ERR_WRITE;
            }
        }
    }
    {
        s32 offset = PAL3_SAVE_WORLD_OFFSET + (s32)(
            world_present ? slot_index * sizeof(*world_slot) : 0u);
        u32 size = world_present ? sizeof(*world_slot) : sizeof(world_file);
        const void *data = world_present
            ? (const void *)world_slot : (const void *)&world_file;
        if (!pal3_save_seek_for_write(file, offset) ||
            bda_fs_write_raw(file, data, size) != (int)size) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
    }
    (void)bda_fs_close_raw(file);
    file = bda_fs_fopen_raw(pal3_save_current_path(), "r+b");
    if (!bda_fs_file_is_valid(file))
        return PAL3_SAVE_ERR_OPEN;
    {
        s32 offset = (s32)(slot_index * sizeof(*slot));
        if (bda_fs_seek_raw(file, offset, BDA_SEEK_SET) != offset) {
            (void)bda_fs_close_raw(file);
            return PAL3_SAVE_ERR_WRITE;
        }
    }
    written = bda_fs_write_raw(file, slot, sizeof(*slot));
    (void)bda_fs_close_raw(file);
    if (written != (int)sizeof(*slot))
        return PAL3_SAVE_ERR_WRITE;
    pal3_log_u32(PAL3_LOG_SAVE "SLOT=", slot_index);
    pal3_log_u32(PAL3_LOG_SAVE "SEQUENCE=", slot->sequence);
    pal3_log_u32(PAL3_LOG_SAVE "VERSION=", slot->format_version);
    pal3_log_u32(
        PAL3_LOG_SAVE "GLOBALS=", slot->payload.v3.global_count
    );
    pal3_log_u32(
        PAL3_LOG_SAVE "SWITCHES=", switch_slot->payload.count
    );
    pal3_log_u32(PAL3_LOG_SAVE "EXTENSION=", 1u);
    return PAL3_SAVE_OK;
}

static pal3_save_result_t __attribute__((optimize("Os", "no-inline-functions")))
pal3_save_read_current(
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_sce_vm_t *vm,
    pal3_audio_t *audio
)
{
    pal3_save_file_disk_t save_file;
    pal3_save_extension_file_disk_t extension_file;
    pal3_save_equipment_file_disk_t equipment_file;
    pal3_save_pawnshop_file_disk_t pawnshop_file;
    pal3_save_rotation_file_disk_t rotation_file;
    pal3_save_switch_file_disk_t switch_file;
    pal3_save_world_file_disk_t world_file;
    const pal3_save_slot_disk_t *slot;
    const pal3_save_extension_slot_disk_t *extension_slot;
    const pal3_save_equipment_slot_disk_t *equipment_slot;
    const pal3_save_pawnshop_slot_disk_t *pawnshop_slot;
    const pal3_save_rotation_slot_disk_t *rotation_slot;
    const pal3_save_switch_slot_disk_t *switch_slot;
    u32 valid_first;
    u32 valid_second;
    u32 slot_index;
    u32 global_index;
    u32 switch_index;
    u32 global_count;
    u32 switch_count;
    const char *saved_scene;
    const char *saved_subscene;
    s32 world_x_q16;
    s32 world_z_q16;
    s32 facing_x_q15;
    s32 facing_z_q15;
    u32 nav_layer;
    int extension_valid;
    int equipment_valid;
    int pawnshop_valid;
    int rotation_valid;
    pal3_asset_result_t scene_result;
    if (!assets || !game || !vm || !audio ||
        (vm->state != PAL3_SCE_VM_IDLE &&
         vm->state != PAL3_SCE_VM_WAIT_COMBAT))
        return PAL3_SAVE_ERR_ARGUMENT;
    pal3_save_read_file(&save_file);
    (void)pal3_save_read_extension_file(&extension_file);
    (void)pal3_save_read_equipment_file(&equipment_file);
    (void)pal3_save_read_pawnshop_file(&pawnshop_file);
    (void)pal3_save_read_rotation_file(&rotation_file);
    (void)pal3_save_read_switch_file(&switch_file);
    (void)pal3_save_read_world_file(&world_file, &switch_file, &save_file);
    valid_first = (u32)pal3_save_snapshot_valid(0u, &save_file,
        &switch_file, &extension_file, &equipment_file, &pawnshop_file, &rotation_file, &world_file);
    valid_second = (u32)pal3_save_snapshot_valid(1u, &save_file,
        &switch_file, &extension_file, &equipment_file, &pawnshop_file, &rotation_file, &world_file);
    if (!valid_first && !valid_second)
        return PAL3_SAVE_ERR_EMPTY;
    if (!valid_first)
        slot_index = 1u;
    else if (!valid_second)
        slot_index = 0u;
    else
        slot_index = save_file.slots[1].sequence >
            save_file.slots[0].sequence ? 1u : 0u;
    slot = &save_file.slots[slot_index];
    switch_slot = &switch_file.slots[slot_index];
    extension_slot = &extension_file.slots[slot_index];
    extension_valid = pal3_save_extension_slot_valid(
        extension_slot
    ) && extension_slot->sequence == slot->sequence;
    equipment_slot = &equipment_file.slots[slot_index];
    equipment_valid = extension_valid &&
        pal3_save_equipment_slot_valid(equipment_slot) &&
        equipment_slot->sequence == slot->sequence;
    pawnshop_slot = &pawnshop_file.slots[slot_index];
    pawnshop_valid = equipment_valid &&
        pal3_save_pawnshop_slot_valid(pawnshop_slot) &&
        pawnshop_slot->sequence == slot->sequence;
    rotation_slot = &rotation_file.slots[slot_index];
    rotation_valid = extension_valid &&
        pal3_save_rotation_slot_valid(rotation_slot) &&
        rotation_slot->sequence == slot->sequence;
    if (slot->format_version == PAL3_SAVE_VERSION_V1) {
        saved_scene = slot->payload.v1.scene;
        saved_subscene = slot->payload.v1.subscene;
        world_x_q16 = slot->payload.v1.world_x_q16;
        world_z_q16 = slot->payload.v1.world_z_q16;
        facing_x_q15 = slot->payload.v1.facing_x_q15;
        facing_z_q15 = slot->payload.v1.facing_z_q15;
        nav_layer = slot->payload.v1.nav_layer;
        global_count = slot->payload.v1.global_count;
        switch_count = 0u;
    } else {
        saved_scene = slot->payload.v2.scene;
        saved_subscene = slot->payload.v2.subscene;
        world_x_q16 = slot->payload.v2.world_x_q16;
        world_z_q16 = slot->payload.v2.world_z_q16;
        facing_x_q15 = slot->payload.v2.facing_x_q15;
        facing_z_q15 = slot->payload.v2.facing_z_q15;
        nav_layer = slot->payload.v2.nav_layer;
        global_count = slot->payload.v2.global_count;
        switch_count = slot->payload.v2.switch_count;
    }
    if (!pal3_save_name_equal(
            assets->current_scene, saved_scene
        ) ||
        !pal3_save_name_equal(
            assets->current_subscene, saved_subscene
        )) {
        scene_result = pal3_asset_bundle_switch_scene(
            assets, saved_scene, saved_subscene
        );
        if (scene_result != PAL3_ASSET_OK)
            return PAL3_SAVE_ERR_SCENE;
    }
    if (pal3_game_progression_reset(game, assets) != 0)
        return PAL3_SAVE_ERR_GLOBALS;
    /* Legacy formats predate sword growth; never carry a newer game's
     * purification state into an older save. */
    pal3_sword_reset(game);
    bda_memset(game->pickup_taken_words, 0, sizeof(game->pickup_taken_words));
    bda_memset(game->encounter_defeated_words, 0, sizeof(game->encounter_defeated_words));
    bda_memset(game->pickup_failure_words, 0, sizeof(game->pickup_failure_words));
    game->encounter_lure_ms = 0u;
    game->field_effects_ms = 0u;
    game->field_effects_mask = 0u;
    if (extension_valid)
        pal3_save_apply_extension(game, extension_slot);
    if (slot->format_version >= PAL3_SAVE_VERSION_V4)
        pal3_save_apply_full_progression(game, switch_slot);
    if (slot->format_version == PAL3_SAVE_VERSION) {
        pal3_save_apply_field_word(game,world_file.slots[slot_index].payload.state.reserved);
        bda_memcpy(game->pickup_taken_words, world_file.slots[slot_index].payload.pickups,
            sizeof(game->pickup_taken_words));
        bda_memcpy(game->encounter_defeated_words, world_file.slots[slot_index].payload.encounters,
            sizeof(game->encounter_defeated_words));
        bda_memcpy(game->pickup_failure_words, world_file.slots[slot_index].payload.pickup_failures,
            sizeof(game->pickup_failure_words));
    }
    if (equipment_valid && pal3_save_equipment_assets_valid(
            equipment_slot, game, assets
        )) {
        pal3_save_apply_equipment(game, assets, equipment_slot);
        if (pawnshop_valid &&
            pawnshop_slot->payload.stock_level ==
                game->pawnshop_investment / 125000u)
            pal3_save_apply_pawnshop(game, pawnshop_slot);
        else {
            pawnshop_valid = 0;
            pal3_save_migrate_legacy_pawnshop(game);
        }
    } else {
        equipment_valid = 0;
        pawnshop_valid = 0;
    }
    pal3_save_clamp_party_resources(game, assets);
    bda_memset(
        game->maze_switches, 0, sizeof(game->maze_switches)
    );
    game->maze_switch_count = 0u;
    bda_memset(
        game->treasure_open_words,
        0,
        sizeof(game->treasure_open_words)
    );
    if (slot->format_version >= PAL3_SAVE_VERSION_V3)
        bda_memcpy(
            game->treasure_open_words,
            slot->payload.v3.treasure_open_words,
            sizeof(game->treasure_open_words)
        );
    if (slot->format_version >= PAL3_SAVE_VERSION_V4)
        switch_count = switch_slot->payload.count;
    for (switch_index = 0u;
         switch_index < switch_count;
         ++switch_index) {
        u32 scene_key;
        u16 object_id;
        u8 value;
        if (slot->format_version >= PAL3_SAVE_VERSION_V4) {
            const pal3_save_switch_v2_disk_t *entry =
                &switch_slot->payload.entries[switch_index];
            scene_key = entry->scene_key;
            object_id = entry->object_id;
            value = entry->value;
        } else if (slot->format_version >= PAL3_SAVE_VERSION_V3) {
            const pal3_save_switch_v3_disk_t *entry =
                &slot->payload.v3.switches[switch_index];
            scene_key = entry->scene_key;
            object_id = entry->object_id;
            value = entry->value;
        } else {
            const pal3_save_switch_v2_disk_t *entry =
                &slot->payload.v2.switches[switch_index];
            scene_key = entry->scene_key;
            object_id = entry->object_id;
            value = entry->value;
        }
        if (pal3_game_maze_switch_set_key(
                game,
                scene_key,
                object_id,
                value
            ) != 0)
            return PAL3_SAVE_ERR_GLOBALS;
    }
    pal3_game_scene_changed(game, assets);
    if (rotation_valid)
        pal3_save_apply_rotation(game, rotation_slot);
    if (pal3_game_restore_player(
            game,
            assets,
            world_x_q16,
            world_z_q16,
            (u16)nav_layer,
            (s16)facing_x_q15,
            (s16)facing_z_q15
        ) != 0)
        return PAL3_SAVE_ERR_POSITION;
    pal3_sce_vm_init(vm, assets->script);
    pal3_asset_bundle_collect_scripts(assets, vm);
    for (global_index = 0u;
         global_index < global_count;
         ++global_index) {
        s16 id;
        s32 saved_value;
        if (slot->format_version == PAL3_SAVE_VERSION_V1) {
            id = (s16)slot->payload.v1.globals[global_index].id;
            saved_value =
                slot->payload.v1.globals[global_index].value;
        } else {
            id = slot->payload.v2.globals[global_index].id;
            saved_value =
                slot->payload.v2.globals[global_index].value;
        }
        if (pal3_sce_vm_set_global(
                vm, id, saved_value
            ) != 0)
            return PAL3_SAVE_ERR_GLOBALS;
    }
    /* Applying old growth slots replaces reset's skill arrays. Restore only
     * missing innate entries before deriving proficiency/level unlocks. */
    if (pal3_game_seed_initial_skills(game, assets) < 0 ||
        pal3_game_refresh_skills(game, assets) < 0)
        return PAL3_SAVE_ERR_GLOBALS;
    pal3_log_u32(PAL3_LOG_LOAD "SLOT=", slot_index);
    pal3_log_u32(PAL3_LOG_LOAD "SEQUENCE=", slot->sequence);
    pal3_log_u32(PAL3_LOG_LOAD "VERSION=", slot->format_version);
    pal3_log_u32(PAL3_LOG_LOAD "GLOBALS=", global_count);
    pal3_log_u32(PAL3_LOG_LOAD "SWITCHES=", switch_count);
    pal3_log_u32(
        PAL3_LOG_LOAD "EXTENSION=", extension_valid ? 1u : 0u
    );
    {
        char music_name[6];
        int music_state = pal3_save_music_unpack(
            slot->reserved, music_name
        );
        if (music_state > 0) {
            if (music_name[0] == '\0')
                pal3_audio_stop_music(audio);
            else
                (void)pal3_audio_play_music(audio, music_name, 0);
        }
        if(music_state==0 || (music_state>0 && music_name[0]=='\0'))
            (void)pal3_audio_play_scene_music(audio,assets->current_scene,assets->current_subscene);
    }
    return PAL3_SAVE_OK;
}

const char *pal3_save_result_text(pal3_save_result_t result)
{
    switch (result) {
        case PAL3_SAVE_OK: return "OK";
        case PAL3_SAVE_ERR_ARGUMENT: return "BUSY";
        case PAL3_SAVE_ERR_OPEN: return "OPEN FAILED";
        case PAL3_SAVE_ERR_READ: return "READ FAILED";
        case PAL3_SAVE_ERR_WRITE: return "WRITE FAILED";
        case PAL3_SAVE_ERR_EMPTY: return "NO SAVE";
        case PAL3_SAVE_ERR_SCENE: return "SCENE MISSING";
        case PAL3_SAVE_ERR_POSITION: return "BAD POSITION";
        case PAL3_SAVE_ERR_GLOBALS: return "BAD GLOBALS";
        default: return "SAVE ERROR";
    }
}

pal3_save_result_t pal3_save_write(
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_sce_vm_t *vm,const pal3_audio_t *audio)
{
    pal3_save_result_t result;
    pal3_save_make_path(g_save_slot_path,-1,0,0);
    result=pal3_save_write_current(assets,game,vm,audio);
    g_save_slot_path[0]='\0';return result;
}

pal3_save_result_t pal3_save_read(
    pal3_asset_bundle_t *assets,pal3_game_t *game,
    pal3_sce_vm_t *vm,pal3_audio_t *audio)
{
    pal3_save_result_t result;
    (void)pal3_save_select_read(-1);
    result=pal3_save_read_current(assets,game,vm,audio);
    g_save_slot_path[0]='\0';return result;
}

int pal3_save_slot_exists(u8 slot)
{
    int file,exists;
    if(slot>=PAL3_UI_SAVE_SLOT_COUNT)return 0;
    if(!pal3_save_select_read(slot)) {
        g_save_slot_path[0]='\0';return 0;
    }
    file=bda_fs_fopen_raw(pal3_save_current_path(),"rb");
    g_save_slot_path[0]='\0';
    if(!bda_fs_file_is_valid(file))return 0;
    exists=bda_fs_seek_raw(file,0,BDA_SEEK_END)>0;
    (void)bda_fs_close_raw(file);return exists;
}

pal3_save_result_t pal3_save_write_slot(u8 slot,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_sce_vm_t *vm,const pal3_audio_t *audio)
{
    pal3_save_result_t result;
    if(slot>=PAL3_UI_SAVE_SLOT_COUNT)return PAL3_SAVE_ERR_ARGUMENT;
    pal3_save_make_path(g_save_slot_path,slot,0,0);
    result=pal3_save_write_current(assets,game,vm,audio);
    g_save_slot_path[0]='\0';
    /* The title's existing load entry continues to open the most recent
     * save; each numbered slot remains an independently recoverable file. */
    if(result==PAL3_SAVE_OK)result=pal3_save_write(assets,game,vm,audio);
    return result;
}

pal3_save_result_t pal3_save_read_slot(u8 slot,
    pal3_asset_bundle_t *assets,pal3_game_t *game,
    pal3_sce_vm_t *vm,pal3_audio_t *audio)
{
    pal3_save_result_t result;
    if(slot>=PAL3_UI_SAVE_SLOT_COUNT)return PAL3_SAVE_ERR_ARGUMENT;
    (void)pal3_save_select_read(slot);
    result=pal3_save_read_current(assets,game,vm,audio);
    g_save_slot_path[0]='\0';
    return result;
}

int pal3_save_slot_fingerprint(u8 slot,u32 *fingerprint)
{
    u8 headers[52];u32 crc=0xffffffffu,i,bit;int file,size,ok;
    if(slot>=PAL3_UI_SAVE_SLOT_COUNT || !fingerprint)return 0;
    if(!pal3_save_select_read(slot)) {
        g_save_slot_path[0]='\0';return 0;
    }
    file=bda_fs_fopen_raw(pal3_save_current_path(),"rb");
    g_save_slot_path[0]='\0';if(!bda_fs_file_is_valid(file))return 0;
    size=bda_fs_seek_raw(file,0,BDA_SEEK_END);
    ok=size>=(int)sizeof(pal3_save_file_disk_t) && bda_fs_seek_raw(file,0,BDA_SEEK_SET)==0 &&
       bda_fs_read_raw(file,headers,24u)==24 &&
       bda_fs_seek_raw(file,sizeof(pal3_save_slot_disk_t),BDA_SEEK_SET)==(int)sizeof(pal3_save_slot_disk_t) &&
       bda_fs_read_raw(file,headers+24,24u)==24;
    (void)bda_fs_close_raw(file);if(!ok)return 0;
    for(i=0u;i<4u;++i)headers[48u+i]=(u8)((u32)size>>(8u*i));
    for(i=0u;i<sizeof(headers);++i) {
        crc^=headers[i];for(bit=0u;bit<8u;++bit)crc=(crc>>1)^(0xedb88320u&(u32)-(s32)(crc&1u));
    }
    *fingerprint=~crc;return 1;
}
