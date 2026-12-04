#include "pal3_game_ui.h"
#include "pal3_memory.h"
#include "pal3_diagnostics.h"
#include "pal3_save.h"
#include "pal3_sword_menu.h"
#include "pal3_save_preview.h"
#include "pal3_ui_text.h"

typedef struct pal3_ui_sprite {u16 x,y,w,h;} pal3_ui_sprite_t;
typedef struct pal3_ui_item {u32 id;u16 group,x,y;const char *description;} pal3_ui_item_t;
typedef struct pal3_ui_skill {u32 id;const char *description;} pal3_ui_skill_t;
#include "pal3_game_ui_assets.inc"
#include "pal3_sword_flight_art.inc"
#include "pal3_ui_monsters.inc"

enum {UI_STATE,UI_EQUIP,UI_MAGIC,UI_PROP,UI_SWORD,UI_FORMATION,UI_BOOK,UI_SYSTEM};
enum {UI_TABS,UI_CONTENT,UI_DETAILS,UI_CATEGORY};
static const char *const ui_page_paths[]={
    "ui/game/page_state.p3i","ui/game/page_equip.p3i","ui/game/page_magic.p3i",
    "ui/game/page_prop.p3i","ui/game/page_sword.p3i","ui/game/page_battle_array.p3i",
    "ui/game/page_justicebook.p3i","ui/game/page_system.p3i"};
static const char *const ui_tab_names[]={"状态","装备","仙术","道具","魔剑","阵型","降妖谱","系统"};
static struct {
    pal3_image_asset_t common,page,portraits,preview,book,book_controls;
    u16 *backdrop;
    s16 page_id,preview_id;
    u8 ready,failed,pressed,music,sfx,sword_from_item,touch_latched,refresh_pending,clock_level,sword_flight;
    u8 slots[PAL3_UI_SAVE_SLOT_COUNT];
    u16 list[PAL3_INVENTORY_CAPACITY];
    u32 count,preview_item;
    u32 now,model_started,book_started;
    s16 book_id;
    u8 book_phase,pending_tab,thumb_first,capture_ready,thumb_ok[3];
    u16 book_next,captured[PAL3_SAVE_PREVIEW_WIDTH*PAL3_SAVE_PREVIEW_HEIGHT];
    pal3_save_preview_t thumbnails[3];
} ui;

static int inside(s32 x,s32 y,s32 left,s32 top,s32 w,s32 h)
{return x>=left && y>=top && x<left+w && y<top+h;}
static u32 number(char out[16],u32 value)
{
    char reverse[12];u32 n=0u,i;
    do {reverse[n++]=(char)('0'+value%10u);value/=10u;} while(value && n<11u);
    for(i=0;i<n;++i)out[i]=reverse[n-i-1u];out[n]='\0';return n;
}
enum {UI_INK=0x1948u,UI_SELECTED=0x2253u,UI_BOOK_INK=0x49a4u};
static void text(pal3_renderer_t *r,const char *s,s32 x,s32 y,u16 color)
{
    /* Opaque retail panels use ink; white labels over the scene need the
     * same one-pixel dark edge as the original artwork. */
    if(color==0x0841u)color=UI_INK;
    if(color==0x001fu)color=UI_SELECTED;
    if(color==0xffffu || color==0xffe0u)
        pal3_ui_text_draw(r,s,x+1,y+1,0x0823u,0u);
    pal3_ui_text_draw(r,s,x,y,color,0u);
}
static void centered(pal3_renderer_t *r,const char *s,s32 center,s32 y,s32 width,u16 color)
{
    s32 used=pal3_ui_text_width(s,0u);
    if(used<=width)text(r,s,center-used/2,y,color);
    else pal3_ui_text_fit(r,s,center-width/2,y,width,color,0u);
}
static void value_right(pal3_renderer_t *r,u32 value,s32 right,s32 y,u16 color,u8 small)
{
    char out[16];number(out,value);
    pal3_ui_text_draw(r,out,right-pal3_ui_text_width(out,small),y,color,small);
}
static void metric(pal3_renderer_t *r,const char *label,u32 value,s32 x,s32 y,u16 color)
{
    char out[40];u32 i=0,n=0;
    while(label && label[i] && n<23u)out[n++]=label[i++];
    number(out+n,value);text(r,out,x,y,color);
}
static void sprite(pal3_renderer_t *r,u32 index,s32 x,s32 y)
{
    const pal3_ui_sprite_t *s;
    if(index>=UI_SPRITE_COUNT || !ui.common.info)return;
    s=&ui_sprites[index];
    pal3_renderer_front_image(r,&ui.common,s->x,s->y,s->w,s->h,x,y,255u,0);
}
static void image(pal3_renderer_t *r,const pal3_image_asset_t *im,s32 x,s32 y)
{
    if(!im->info)return;
    pal3_renderer_front_image(r,im,0,0,im->info->width,im->info->height,x,y,255u,0);
}
static void outline(pal3_renderer_t *r,s32 x,s32 y,s32 w,s32 h,u16 color)
{pal3_renderer_front_outline(r,x,y,w,h,color);}
static u32 party_at(const pal3_game_t *game,u32 ordinal)
{
    u32 i,n=0;
    for(i=0;i<PAL3_PARTY_MEMBER_CAPACITY;++i)
        if(pal3_game_actor_in_team(game,game->party_members[i].actor_id)) {
            if(n++==ordinal)return i;
        }
    return PAL3_PARTY_MEMBER_CAPACITY;
}
static u8 party_move(const pal3_game_t *g,u8 current,int direction)
{
    u32 i;
    for(i=0;i<PAL3_PARTY_MEMBER_CAPACITY;++i) {
        current=(u8)((current+PAL3_PARTY_MEMBER_CAPACITY+direction)%PAL3_PARTY_MEMBER_CAPACITY);
        if(pal3_game_actor_in_team(g,g->party_members[current].actor_id))return current;
    }
    return PAL3_MENU_PARTY_NONE;
}
static const char *party_name(const pal3_asset_bundle_t *a,const pal3_game_t *g,u32 member)
{
    const pal3_combat_actor_disk_t *actor=member<PAL3_PARTY_MEMBER_CAPACITY
        ? pal3_asset_find_combat_actor(a,g->party_members[member].actor_id):0;
    return actor ? pal3_asset_combat_string(a,actor->name_offset) : "";
}

void pal3_game_ui_release(void)
{
    pal3_asset_unload_image(&ui.common);pal3_asset_unload_image(&ui.page);
    pal3_asset_unload_image(&ui.portraits);pal3_asset_unload_image(&ui.preview);
    pal3_asset_unload_image(&ui.book);
    pal3_asset_unload_image(&ui.book_controls);
    pal3_memory_free(ui.backdrop);
    bda_memset(&ui,0,sizeof(ui));ui.page_id=ui.preview_id=ui.book_id=-1;ui.thumb_first=255u;
}
int pal3_game_ui_has_backdrop(void){return ui.backdrop!=0;}
u32 pal3_game_ui_book_phase(void){return ui.book_phase;}
void pal3_game_ui_invalidate_backdrop(void)
{pal3_memory_free(ui.backdrop);ui.backdrop=0;ui.capture_ready=0u;}
int pal3_game_ui_save_preview(u8 slot,const pal3_game_t *game)
{
    int result=ui.capture_ready && pal3_save_preview_write(slot,ui.captured,game);
    ui.thumb_first=255u;ui.refresh_pending=1u;return result;
}
static int load_ui(const pal3_asset_bundle_t *a,u32 page)
{
    if(ui.failed)return -1;
    if(!ui.ready) {
        ui.page_id=ui.preview_id=ui.book_id=-1;ui.thumb_first=255u;
        if(pal3_asset_load_image(a,&ui.common,"ui/game/common.p3i") ||
           pal3_asset_load_image(a,&ui.portraits,"ui/game/portraits.p3i")) {
            pal3_game_ui_release();ui.failed=1u;pal3_log_text("GAME_UI=ART_LOAD_FAILED");return -1;
        }
        ui.ready=1u;
    }
    if(ui.page_id!=(s16)page) {
        pal3_asset_unload_image(&ui.page);
        if(pal3_asset_load_image(a,&ui.page,ui_page_paths[page])) {
            ui.failed=1u;return -1;
        }
        ui.page_id=(s16)page;
    }
    return 0;
}
static pal3_menu_command_t legacy(pal3_menu_t *m,pal3_game_t *g,
    const pal3_asset_bundle_t *a,const pal3_input_state_t *source,u32 keys)
{
    pal3_input_state_t in=*source;
    in.pointer_down=0u;in.pressed=keys;
    return pal3_menu_update(m,g,a,&in);
}
static void slots_refresh(void)
{u32 i;ui.thumb_first=255u;for(i=0;i<PAL3_UI_SAVE_SLOT_COUNT;++i)ui.slots[i]=(u8)pal3_save_slot_exists((u8)i);}
static void list_build(pal3_menu_t *m,const pal3_game_t *g,const pal3_asset_bundle_t *a);

static void select_tab(pal3_menu_t *m,pal3_game_t *g,const pal3_asset_bundle_t *a,
    const pal3_input_state_t *in,u8 tab)
{
    static const u8 selected[]={0,8,7,5,0,1,2,0};
    if(tab>=8u)return;
    if((tab==UI_SWORD && !g->sword_enabled) || (tab==UI_BOOK && !g->justice_book_enabled)) {
        pal3_menu_set_status(m,tab==UI_SWORD ? "STORY LOCKED" : "LOCKED");return;
    }
    if(m->ui_tab==UI_BOOK && tab!=UI_BOOK && ui.book.info) {
        ui.book_phase=4u;ui.book_started=ui.now;ui.pending_tab=tab;return;
    }
    m->ui_tab=tab;m->ui_index=m->ui_detail=0;m->ui_category=255u;
    m->ui_confirm=0u;m->ui_focus=UI_TABS;m->mode=PAL3_MENU_MODE_MAIN;
    m->selected=selected[tab];
    if(tab==UI_SWORD) {
        ui.sword_from_item=ui.sword_flight=0u;pal3_sword_menu_open(m,g,a);
    } else if(tab==UI_SYSTEM) {
        m->ui_system=0u;slots_refresh();pal3_menu_set_status(m,"");
    } else (void)legacy(m,g,a,in,PAL3_ACTION_CONFIRM);
    if(tab==UI_BOOK){ui.book_phase=1u;ui.book_started=ui.now;ui.pending_tab=255u;}
    if(tab==UI_EQUIP || tab==UI_PROP || tab==UI_MAGIC)list_build(m,g,a);
    pal3_log_u32("GAME_UI=TAB=",tab);
}

static int item_matches(const pal3_game_item_disk_t *item,u8 category)
{
    if(category==255u)return 1;
    if(!item)return 0;
    switch(category) {
        case 0:return item->item_type==1u;
        case 1:return item->item_type==2u;
        case 2:return item->item_type==3u && item->special_type!=3u;
        case 3:return item->item_type==4u || item->special_type==3u;
        case 4:return item->item_type==5u;
        case 5:return item->item_type==6u;
    }
    return 0;
}
static void list_build(pal3_menu_t *m,const pal3_game_t *g,const pal3_asset_bundle_t *a)
{
    u32 i,count=0u;
    if(m->ui_tab==UI_PROP)count=pal3_menu_item_candidate_count(g,a);
    else if(m->ui_tab==UI_EQUIP)count=pal3_menu_equipment_candidate_count(g,a,m->party_selected,m->formation_selected);
    else if(m->ui_tab==UI_MAGIC && m->party_selected<PAL3_PARTY_MEMBER_CAPACITY)
        count=g->party_members[m->party_selected].skill_count;
    ui.count=0u;
    for(i=0u;i<count && ui.count<PAL3_INVENTORY_CAPACITY;++i) {
    if(m->ui_tab==UI_PROP) {
            const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,pal3_menu_item_candidate_item_id(g,a,i));
            if(!item_matches(item,m->ui_category))continue;
        } else if(m->ui_tab==UI_MAGIC && m->ui_category!=255u) {
            const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,g->party_members[m->party_selected].skill_ids[i]);
            u32 elements=0,j;
            if(!s)continue;
            for(j=0;j<5u;++j)if(s->element_attributes[j])++elements;
            if(m->ui_category<5u && !(elements==1u && s->element_attributes[m->ui_category]))continue;
            if(m->ui_category==5u && elements<2u)continue;
            if(m->ui_category==6u && s->skill_type!=1u)continue;
            if(m->ui_category==7u && !s->can_trigger_combo)continue;
        }
        ui.list[ui.count++]=(u16)i;
    }
    if(m->ui_tab==UI_PROP) {
        u32 j;
        for(i=1u;i<ui.count;++i)for(j=i;j>0u;--j) {
            u32 ida=pal3_menu_item_candidate_item_id(g,a,ui.list[j-1]);
            u32 idb=pal3_menu_item_candidate_item_id(g,a,ui.list[j]);
            const pal3_game_item_disk_t *ia=pal3_asset_find_game_item(a,ida),*ib=pal3_asset_find_game_item(a,idb);
            s32 va=m->ui_sort==2u ? ia->price : ia->item_type;
            s32 vb=m->ui_sort==2u ? ib->price : ib->item_type;
            u16 temp;
            if(va<vb || (va==vb && ida<idb))break;
            temp=ui.list[j-1];ui.list[j-1]=ui.list[j];ui.list[j]=temp;
        }
    }
    if(m->ui_index>=ui.count)m->ui_index=ui.count ? (u16)(ui.count-1u) : 0u;
    if(ui.count)m->justice_selected=ui.list[m->ui_index];
}

static const char *status_text(const char *status)
{
    static const char *const from[]={"SELECT TARGET","ITEM USED","NO EFFECT","NOT USABLE HERE","NOT OWNED",
        "INVALID TARGET","SPECIAL ITEM","EQUIPPED","INVENTORY FULL","WRONG ACTOR","WRONG SLOT","SELECT ITEM",
        "SELECT POSITION","SELECT DESTINATION","STORY LOCKED","LOCKED","NO DRAGON STONE","ALREADY PURIFIED",
        "SELECT MATERIALS","INVALID MATERIAL","NOT ENOUGH ITEMS","SOUL LIMIT EXCEEDED","PURIFIED","READY",
        "OK","OPEN FAILED","READ FAILED","WRITE FAILED","EMPTY","SCENE FAILED","POSITION FAILED","GLOBALS FAILED",
        "EDGE AA ON","EDGE AA OFF","BILINEAR ON","BILINEAR OFF","CONFIG FAILED","UNAVAILABLE","INVALID"};
    static const char *const to[]={"请选择目标","使用成功","没有效果","此处无法使用","未持有",
        "目标无法使用","特殊道具","装备成功","道具已满","此队员无法装备","装备位置不符","请选择物品",
        "请选择阵位","请选择目标阵位","剧情尚未开启","尚未开启","龙精石数量不足","已净化",
        "请选择材料","材料无法使用","数量不足","魂力超出上限","净化成功","可以净化",
        "成功","无法打开存档","读取失败","储存失败","空存档","场景读取失败","位置恢复失败","进度恢复失败",
        "抗锯齿开启","抗锯齿关闭","双线性开启","双线性关闭","设置储存失败","暂不可用","无法执行"};
    u32 i;
    if(status) {
        static const char *const extra_from[]={"NO SAVE","BUSY","SCENE MISSING","BAD POSITION","BAD GLOBALS","SKILL USED","COMBAT ONLY","NOT ENOUGH SP/MP","STATUS BATTLE ONLY"};
        static const char *const extra_to[]={"空存档","暂不可储存","场景读取失败","位置恢复失败","进度恢复失败","仙术使用成功","仅限战斗使用","气神不足","状态仅在战斗生效"};
        for(i=0u;i<sizeof(extra_from)/sizeof(extra_from[0]);++i){const char *a=status,*b=extra_from[i];while(*a && *a==*b){++a;++b;}if(!*a && !*b)return extra_to[i];}
    }
    for(i=0u;i<sizeof(from)/sizeof(from[0]);++i) {
        const char *a=status,*b=from[i];while(*a && *a==*b){++a;++b;}
        if(!*a && !*b)return to[i];
    }
    /* New messages may already be Chinese; internal English diagnostics are
     * kept in the log instead of being exposed as product interface labels. */
    return status && ((u8)status[0]>=128u || !status[0]) ? status : "请选择";
}

static pal3_menu_command_t confirm_update(pal3_menu_t *m,u32 keys,int touch,s32 x,s32 y)
{
    u8 kind=m->ui_confirm;
    if(keys&PAL3_ACTION_CANCEL){m->ui_confirm=0;return PAL3_MENU_COMMAND_NONE;}
    if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT))m->ui_yes^=1u;
    if(touch && inside(x,y,156,151,54,18)){m->ui_yes=1;keys|=PAL3_ACTION_CONFIRM;}
    if(touch && inside(x,y,270,151,54,18)){m->ui_yes=0;keys|=PAL3_ACTION_CONFIRM;}
    if(keys&PAL3_ACTION_CONFIRM) {
        m->ui_confirm=0;
        if(m->ui_yes) {
            ui.refresh_pending=1u;
            return kind==1u ? PAL3_MENU_COMMAND_SAVE : kind==2u ? PAL3_MENU_COMMAND_LOAD : PAL3_MENU_COMMAND_EXIT;
        }
    }
    return PAL3_MENU_COMMAND_NONE;
}

static void clock_setting(pal3_menu_t *m,pal3_config_t *config,u8 level)
{
    if(level>=PAL3_CPU_CLOCK_LEVELS || level==config->cpu_clock_level)return;
    u8 previous=config->cpu_clock_level;
    config->cpu_clock_level=level;
    if(pal3_config_save(config)!=PAL3_CONFIG_OK) {
        config->cpu_clock_level=previous;
        pal3_menu_set_status(m,"CONFIG FAILED");
    } else {
        pal3_menu_set_status(m,"重开程序后生效");
        pal3_log_u32("CONFIG_CPU_NEXT_MHZ=",pal3_config_cpu_mhz(config));
    }
    ui.clock_level=config->cpu_clock_level;
}

pal3_menu_command_t pal3_game_ui_update(pal3_menu_t *m,pal3_game_t *g,
    const pal3_asset_bundle_t *a,const pal3_input_state_t *in,
    pal3_config_t *config,pal3_audio_t *audio)
{
    u32 keys;int touch;u16 x,y;
    pal3_menu_command_t command=PAL3_MENU_COMMAND_NONE;
    if(!m || !m->open){pal3_game_ui_release();return command;}
    if(m->mode==PAL3_MENU_MODE_CHEST)return pal3_menu_update(m,g,a,in);
    if(!m->ui_active) {
        m->ui_active=1u;m->ui_tab=UI_STATE;m->ui_focus=UI_TABS;
        m->ui_category=255u;m->ui_index=m->ui_detail=0u;
        if(m->mode!=PAL3_MENU_MODE_CUTSCENE && m->mode!=PAL3_MENU_MODE_GAME_OVER && m->mode!=PAL3_MENU_MODE_TITLE_LOAD)
            select_tab(m,g,a,in,UI_STATE);
        if(m->mode==PAL3_MENU_MODE_GAME_OVER || m->mode==PAL3_MENU_MODE_TITLE_LOAD) {
            m->ui_tab=UI_SYSTEM;m->ui_focus=UI_CONTENT;m->ui_system=1u;slots_refresh();
        }
        pal3_log_text("GAME_UI=OPEN");
    }
    ui.now=pal3_platform_time_ms();keys=in->pressed;x=in->raw_x;y=in->raw_y;
    if(ui.refresh_pending){slots_refresh();ui.refresh_pending=0u;}
    touch=in->accepting && in->pointer_down && !ui.touch_latched;
    if(!in->pointer_down)ui.touch_latched=0u;
    if(touch)ui.touch_latched=1u;
    ui.pressed=(u8)((in->held&PAL3_ACTION_CONFIRM)!=0u || in->pointer_down);
    ui.music=config->music_volume;ui.sfx=config->sfx_volume;
    ui.clock_level=config->cpu_clock_level;
    if(m->mode==PAL3_MENU_MODE_TITLE_LOAD &&
       ((keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)) || (touch && inside(x,y,458,246,22,26)))) {
        if(m->ui_confirm)m->ui_confirm=0u;
        else pal3_menu_close(m);
        return command;
    }
    if(m->ui_tab==UI_BOOK && ui.book_phase) {
        if(ui.now-ui.book_started>=3333u) {
            u8 phase=ui.book_phase;ui.book_phase=0u;
            if(phase==4u) {
                u8 tab=ui.pending_tab;
                pal3_asset_unload_image(&ui.book);ui.book_id=-1;
                pal3_asset_unload_image(&ui.preview);ui.preview_item=0u;
                if(tab==8u){pal3_menu_close(m);return command;}
                m->ui_tab=UI_STATE;select_tab(m,g,a,in,tab);return command;
            }
            if(phase==2u || phase==3u)m->justice_selected=ui.book_next;
            if(ui.pending_tab==8u){ui.book_phase=4u;ui.book_started=ui.now;return command;}
        } else {
            if(keys&PAL3_ACTION_MENU)ui.pending_tab=8u;
            return command;
        }
    }
    if(m->ui_confirm)return confirm_update(m,keys,touch,x,y);
    if(m->mode==PAL3_MENU_MODE_CUTSCENE) {
        if(keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)){pal3_menu_close(m);return command;}
        if(keys&(PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT))m->selected^=1u;
        if(touch && inside(x,y,147,96,186,28)){m->selected=0;keys|=PAL3_ACTION_CONFIRM;}
        if(touch && inside(x,y,147,128,186,28)){m->selected=1;keys|=PAL3_ACTION_CONFIRM;}
        if(keys&PAL3_ACTION_CONFIRM) {
            if(m->selected){m->ui_confirm=3u;m->ui_yes=0;}
            else pal3_menu_close(m);
        }
        return command;
    }
    if(m->mode==PAL3_MENU_MODE_GAME_OVER &&
       ((keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)) || (touch && y>=246u))) {
        m->ui_confirm=3u;m->ui_yes=0u;return command;
    }
    if(keys&PAL3_ACTION_MENU){
        if(m->ui_tab==UI_BOOK && ui.book.info){ui.book_phase=4u;ui.book_started=ui.now;ui.pending_tab=8u;}
        else pal3_menu_close(m);return command;
    }
    if(touch && y>=246u) {
        if(m->mode==PAL3_MENU_MODE_TITLE_LOAD)return command;
        if(x>=458u){
            if(m->ui_tab==UI_BOOK && ui.book.info){ui.book_phase=4u;ui.book_started=ui.now;ui.pending_tab=8u;}
            else pal3_menu_close(m);return command;
        }
        select_tab(m,g,a,in,(u8)(x/57u));m->ui_focus=UI_CONTENT;return command;
    }
    if(m->ui_focus==UI_TABS) {
        if(keys&PAL3_ACTION_CANCEL){
            if(m->ui_tab==UI_BOOK && ui.book.info){ui.book_phase=4u;ui.book_started=ui.now;ui.pending_tab=8u;}
            else pal3_menu_close(m);return command;
        }
        if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT)) {
            int dir=(keys&PAL3_ACTION_LEFT) ? -1 : 1;
            u8 tab=m->ui_tab;u32 count;
            for(count=0u;count<8u;++count) {
                tab=(u8)((tab+8+dir)%8);
                if(tab==UI_SWORD && !g->sword_enabled)continue;
                if(tab==UI_BOOK && !g->justice_book_enabled)continue;
                break;
            }
            select_tab(m,g,a,in,tab);
        }
        if(keys&(PAL3_ACTION_CONFIRM|PAL3_ACTION_UP|PAL3_ACTION_DOWN))m->ui_focus=UI_CONTENT;
        if(!touch)return command;
        m->ui_focus=UI_CONTENT;
    }
    if(m->ui_focus==UI_DETAILS) {
        if(m->ui_tab==UI_FORMATION) {
            static const u8 bits[]={PAL3_COMBAT_AI_CONTROL,PAL3_COMBAT_AI_FULL_POWER,PAL3_COMBAT_AI_ATTACK,PAL3_COMBAT_AI_MAGIC,PAL3_COMBAT_AI_TECHNIQUE,PAL3_COMBAT_AI_ITEM};
            if(keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_LEFT))m->ui_focus=UI_CONTENT;
            if(keys&PAL3_ACTION_UP)m->ui_system=(u8)((m->ui_system+5u)%6u);
            if(keys&PAL3_ACTION_DOWN)m->ui_system=(u8)((m->ui_system+1u)%6u);
            if((keys&PAL3_ACTION_CONFIRM) && m->party_selected<5u)
                g->party_members[m->party_selected].ai_settings^=bits[m->ui_system];
            return command;
        }
        if(keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_LEFT))m->ui_focus=UI_CONTENT;
        if((keys&PAL3_ACTION_UP) && m->ui_detail)m->ui_detail--;
        if((keys&PAL3_ACTION_DOWN) && m->ui_detail<90u)m->ui_detail++;
        return command;
    }
    if(m->ui_focus==UI_CATEGORY) {
        s32 category=m->ui_category==255u ? -1:m->ui_category;
        s32 count=m->ui_tab==UI_MAGIC ? 8:6;
        if(keys&PAL3_ACTION_LEFT)--category;
        if(keys&PAL3_ACTION_RIGHT)++category;
        if(category<-1)category=count-1;
        if(category>=count)category=-1;
        m->ui_category=(u8)(category<0 ? 255:category);m->ui_index=0;
        if(keys&(PAL3_ACTION_CONFIRM|PAL3_ACTION_DOWN))m->ui_focus=UI_CONTENT;
        if(keys&PAL3_ACTION_CANCEL)m->ui_focus=UI_TABS;
        if(!touch)return command;
    }
    if(m->ui_tab==UI_STATE) {
        if(keys&PAL3_ACTION_CANCEL){m->ui_focus=UI_TABS;return command;}
        if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_UP))m->party_selected=party_move(g,m->party_selected,-1);
        if(keys&(PAL3_ACTION_RIGHT|PAL3_ACTION_DOWN|PAL3_ACTION_CONFIRM))m->party_selected=party_move(g,m->party_selected,1);
        if(touch && x<384u) {
            u32 ordinal=x/96u,first=0u,i;
            for(i=0u;i<5u;++i)if(party_at(g,i)==m->party_selected && i>=4u)first=i-3u;
            i=party_at(g,first+ordinal);if(i<5u)m->party_selected=(u8)i;
        }
    } else if(m->ui_tab==UI_SYSTEM) {
        if(m->mode==PAL3_MENU_MODE_TITLE_LOAD) {
            if(keys&PAL3_ACTION_UP){m->ui_system=1u;keys|=PAL3_ACTION_LEFT;}
            if(keys&PAL3_ACTION_DOWN){m->ui_system=1u;keys|=PAL3_ACTION_RIGHT;}
            keys&=~(PAL3_ACTION_UP|PAL3_ACTION_DOWN);
        }
        if(keys&PAL3_ACTION_CANCEL){m->ui_focus=UI_TABS;return command;}
        if(m->mode==PAL3_MENU_MODE_GAME_OVER) {
            if(keys&PAL3_ACTION_DOWN)m->ui_system=m->ui_system==1u ? 6u:m->ui_system==6u ? 7u:1u;
            if(keys&PAL3_ACTION_UP)m->ui_system=m->ui_system==1u ? 7u:m->ui_system==7u ? 6u:1u;
        } else {
            if(keys&PAL3_ACTION_UP)m->ui_system=(u8)((m->ui_system+7u)%8u);
            if(keys&PAL3_ACTION_DOWN)m->ui_system=(u8)((m->ui_system+1u)%8u);
        }
        if(touch) {
            if(inside(x,y,4,16,72,20) && m->mode!=PAL3_MENU_MODE_GAME_OVER && m->mode!=PAL3_MENU_MODE_TITLE_LOAD){m->ui_system=0u;keys|=PAL3_ACTION_CONFIRM;}
            else if(inside(x,y,4,50,72,20)){m->ui_system=1u;keys|=PAL3_ACTION_CONFIRM;}
            else if(inside(x,y,16,175,40,40)){m->ui_system=6u;keys|=PAL3_ACTION_CONFIRM;}
            else if(inside(x,y,395,49,24,155))m->ui_system=2u;
            else if(inside(x,y,443,49,24,155))m->ui_system=3u;
            else if(inside(x,y,386,204,94,18)){m->ui_system=4u;keys|=PAL3_ACTION_CONFIRM;}
            else if(inside(x,y,386,224,94,18)){m->ui_system=5u;keys|=PAL3_ACTION_CONFIRM;}
            else if(inside(x,y,150,208,204,19)) {
                u32 level=(x-150u)/70u;
                if(level<PAL3_CPU_CLOCK_LEVELS && (x-150u)%70u<64u) {
                    m->ui_system=7u;clock_setting(m,config,(u8)level);
                }
            }
            else if(inside(x,y,92,22,278,150)) {
                m->ui_slot=(u8)(m->ui_first_slot+(y-22u)/50u);
                if(m->mode==PAL3_MENU_MODE_TITLE_LOAD)m->ui_system=1u;
            }
            else if(inside(x,y,170,184,30,24) && m->ui_first_slot)m->ui_first_slot--;
            else if(inside(x,y,270,184,30,24) && m->ui_first_slot<17u)m->ui_first_slot++;
        }
        if(m->ui_system<2u && (keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT))) {
            m->ui_slot=(u8)((m->ui_slot+20u+((keys&PAL3_ACTION_LEFT)?19u:1u))%20u);
            if(m->ui_slot<m->ui_first_slot)m->ui_first_slot=m->ui_slot;
            if(m->ui_slot>=m->ui_first_slot+3u)m->ui_first_slot=m->ui_slot-2u;
        }
        if(m->ui_system==2u || m->ui_system==3u) {
            u8 *volume=m->ui_system==2u ? &config->music_volume : &config->sfx_volume;
            int changed=0;
            if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT)) {
                s32 next=*volume+((keys&PAL3_ACTION_LEFT)?-10:10);
                *volume=(u8)(next<0 ? 0 : next>100 ? 100 : next);changed=1;
            }
            if(touch && inside(x,y,m->ui_system==2u ? 395:443,49,24,155)) {
                s32 position=(s32)y-56;*volume=(u8)(position<0 ? 100:position>139 ? 0:100-position*100/139);changed=1;
            }
            if(changed){pal3_audio_set_volumes(audio,config->music_volume,config->sfx_volume);(void)pal3_config_save(config);}
        }
        if(m->ui_system==7u && (keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT|PAL3_ACTION_CONFIRM))) {
            u8 next=(u8)((config->cpu_clock_level+((keys&PAL3_ACTION_LEFT)?2u:1u))%PAL3_CPU_CLOCK_LEVELS);
            clock_setting(m,config,next);
        }
        if(keys&PAL3_ACTION_CONFIRM) {
            if(m->ui_system<2u){
                if(m->mode==PAL3_MENU_MODE_TITLE_LOAD && !ui.slots[m->ui_slot])pal3_menu_set_status(m,"NO SAVE");
                else {m->ui_confirm=(u8)(m->ui_system+1u);m->ui_yes=1u;}
            }
            else if(m->ui_system==4u)return PAL3_MENU_COMMAND_EDGE_AA;
            else if(m->ui_system==5u)return PAL3_MENU_COMMAND_BILINEAR;
            else if(m->ui_system==6u){m->ui_confirm=3u;m->ui_yes=0u;}
        }
    } else if(m->ui_tab==UI_SWORD) {
        const pal3_sword_menu_view_t *v=pal3_sword_menu_view();
        pal3_input_state_t reference=*in;
        /* Retail Enable_SwordSkill (138) enables the flight button;
         * it is saved separately from the purification-page unlock. */
        if(!v->stage && g->sword_skill_enabled && !ui.sword_from_item) {
            if((touch && inside(x,y,372,20,68,44)) ||
               (ui.sword_flight && (keys&PAL3_ACTION_CONFIRM)))
                return PAL3_MENU_COMMAND_WORLD_MAP;
            if(ui.sword_flight) {
                if(keys&(PAL3_ACTION_CANCEL|PAL3_ACTION_LEFT|PAL3_ACTION_DOWN))ui.sword_flight=0u;
                return command;
            }
            if((keys&PAL3_ACTION_RIGHT) && v->region%2u) {
                ui.sword_flight=1u;return command;
            }
        }
        if((keys&PAL3_ACTION_CANCEL) && !v->stage && !ui.sword_from_item){m->ui_focus=UI_TABS;return command;}
        reference.pointer_down=0u;
        if(touch) {
            reference.pointer_down=1u;m->touch_latched=0u;
            if(!v->stage && inside(x,y,132,60,52,150)) {
                u32 region=(y-60u)/28u*2u+(x>=158u);
                reference.pointer_x=(u16)(region%2u ? 200u:60u);reference.pointer_y=(u16)(48u+region/2u*26u);
            } else if(v->stage==1u && inside(x,y,190,63,160,145)) {
                reference.pointer_x=100u;reference.pointer_y=(u16)(48u+(y-63u)/20u*20u);
            } else if(y>=217u) {
                reference.pointer_y=212u;reference.pointer_x=x<190u ? 30u : x<240u ? 110u : x<290u ? 190u : 270u;
            } else reference.pointer_down=0u;
        }
        command=pal3_menu_update(m,g,a,&reference);
        if(m->mode==PAL3_MENU_MODE_ITEMS){m->ui_tab=UI_PROP;m->ui_focus=UI_CONTENT;}
    } else if(m->ui_tab==UI_FORMATION || m->ui_tab==UI_BOOK) {
        pal3_input_state_t ref=*in;
        u16 book_before=m->justice_selected;
        if(m->ui_tab==UI_BOOK && ((keys&PAL3_ACTION_CONFIRM) ||
           (touch && inside(x,y,294,103,139,113)))) {
            m->ui_focus=UI_DETAILS;return command;
        }
        if(m->ui_tab==UI_FORMATION && (keys&PAL3_ACTION_UP) && !m->formation_selected && m->formation_first==PAL3_MENU_FORMATION_NONE) {
            m->ui_focus=UI_DETAILS;m->ui_system=0u;return command;
        }
        if((keys&PAL3_ACTION_CANCEL) && (m->ui_tab==UI_BOOK || m->formation_first==PAL3_MENU_FORMATION_NONE)) {m->ui_focus=UI_TABS;return command;}
        ref.pointer_down=0u;
        if(touch && m->ui_tab==UI_BOOK) {
            if(inside(x,y,103,207,24,24))ref.pressed=PAL3_ACTION_LEFT;
            if(inside(x,y,447,207,24,24))ref.pressed=PAL3_ACTION_RIGHT;
        }
        if(touch && m->ui_tab==UI_FORMATION) {
            static const s16 px[]={202,292,278,132,118,202},py[]={22,74,156,156,74,96};
            u32 j;
            for(j=0u;j<6u;++j)if(inside(x,y,px[j],py[j],48,45)) {
                m->formation_selected=(u8)j;ref.pressed=PAL3_ACTION_CONFIRM;
            }
            if(x>=364u && m->party_selected<5u && y>=80u && y<220u) {
                u32 ai=(y-80u)/22u;
                static const u8 bits[]={PAL3_COMBAT_AI_CONTROL,PAL3_COMBAT_AI_FULL_POWER,PAL3_COMBAT_AI_ATTACK,PAL3_COMBAT_AI_MAGIC,PAL3_COMBAT_AI_TECHNIQUE,PAL3_COMBAT_AI_ITEM};
                if(ai<6u)g->party_members[m->party_selected].ai_settings^=bits[ai];
            }
        }
        command=pal3_menu_update(m,g,a,&ref);
        if(m->ui_tab==UI_BOOK && book_before!=m->justice_selected) {
            ui.book_next=m->justice_selected;m->justice_selected=book_before;m->ui_detail=0u;
            ui.book_phase=(ref.pressed&(PAL3_ACTION_LEFT|PAL3_ACTION_UP)) ? 2u:3u;
            ui.book_started=ui.now;ui.pending_tab=255u;
        }
    } else {
        int target=(m->ui_tab==UI_PROP && m->formation_first!=PAL3_MENU_ITEM_BROWSE) ||
            (m->ui_tab==UI_MAGIC && m->formation_first!=PAL3_MENU_SKILL_BROWSE);
        u32 first;
        if(target) {
            pal3_input_state_t ref=*in;ref.pointer_down=0;
            if(touch && inside(x,y,141,83,188,130)) {
                u32 index=(y-83u)/26u;
                if(index<5u && pal3_game_actor_in_team(g,g->party_members[index].actor_id)) {
                    m->formation_selected=(u8)index;ref.pressed=PAL3_ACTION_CONFIRM;
                }
            }
            return pal3_menu_update(m,g,a,&ref);
        }
        if(keys&PAL3_ACTION_CANCEL) {
            if(m->ui_tab==UI_EQUIP && m->formation_first!=PAL3_MENU_EQUIPMENT_BROWSE)
                m->formation_first=PAL3_MENU_EQUIPMENT_BROWSE;
            else m->ui_focus=UI_TABS;
            return command;
        }
        if(touch && y<54u) {
            u32 j;
            for(j=0;j<5u;++j)if(inside(x,y,12+(s32)j*64,2,44,45) && pal3_game_actor_in_team(g,g->party_members[j].actor_id)) {
                m->party_selected=(u8)j;m->ui_index=0;m->ui_detail=0;
                if(m->ui_tab==UI_EQUIP)m->formation_first=PAL3_MENU_EQUIPMENT_BROWSE;
            }
            if(m->ui_tab==UI_PROP && x>=126u && y>=42u) {m->ui_sort=(u8)((x-126u)/62u%3u);m->ui_index=0;}
        }
        if(touch && x>=356u && y>=58u) {
            m->ui_focus=UI_DETAILS;
            if(y>214u && m->ui_detail<90u)m->ui_detail++;
            return command;
        }
        if(m->ui_tab==UI_EQUIP && m->formation_first==PAL3_MENU_EQUIPMENT_BROWSE) {
            if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT))m->party_selected=party_move(g,m->party_selected,(keys&PAL3_ACTION_LEFT)?-1:1);
            if(keys&PAL3_ACTION_UP)m->formation_selected=(u8)((m->formation_selected+5u)%6u);
            if(keys&PAL3_ACTION_DOWN)m->formation_selected=(u8)((m->formation_selected+1u)%6u);
            if(touch && x<120u && y>=63u && y<231u)m->formation_selected=(u8)((y-63u)/28u);
            if(keys&PAL3_ACTION_CONFIRM){m->formation_first=0;m->ui_index=0;return command;}
        } else if(keys&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT)) {
            if(m->ui_tab==UI_MAGIC && (keys&PAL3_ACTION_LEFT))m->party_selected=party_move(g,m->party_selected,-1);
            else if(m->ui_tab==UI_MAGIC)m->party_selected=party_move(g,m->party_selected,1);
            else if(m->ui_tab==UI_EQUIP) {
                if(keys&PAL3_ACTION_RIGHT)m->ui_focus=UI_DETAILS;
                else m->formation_first=PAL3_MENU_EQUIPMENT_BROWSE;
                return command;
            } else {
                s32 next=m->ui_category==255u ? -1 : m->ui_category;
                next+= (keys&PAL3_ACTION_LEFT)?-1:1;
                m->ui_category=(u8)(next<0 || next>=6 ? 255u:next);m->ui_index=0u;
            }
        }
        if(touch && x<120u && y>=60u && m->ui_tab!=UI_EQUIP) {
            u8 cat=m->ui_tab==UI_MAGIC ? (u8)(((y-60u)/39u)*2u+(x>=60u)) : (u8)((y-60u)/28u);
            u32 max=m->ui_tab==UI_MAGIC ? 8u:6u;
            if(cat<max){m->ui_category=m->ui_category==cat ? 255u:cat;m->ui_index=0;}
        }
        list_build(m,g,a);first=m->ui_index>=7u ? m->ui_index-6u : 0u;
        if(!(m->ui_tab==UI_EQUIP && m->formation_first==PAL3_MENU_EQUIPMENT_BROWSE)) {
            if((keys&PAL3_ACTION_UP) && !m->ui_index && m->ui_tab!=UI_EQUIP) {m->ui_focus=UI_CATEGORY;return command;}
            if(ui.count && (keys&PAL3_ACTION_UP))m->ui_index=(u16)((m->ui_index+ui.count-1u)%ui.count);
            if(ui.count && (keys&PAL3_ACTION_DOWN))m->ui_index=(u16)((m->ui_index+1u)%ui.count);
        }
        if(touch && inside(x,y,127,62,224,161)) {
            u32 index=first+(y-62u)/23u;
            if(index<ui.count) {
                if(m->ui_index==index)keys|=PAL3_ACTION_CONFIRM;
                m->ui_index=(u16)index;
                if(m->ui_tab==UI_EQUIP)m->formation_first=0u;
            }
        }
        list_build(m,g,a);
        if(ui.count && (keys&PAL3_ACTION_CONFIRM) && !(m->ui_tab==UI_EQUIP && m->formation_first==PAL3_MENU_EQUIPMENT_BROWSE)) {
            command=legacy(m,g,a,in,PAL3_ACTION_CONFIRM);
            if(m->mode==PAL3_MENU_MODE_SWORD){m->ui_tab=UI_SWORD;ui.sword_from_item=1u;}
            else list_build(m,g,a);
        }
    }
    if(m->mode==PAL3_MENU_MODE_MAIN && m->ui_tab!=UI_SYSTEM){m->ui_focus=UI_TABS;}
    return command;
}

/* Drawing is below the controller so all visual selection uses the exact
 * same filtered indexes and source rectangles as keyboard/touch handling. */
static const pal3_ui_item_t *item_view(u32 id)
{
    u32 lo=0,hi=sizeof(ui_items)/sizeof(ui_items[0]);
    while(lo<hi){u32 mid=(lo+hi)/2u;if(ui_items[mid].id<id)lo=mid+1u;else hi=mid;}
    return lo<sizeof(ui_items)/sizeof(ui_items[0]) && ui_items[lo].id==id ? &ui_items[lo]:0;
}
const char *pal3_game_ui_item_description(u32 id)
{const pal3_ui_item_t *item=item_view(id);return item ? item->description:"";}
static const char *skill_description(u32 id)
{
    u32 i;for(i=0u;i<sizeof(ui_skills)/sizeof(ui_skills[0]);++i)
        if(ui_skills[i].id==id)return ui_skills[i].description;
    return "";
}
static void preview_item(pal3_renderer_t *r,const pal3_asset_bundle_t *a,u32 id,s32 x,s32 y)
{
    if(!id)return;
    if(ui.preview_item!=id || ui.preview_id!=0) {
        char path[48]="ui/models/i_";u32 n=12u;
        n+=number(path+n,id);path[n++]='.';path[n++]='p';path[n++]='3';path[n++]='i';path[n]='\0';
        pal3_asset_unload_image(&ui.preview);ui.preview_item=0u;
        if(pal3_asset_load_image(a,&ui.preview,path)==PAL3_ASSET_OK) {
            ui.preview_item=id;ui.preview_id=0;ui.model_started=ui.now;
        } else pal3_log_u32("UI_MODEL=MISSING_ITEM=",id);
    }
    if(ui.preview.info)(void)pal3_renderer_front_model(r,&ui.preview,x+24,y+24,48u,
        ((ui.now-ui.model_started)%6000u)*65536u/6000u,0u,0);
}

static void paragraph(pal3_renderer_t *r,const char *source,s32 x,s32 y,s32 width,u32 lines,u32 skip,u16 color)
{
    u32 line=0,shown=0;
    while(source && *source && shown<lines) {
        char out[128];u32 count=0; s32 used=0;
        while(*source && *source!='\n' && count+5u<sizeof(out)) {
            const char *next=source;u32 cp=pal3_ui_text_next(&next);
            u32 length=(u32)(next-source);
            s32 cell=pal3_ui_text_advance(cp,1u);u32 k;
            if(used+cell>width)break;
            for(k=0;k<length && *source;++k)out[count++]=*source++;
            used+=cell;
        }
        out[count]='\0';if(*source=='\n')++source;
        if(line++>=skip){
            if(color==0x0841u)color=UI_INK;
            pal3_ui_text_draw(r,out,x,y+(s32)shown*11,color,1u);++shown;
        }
        if(!count && *source && *source!='\n')++source;
    }
}

static void bars(pal3_renderer_t *r,const pal3_game_t *g,const pal3_asset_bundle_t *a,u32 member,s32 x,s32 y)
{
    static const char *const labels[]={"精","气","神"};
    static const u32 sprites[]={UI_BAR_J,UI_BAR_Q,UI_BAR_S};
    const pal3_party_member_state_t *p=&g->party_members[member];u32 i;
    for(i=0u;i<3u;++i) {
        char out[32];u32 n; s32 current=(&p->current_hp)[i];
        s32 max=pal3_game_party_attribute_effective(g,a,(u8)member,(u8)i);
        u32 width=current>0 && max>0 ? (u32)current*60u/(u32)max:0u;
        pal3_ui_text_draw(r,labels[i],x+3,y+(s32)i*27,0xffffu,1u);
        n=number(out,(u32)(current<0 ? 0:current));out[n++]='/';number(out+n,(u32)(max<0 ? 0:max));
        pal3_ui_text_draw(r,out,x+78-pal3_ui_text_width(out,1u),y+(s32)i*27,0xffffu,1u);
        if(width>60u)width=60u;
        {
            const pal3_ui_sprite_t *s=&ui_sprites[sprites[i]];
            pal3_renderer_front_image(r,&ui.common,s->x,s->y,width,s->h,x+15,y+(s32)i*27+12,255u,0);
        }
    }
}

static void draw_state(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    u32 i,first=0,selected=m->party_selected;
    for(i=0;i<5u;++i)if(party_at(g,i)==selected && i>=4u)first=i-3u;
    for(i=0u;i<4u;++i) {
        u32 member=party_at(g,first+i);s32 x=(s32)i*96;
        if(member>=5u)continue;
        pal3_renderer_front_image(r,&ui.portraits,member*60u,0u,58u,132u,x+18,14,255u,0);
        centered(r,party_name(a,g,member),x+48,3,80,member==selected ? UI_SELECTED:UI_INK);
        bars(r,g,a,member,x+4,159);
        if(member==selected && m->ui_focus!=UI_TABS)outline(r,x+1,1,93,239,0xffe0u);
    }
    if(selected<5u) {
        static const char *const names[]={"武","防","速","运","水","火","风","雷","土"};
        const pal3_party_member_state_t *p=&g->party_members[selected];
        centered(r,party_name(a,g,selected),438,20,64,UI_INK);
        text(r,"等级",405,42,UI_INK);value_right(r,p->level,470,42,UI_INK,0u);
        text(r,"经验",405,59,UI_INK);value_right(r,p->experience,470,75,UI_INK,0u);
        for(i=0u;i<9u;++i) {
            s32 y=99+(s32)i*15;
            text(r,names[i],405,y,UI_INK);
            value_right(r,(u32)pal3_game_party_attribute_effective(g,a,(u8)selected,(u8)(i+3u)),470,y,UI_INK,0u);
        }
    }
}

static void draw_heads(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    /* Retail communal head 1 is Longkui, head 2 is Xuejian. State/formation
     * portraits use the party order instead; do not interchange identities. */
    static const u8 head_index[]={0,2,1,3,4};
    u32 i;
    for(i=0u;i<5u;++i) {
        if(!pal3_game_actor_in_team(g,g->party_members[i].actor_id))continue;
        sprite(r,UI_HEAD00+head_index[i]*3u+(g->party_members[i].current_hp<=0 ? 2u:i==m->party_selected ? 1u:0u),12+(s32)i*64,1);
        pal3_ui_text_fit(r,party_name(a,g,i),45+(s32)i*64,10,30,UI_INK,0u);
        if(i==m->party_selected)outline(r,10+(s32)i*64,0,61,41,0xffe0u);
    }
    sprite(r,UI_TIME_MONEY,371,3);
    value_right(r,g->money,448,6,0xffffu,1u);
    if(m->ui_tab!=UI_PROP)text(r,ui_tab_names[m->ui_tab],132,44,0x0841u);
}

static u32 current_item(const pal3_menu_t *m,const pal3_game_t *g,const pal3_asset_bundle_t *a,u32 ordinal)
{
    return m->ui_tab==UI_PROP ? pal3_menu_item_candidate_item_id(g,a,ordinal)
        : pal3_menu_equipment_candidate_item_id(g,a,m->party_selected,m->formation_selected,ordinal);
}

static void draw_item_info(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m,u32 id)
{
    const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,id);
    const pal3_ui_item_t *details=item_view(id);
    if(!item){centered(r,id ? "无物品":"卸下装备",418,71,102,0xffffu);return;}
    centered(r,pal3_asset_combat_string(a,item->name_offset),418,68,100,0xffffu);
    preview_item(r,a,id,389,92);
    paragraph(r,details ? details->description:"",366,164,103,4,m->ui_detail,UI_INK);
    pal3_ui_text_draw(r,"数",365,224,UI_INK,1u);
    value_right(r,pal3_game_inventory_count(g,id),400,224,UI_INK,1u);
    pal3_ui_text_draw(r,"价",407,224,UI_INK,1u);
    value_right(r,(u32)(item->price<0?0:item->price),469,224,UI_INK,1u);
}

static void draw_list(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    u32 first=m->ui_index>=7u ? m->ui_index-6u:0u,index;
    if(!ui.count){text(r,m->ui_tab==UI_MAGIC ? "未习得此类仙术":"无物品",149,126,0x0841u);return;}
    for(index=first;index<ui.count && index<first+7u;++index) {
        u32 ordinal=ui.list[index];s32 y=62+(s32)(index-first)*23;
        u16 color=index==m->ui_index ? 0xffe0u:0xffffu;
        const char *name="";u32 amount=0;
        sprite(r,UI_LIST_GRID,128,y);
        if(m->ui_tab==UI_MAGIC) {
            u32 id=g->party_members[m->party_selected].skill_ids[ordinal];
            const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,id);
            name=s ? pal3_asset_combat_string(a,s->name_offset):"";
            amount=g->party_members[m->party_selected].skill_levels[ordinal];
        } else {
            u32 id=current_item(m,g,a,ordinal);
            const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,id);
            name=item ? pal3_asset_combat_string(a,item->name_offset):"卸下装备";
            amount=pal3_game_inventory_count(g,id);
        }
        pal3_ui_text_fit(r,name,139,y+7,159,color,0u);
        value_right(r,amount,338,y+7,color,0u);
        if(m->ui_tab==UI_MAGIC)pal3_ui_text_draw(r,"Lv",305,y+7,color,0u);
        if(index==m->ui_index)outline(r,129,y+1,220,21,0xffe0u);
    }
    if(ui.count>7u) {
        sprite(r,UI_PGUP0,319,224);sprite(r,UI_PGDW0,338,224);
        metric(r,"",m->ui_index+1u,133,228,0x0841u);metric(r,"/",ui.count,160,228,0x0841u);
    }
}

static void draw_targets(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    u32 i;
    text(r,"请选择目标",148,64,0x0841u);
    for(i=0;i<5u;++i) {
        char out[32];u32 n;const pal3_party_member_state_t *p=&g->party_members[i];
        if(!pal3_game_actor_in_team(g,p->actor_id))continue;
        text(r,party_name(a,g,i),151,83+(s32)i*26,m->formation_selected==i ? 0xffe0u:0x0841u);
        n=number(out,(u32)p->current_hp);out[n++]='/';number(out+n,(u32)pal3_game_party_attribute_effective(g,a,(u8)i,0u));
        text(r,out,225,85+(s32)i*26,0x0841u);
        if(m->formation_selected==i)outline(r,142,79+(s32)i*26,188,24,0xffe0u);
    }
}

static void draw_inventory_page(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    static const char *const equip_names[]={"武器","衣服","头部","足部","饰品一","饰品二"};
    static const u16 equip_icons[]={UI_EQUIP_WEAPON0,UI_EQUIP_CLOTH0,UI_EQUIP_HAT0,UI_EQUIP_SHOES0,UI_EQUIP_ADORN0,UI_EQUIP_ADORN0};
    static const char *const categories[]={"恢复","攻击","仙宝","剧情","矿石","古董"};
    static const u16 category_icons[]={UI_PROP_RESUME0,UI_PROP_ATTACK0,UI_PROP_TREASURE0,UI_PROP_SPECIAL0,UI_PROP_SMELT0,UI_PROP_ANCIENT0};
    static const u16 magic_icons[]={UI_MAGIC_SHUI0,UI_MAGIC_HUO0,UI_MAGIC_FENG0,UI_MAGIC_LEI0,UI_MAGIC_TU0,UI_MAGIC_SUANG0,UI_MAGIC_SKILL0,UI_MAGIC_COMBO0};
    static const char *const magic_names[]={"水","火","风","雷","土","双系","特技","合击"};
    u32 i;
    draw_heads(r,a,g,m);
    if(m->ui_tab==UI_EQUIP) {
        for(i=0;i<6u;++i) {
            s32 y=63+(s32)i*28;u32 active=m->formation_selected==i;
            sprite(r,equip_icons[i]+(active ? 1u:0u),7,y);
            text(r,equip_names[i],36,y+8,active ? UI_SELECTED:UI_INK);
            if(active)outline(r,4,y,110,26,0xffe0u);
        }
    } else if(m->ui_tab==UI_PROP) {
        static const u16 sorting[]={UI_SORTFUNC0,UI_SORTUSE0,UI_SORTPRICE0};
        for(i=0;i<3u;++i)sprite(r,sorting[i]+(m->ui_sort==i ? 1u:0u),126+(s32)i*62,42);
        text(r,m->ui_category==255u ? "全部":"道具",7,44,0x0841u);
        for(i=0;i<6u;++i) {
            s32 y=63+(s32)i*28;
            sprite(r,category_icons[i]+(m->ui_category==i ? 1u:0u),7,y);
            text(r,categories[i],36,y+8,UI_INK);
        }
    } else {
        text(r,m->ui_category==255u ? "全部":"仙术",7,44,0x0841u);
        for(i=0;i<8u;++i) {
            s32 x=8+(s32)(i%2u)*56,y=63+(s32)(i/2u)*39;
            sprite(r,magic_icons[i]+(m->ui_category==i ? 1u:0u),x,y);
            text(r,magic_names[i],x+22,y+8,UI_INK);
        }
    }
    if(m->ui_focus==UI_CATEGORY)outline(r,2,42,116,195,0xffe0u);
    if((m->ui_tab==UI_PROP && m->formation_first!=PAL3_MENU_ITEM_BROWSE) ||
       (m->ui_tab==UI_MAGIC && m->formation_first!=PAL3_MENU_SKILL_BROWSE)) {
        draw_targets(r,a,g,m);return;
    }
    draw_list(r,a,g,m);
    if(ui.count) {
        if(m->ui_tab!=UI_MAGIC) {
            u32 id=current_item(m,g,a,m->justice_selected);
            if(m->ui_tab==UI_EQUIP && m->formation_first==PAL3_MENU_EQUIPMENT_BROWSE && m->party_selected<5u)
                id=g->party_members[m->party_selected].equipment_item_ids[m->formation_selected];
            draw_item_info(r,a,g,m,id);
        }
        else if(m->party_selected<5u) {
            const pal3_party_member_state_t *member=&g->party_members[m->party_selected];
            u32 id=member->skill_ids[m->justice_selected];
            const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,id);
            if(s) {
                centered(r,pal3_asset_combat_string(a,s->name_offset),418,68,100,0xffffu);
                text(r,"等级",370,96,0xffffu);value_right(r,member->skill_levels[m->justice_selected],462,96,0xffffu,0u);
                text(r,"神耗",370,115,0xffffu);value_right(r,(u32)(s->mp_consume_value<0 ? 0:s->mp_consume_value),462,115,0xffffu,0u);
                text(r,"气耗",370,134,0xffffu);value_right(r,(u32)(s->sp_consume_value<0 ? 0:s->sp_consume_value),462,134,0xffffu,0u);
                paragraph(r,skill_description(id),366,164,103,4,m->ui_detail,UI_INK);
            }
        }
    }
}

static void draw_formation(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    static const s16 px[]={202,292,278,132,118,202},py[]={22,74,156,156,74,96};
    static const char *const elements[]={"水","火","风","雷","土","中"};
    u32 slot;
    text(r,"队列",12,12,0x0841u);
    for(slot=0;slot<6u;++slot) {
        u32 member=0;int found=0;
        for(member=0;member<5u;++member)if(pal3_game_actor_in_team(g,g->party_members[member].actor_id) && g->party_members[member].formation_slot==slot){found=1;break;}
        if(found)sprite(r,UI_FORMATION00+member*3u+(m->formation_selected==slot ? 1u:0u),px[slot]+9,py[slot]);
        else sprite(r,UI_NOBODY,px[slot]+9,py[slot]);
        text(r,elements[slot],px[slot]+16,py[slot]+30,0xffffu);
        if(m->formation_selected==slot)outline(r,px[slot],py[slot]-2,46,46,0xffe0u);
        if(m->formation_first==slot)outline(r,px[slot]-2,py[slot]-4,50,50,0x07ffu);
    }
    if(m->party_selected<5u) {
        const pal3_party_member_state_t *p=&g->party_members[m->party_selected];
        static const u8 bits[]={PAL3_COMBAT_AI_CONTROL,PAL3_COMBAT_AI_FULL_POWER,PAL3_COMBAT_AI_ATTACK,PAL3_COMBAT_AI_MAGIC,PAL3_COMBAT_AI_TECHNIQUE,PAL3_COMBAT_AI_ITEM};
        centered(r,party_name(a,g,m->party_selected),418,18,100,0xffffu);
        for(slot=0u;slot<6u;++slot) {
            sprite(r,UI_AI00+slot*2u+((p->ai_settings&bits[slot])?1u:0u),372,80+(s32)slot*22);
            if(m->ui_focus==UI_DETAILS && slot==m->ui_system)outline(r,369,78+(s32)slot*22,45,18,0xffe0u);
        }
    }
}

static void draw_system(pal3_renderer_t *r,const pal3_menu_t *m,u8 aa,u8 bilinear)
{
    u32 i;
    if(ui.thumb_first!=m->ui_first_slot) {
        ui.thumb_first=m->ui_first_slot;
        for(i=0u;i<3u;++i)ui.thumb_ok[i]=(u8)pal3_save_preview_read((u8)(m->ui_first_slot+i),&ui.thumbnails[i]);
    }
    if(m->mode!=PAL3_MENU_MODE_TITLE_LOAD)sprite(r,UI_SAVE0+(m->ui_system==0u ? 1u:0u),4,16);
    sprite(r,UI_LOAD0+(m->ui_system==1u ? 1u:0u),4,50);
    sprite(r,UI_EXITGAME0+(m->ui_system==6u ? 1u:0u),18,175);
    for(i=m->ui_first_slot;i<20u && i<m->ui_first_slot+3u;++i) {
        s32 y=22+(s32)(i-m->ui_first_slot)*50;
        sprite(r,UI_SAVE_NOTE0+(m->ui_slot==i ? 2u:0u),92,y);
        metric(r,"进度 ",i+1u,115,y+8,0xffffu);
        if(ui.thumb_ok[i-m->ui_first_slot]) {
            const pal3_save_preview_t *p=&ui.thumbnails[i-m->ui_first_slot];u32 py,px;
            for(py=0u;py<PAL3_SAVE_PREVIEW_HEIGHT;++py)for(px=0u;px<PAL3_SAVE_PREVIEW_WIDTH;++px)
                r->pixels[(y+7+(s32)py)*PAL3_LOGICAL_WIDTH+315u+px]=p->pixels[py*PAL3_SAVE_PREVIEW_WIDTH+px];
            metric(r,"等级 ",p->level,184,y+8,0xffffu);
            metric(r,"金钱 ",p->money,115,y+25,0xffffu);
        } else centered(r,ui.slots[i] ? "已储存":"空",270,y+16,70,0xffffu);
        if(i==m->ui_slot)outline(r,93,y,276,42,0xffe0u);
    }
    sprite(r,UI_PGUP0,174,185);sprite(r,UI_PGDW0,278,185);
    metric(r,"",m->ui_slot+1u,205,187,0xffffu);text(r,"/20",224,187,0xffffu);
    centered(r,"音乐",405,30,36,0xffffu);centered(r,"音效",453,30,36,0xffffu);
    for(i=0u;i<2u;++i) {
        u32 value=i ? ui.sfx:ui.music;s32 x=402+(s32)i*48;
        sprite(r,i ? UI_SFX_SLIDER:UI_MUSIC_SLIDER,x,56);
        sprite(r,UI_SLIDER_THUMB,x-3,49+(s32)((100u-value)*139u/100u));
        char out[16];number(out,value);centered(r,out,x+4,192,30,0xffffu);
    }
    text(r,"轻量抗锯齿",389,207,0xffffu);text(r,aa ? "开":"关",457,207,0xffffu);
    text(r,"双线性",389,227,0xffffu);text(r,bilinear ? "开":"关",457,227,0xffffu);
    text(r,"CPU超频",102,212,0xffffu);
    for(i=0u;i<PAL3_CPU_CLOCK_LEVELS;++i) {
        static const char *const labels[]={"关闭","384MHz","408MHz"};
        s32 x=150+(s32)i*70;
        outline(r,x,208,64,19,ui.clock_level==i ? 0xffe0u:0x7befu);
        centered(r,labels[i],x+32,212,60,ui.clock_level==i ? 0xffe0u:0xffffu);
    }
    if(!m->status[0])pal3_ui_text_draw(r,"退出程序重开后生效",150,229,0xffffu,1u);
    if(m->ui_focus==UI_CONTENT && m->ui_system==7u)outline(r,98,205,269,23,0xffe0u);
    if(m->ui_focus==UI_CONTENT && m->ui_system>=2u && m->ui_system<=5u) {
        if(m->ui_system<4u)outline(r,m->ui_system==2u ? 395:443,51,24,145,0xffe0u);
        else outline(r,384,m->ui_system==4u ? 204:224,94,18,0xffe0u);
    }
}

static void draw_sword(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    const pal3_sword_menu_view_t *v=pal3_sword_menu_view();pal3_sword_state_t current=pal3_sword_current(g);u32 i;
    static const char *const names[]={"水阴","水阳","火阴","火阳","雷阴","雷阳","风阴","风阳","土阴","土阳"};
    centered(r,"魔剑",63,9,90,0xffffu);preview_item(r,a,PAL3_SWORD_ITEM_ID,35,32);
    text(r,"攻击",16,98,0xffffu);value_right(r,current.attack,111,98,0xffffu,0u);
    text(r,"同步率",16,116,0xffffu);value_right(r,current.sync_rate,111,116,0xffffu,0u);
    sprite(r,pal3_game_inventory_count(g,PAL3_SWORD_STONE_ID) ? UI_STONE:UI_NO_STONE,28,145);
    text(r,"龙精石",16,201,0xffffu);value_right(r,pal3_game_inventory_count(g,PAL3_SWORD_STONE_ID),111,201,0xffffu,0u);
    for(i=0u;i<10u;++i) {
        u32 source=UI_SWORD_SHUI_LUNAR0+i*3u;
        sprite(r,source+(v->region==i ? 1u:0u),132+(s32)(i%2u)*26,60+(s32)(i/2u)*28);
        if(current.purified_mask&(1u<<i))outline(r,132+(s32)(i%2u)*26,60+(s32)(i/2u)*28,20,24,0x07e0u);
    }
    centered(r,names[v->region],271,40,145,0xffffu);
    if(v->stage==1u) {
        u32 first=v->selected>=7u ? v->selected-6u:0;
        for(i=first;i<v->count && i<first+7u;++i) {
            s32 y=63+(s32)(i-first)*20;const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,v->offers[i].item_id);
            if(item)paragraph(r,pal3_asset_combat_string(a,item->name_offset),192,y,122,1,0,i==v->selected ? 0xffe0u:0xffffu);
            metric(r,"x",v->offers[i].count,320,y+2,0xffffu);
        }
    } else {
        text(r,(current.purified_mask&(1u<<v->region)) ? "已净化":"待净化",203,83,0xffffu);
        metric(r,"武 ",v->stage==2u ? v->preview.state.attack:current.attack,204,113,0xffffu);
        metric(r,"同步 ",v->stage==2u ? v->preview.state.sync_rate:current.sync_rate,204,135,0xffffu);
        if(v->stage==2u)metric(r,"魂力 ",v->preview.soul_used,204,162,0xffffu);
        paragraph(r,v->stage==2u ? "确认净化将消耗龙精石和所选材料。":"选择阴阳区域，再选择净化材料。",372,79,96,12,0,0xffffu);
    }
    text(r,"返回",153,224,0xffffu);
    if(v->stage==1u){text(r,"-",213,224,0xffffu);text(r,"+",263,224,0xffffu);text(r,"预览",310,224,0xffffu);}
    else text(r,"确定",310,224,0xffffu);
    if(!v->stage && g->sword_skill_enabled && !ui.sword_from_item) {
        const pal3_image_asset_t *flight=&sword_flight_art[ui.sword_flight ? 1u:0u];
        image(r,flight,372,20);
        if(ui.sword_flight)outline(r,371,19,70,46,0xffe0u);
    }
}

static void draw_book(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_menu_t *m)
{
    static const char *const clips[]={"ui/models/book_close.p3i","ui/models/book_pgup.p3i","ui/models/book_pgdw.p3i"};
    const pal3_combat_actor_disk_t *actor=m->justice_selected<a->combat.actor_count ? &a->combat.actors[m->justice_selected]:0;
    u32 clip=ui.book_phase==2u ? 1u:ui.book_phase==3u ? 2u:0u;
    u32 elapsed=ui.now-ui.book_started,frame=50u*256u,i;
    (void)g;text(r,"降妖谱",10,13,0xffffu);
    if(ui.book_id!=(s16)clip) {
        pal3_asset_unload_image(&ui.book);ui.book_id=-1;
        if(!pal3_asset_load_image(a,&ui.book,clips[clip]))ui.book_id=(s16)clip;
        else pal3_log_text("UI_MODEL=MISSING_BOOK");
    }
    if(ui.book_phase) {
        if(elapsed>3333u)elapsed=3333u;
        frame=elapsed*50u*256u/3333u;
        if(ui.book_phase==4u)frame=50u*256u-frame;
    }
    if(ui.book.info)(void)pal3_renderer_front_model(r,&ui.book,280,122,338u,0u,frame,1);
    if(ui.book_phase)return;
    if(!ui.book_controls.info && pal3_asset_load_image(a,&ui.book_controls,"ui/models/book_controls.p3i"))
        pal3_log_text("UI_MODEL=MISSING_BOOK_CONTROLS");
    if(ui.book_controls.info) {
        pal3_renderer_front_image(r,&ui.book_controls,0,0,24,24,103,207,255,0);
        pal3_renderer_front_image(r,&ui.book_controls,72,0,24,24,447,207,255,0);
    }
    if(!actor){text(r,"无记录",190,106,0x0841u);return;}
    centered(r,pal3_asset_combat_string(a,actor->name_offset),196,23,140,UI_BOOK_INK);
    if(ui.preview_item!=actor->actor_id || ui.preview_id!=1) {
        char path[48]="ui/models/m_";u32 n=12u;
        n+=number(path+n,actor->actor_id);path[n++]='.';path[n++]='p';path[n++]='3';path[n++]='i';path[n]='\0';
        pal3_asset_unload_image(&ui.preview);ui.preview_item=0u;
        if(!pal3_asset_load_image(a,&ui.preview,path)) {
            ui.preview_item=actor->actor_id;ui.preview_id=1;ui.model_started=ui.now;
        } else pal3_log_u32("UI_MODEL=MISSING_MONSTER=",actor->actor_id);
    }
    if(ui.preview.info) {
        const pal3_pack_section_t *is=pal3_pack_find_section(&ui.preview.pack,PAL3_SECTION_ACTOR_INFO);
        const pal3_pack_section_t *ts=pal3_pack_find_section(&ui.preview.pack,PAL3_SECTION_ACTOR_TIMING);
        const pal3_actor_info_t *info=is ? (const void *)(ui.preview.pack.data+is->offset):0;
        u32 duration=ts ? *(const u32 *)(ui.preview.pack.data+ts->offset):0;
        u32 time=ui.now-ui.model_started,pose=0u;
        if(info && duration)pose=(time%duration)*info->frame_count*256u/duration;
        (void)pal3_renderer_front_model(r,&ui.preview,196,94,94u,(time%6000u)*65536u/6000u,pose,0);
    }
    for(i=0u;i<sizeof(ui_monster_texts)/sizeof(ui_monster_texts[0]);++i)
        if(ui_monster_texts[i].id==actor->actor_id) {
            paragraph(r,ui_monster_texts[i].description,296,105,133,10,m->ui_detail,UI_BOOK_INK);break;
        }
    for(i=0u;i<4u;++i) {
        const pal3_combat_skill_disk_t *skill=pal3_asset_find_combat_skill(a,actor->skill_ids[i]);
        if(skill)pal3_ui_text_fit(r,pal3_asset_combat_string(a,skill->name_offset),345,48+(s32)i*12,85,UI_BOOK_INK,1u);
    }
    metric(r,"等级 ",(u32)actor->level,140,148,UI_BOOK_INK);
    value_right(r,(u32)actor->hp,193,177,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->mp,193,192,UI_BOOK_INK,1u);
    for(i=0u;i<5u;++i)value_right(r,(u32)actor->element_attributes[i],157+(s32)i*29,211,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->attack,336,30,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->defense,336,44,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->speed,336,58,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->luck,336,72,UI_BOOK_INK,1u);
    value_right(r,(u32)actor->experience,336,86,UI_BOOK_INK,1u);
}

static void draw_dialog(pal3_renderer_t *r,const pal3_menu_t *m)
{
    const char *question=m->ui_confirm==1u ? "确认储存进度？" : m->ui_confirm==2u ? "确认读取进度？":"确认离开游戏？";
    sprite(r,UI_DIALOG,115,74);centered(r,question,240,105,210,0xffffu);
    sprite(r,UI_YES0+(m->ui_yes ? 1u:0u),156,151);
    sprite(r,UI_NO0+(m->ui_yes ? 0u:1u),270,151);
}

int pal3_game_ui_draw(pal3_renderer_t *r,const pal3_asset_bundle_t *a,
    const pal3_game_t *g,const pal3_menu_t *m,u8 aa,u8 bilinear)
{
    static const u16 tabs[]={UI_TAB_STATE0,UI_TAB_EQUIP0,UI_TAB_MAGIC0,UI_TAB_PROP0,
        UI_TAB_SWORD0,UI_TAB_BATTLE_ARRAY0,UI_TAB_JUSTICEBOOK0,UI_TAB_SYSTEM0};
    u32 i,page;
    if(!m || !m->open || m->mode==PAL3_MENU_MODE_CHEST)return 0;
    page=m->ui_tab;
    if(m->mode==PAL3_MENU_MODE_CUTSCENE || m->mode==PAL3_MENU_MODE_GAME_OVER || m->mode==PAL3_MENU_MODE_TITLE_LOAD)page=UI_SYSTEM;
    if(load_ui(a,page)!=0) {
        pal3_renderer_error(r,"UI RESOURCE ERROR","ui/game",0);return 1;
    }
    if(!ui.backdrop) {
        pal3_save_preview_capture(ui.captured,r->pixels);ui.capture_ready=1u;
        ui.backdrop=pal3_memory_alloc(PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT*2u);
        if(ui.backdrop)for(i=0u;i<PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT;++i)
            ui.backdrop[i]=(u16)((r->pixels[i]>>1)&0x7befu);
    }
    if(ui.backdrop)bda_memcpy(r->pixels,ui.backdrop,PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT*2u);
    else bda_memset(r->pixels,0,PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT*2u);
    r->ui_reference=0u;
    if(m->mode==PAL3_MENU_MODE_CUTSCENE) {
        if(m->ui_confirm)draw_dialog(r,m);
        else {
            sprite(r,UI_DIALOG,115,74);centered(r,"继续游戏",240,104,180,m->selected==0u ? 0xffe0u:0xffffu);
            centered(r,"离开游戏",240,136,180,m->selected==1u ? 0xffe0u:0xffffu);
        }
        return 1;
    }
    image(r,&ui.page,0,0);
    if(page==UI_STATE)draw_state(r,a,g,m);
    else if(page==UI_EQUIP || page==UI_PROP || page==UI_MAGIC)draw_inventory_page(r,a,g,m);
    else if(page==UI_FORMATION)draw_formation(r,a,g,m);
    else if(page==UI_SYSTEM)draw_system(r,m,aa,bilinear);
    else if(page==UI_SWORD)draw_sword(r,a,g,m);
    else if(page==UI_BOOK)draw_book(r,a,g,m);
    for(i=0u;i<8u && m->mode!=PAL3_MENU_MODE_TITLE_LOAD;++i) {
        u32 state=m->ui_tab==i ? (ui.pressed ? 2u:1u):0u;
        u32 id=tabs[i]+state;
        if(i==UI_SWORD && !g->sword_enabled)id=UI_NOSWORD;
        if(i==UI_BOOK && !g->justice_book_enabled)id=UI_NOJUSTICEBOOK;
        sprite(r,id,(s32)i*57+3,248);
        if(m->ui_tab==i && m->ui_focus==UI_TABS)outline(r,(s32)i*57+2,247,53,24,0xffe0u);
    }
    sprite(r,UI_EXIT0,459,246);
    if(m->status[0])pal3_ui_text_fit(r,status_text(m->status),130,237,225,0xffe0u,1u);
    if(m->ui_focus==UI_DETAILS && page!=UI_FORMATION) {
        if(page==UI_BOOK)outline(r,294,103,139,113,0xffe0u);
        else outline(r,364,162,108,51,0xffe0u);
    }
    if(m->ui_confirm)draw_dialog(r,m);
    return 1;
}
