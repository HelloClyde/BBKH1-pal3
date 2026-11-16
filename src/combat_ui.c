#include "pal3_combat_ui.h"
#include "pal3_diagnostics.h"
#include "pal3_memory.h"
#include "pal3_combo.h"

typedef struct pal3_battle_sprite {u16 x,y,w,h;s16 ox,oy;u8 sheet;} pal3_battle_sprite_t;
typedef struct pal3_battle_description {u32 id;const char *text;} pal3_battle_description_t;
typedef struct pal3_battle_head {u32 id;u16 sprite;} pal3_battle_head_t;
#include "pal3_combat_ui_assets.inc"

static struct {
    pal3_image_asset_t sheets[6];
    pal3_font_asset_t font;
    const pal3_asset_bundle_t *assets;
    u8 ready,failed;
} battle_ui;

static const u16 faces[5]={BUI_STATE_JINGTIAN,BUI_STATE_XUEJIAN,BUI_STATE_LONGKUI,BUI_STATE_ZIXUAN,BUI_STATE_CHANGQING};
static const u16 names[5]={BUI_STATE_JINGTIANNAME,BUI_STATE_XUEJIANNAME,BUI_STATE_LONGKUINAME,BUI_STATE_ZIXUANNAME,BUI_STATE_CHANGQINGNAME};
static const u16 command_sprites[9][4]={
    {BUI_CONTROL_ATTACK0,BUI_CONTROL_ATTACK1,BUI_CONTROL_ATTACK2,BUI_CONTROL_ATTACK3},
    {BUI_CONTROL_MAGIC0,BUI_CONTROL_MAGIC1,BUI_CONTROL_MAGIC2,BUI_CONTROL_MAGIC3},
    {BUI_CONTROL_SKILL0,BUI_CONTROL_SKILL1,BUI_CONTROL_SKILL2,BUI_CONTROL_SKILL3},
    {BUI_CONTROL_ITEM0,BUI_CONTROL_ITEM1,BUI_CONTROL_ITEM2,BUI_CONTROL_ITEM3},
    {BUI_CONTROL_DEFENCE0,BUI_CONTROL_DEFENCE1,BUI_CONTROL_DEFENCE2,BUI_CONTROL_DEFENCE3},
    {BUI_CONTROL_FLEE0,BUI_CONTROL_FLEE1,BUI_CONTROL_FLEE2,BUI_CONTROL_FLEE3},
    {BUI_CONTROL_LINEUP0,BUI_CONTROL_LINEUP1,BUI_CONTROL_LINEUP2,BUI_CONTROL_LINEUP3},
    {BUI_CONTROL_PROTECT0,BUI_CONTROL_PROTECT1,BUI_CONTROL_PROTECT2,BUI_CONTROL_PROTECT3},
    {BUI_CONTROL_AI0,BUI_CONTROL_AI1,BUI_CONTROL_AI2,BUI_CONTROL_AI3}
};
static const u16 magic_tabs[6][2]={
    {BUI_CONTROL_MAGICLIST_WIND0,BUI_CONTROL_MAGICLIST_WIND1},
    {BUI_CONTROL_MAGICLIST_THUNDER0,BUI_CONTROL_MAGICLIST_THUNDER1},
    {BUI_CONTROL_MAGICLIST_WATER0,BUI_CONTROL_MAGICLIST_WATER1},
    {BUI_CONTROL_MAGICLIST_FIRE0,BUI_CONTROL_MAGICLIST_FIRE1},
    {BUI_CONTROL_MAGICLIST_EARTH0,BUI_CONTROL_MAGICLIST_EARTH1},
    {BUI_CONTROL_MAGICLIST_DOUBLE0,BUI_CONTROL_MAGICLIST_DOUBLE1}
};
static u32 actor_index(u32 id)
{return id==101u?0u:id==104u?1u:id==106u?2u:id==107u?3u:4u;}
static s32 hud_scale(s32 n){return (n*272+300)/600;}
static u32 number(char *out,u32 value)
{char buf[12];u32 n=0,i;do{buf[n++]=(char)('0'+value%10u);value/=10u;}while(value);for(i=0;i<n;++i)out[i]=buf[n-i-1];out[n]=0;return n;}
static s32 width(const char *s)
{s32 n=0;while(s && *s){u8 c=(u8)*s++;if(c<128u)n+=6;else {n+=10;if((c&0xe0u)==0xc0u && *s)++s;else if((c&0xf0u)==0xe0u){if(*s)++s;if(*s)++s;}}}return n;}
static void text(pal3_renderer_t *r,const char *s,s32 x,s32 y,u16 color)
{pal3_renderer_front_text(r,&battle_ui.font,s,x,y,color);}
static u32 digits(pal3_renderer_t *r,u32 v,s32 x,s32 y,u16 color,u32 style,u32 pitch);
static void value(pal3_renderer_t *r,u32 v,s32 x,s32 y,u16 color)
{(void)digits(r,v,x,y,color,1u,6u);}
static void ratio(pal3_renderer_t *r,s32 v,s32 max,s32 x,s32 y)
{u32 pitch=v>=10000 || max>=10000?3u:4u;x+=(s32)digits(r,v>0?(u32)v:0u,x,y,0xffffu,0u,pitch);text(r,"/",x,y-1,0xffffu);(void)digits(r,max>0?(u32)max:0u,x+4,y,0xffffu,0u,pitch);}

void pal3_combat_ui_release(void)
{u32 i;for(i=0;i<6u;++i)pal3_asset_unload_image(&battle_ui.sheets[i]);pal3_asset_unload_font(&battle_ui.font);bda_memset(&battle_ui,0,sizeof(battle_ui));}
static int sheet(u32 group)
{
    char path[]="ui/battle/sheet0.p3i";
    if(battle_ui.sheets[group].info)return 1;
    path[15]=(char)('0'+group);
    if(pal3_asset_load_image(battle_ui.assets,&battle_ui.sheets[group],path)){
        battle_ui.failed=1u;pal3_log_text("BATTLE_UI=ART_LOAD_FAILED");return 0;
    }
    return 1;
}
static u32 digits(pal3_renderer_t *r,u32 v,s32 x,s32 y,u16 color,u32 style,u32 pitch)
{
    char out[16];u32 n=number(out,v),i,base=style==0u?BUI_DIGIT_SMALL0:style==1u?BUI_DIGIT_NORMAL0:BUI_DIGIT_FLOAT0;
    for(i=0;i<n;++i){const pal3_battle_sprite_t *s=&battle_sprites[base+(u32)(out[i]-'0')];u32 row,col;
        const pal3_image_asset_t *im=&battle_ui.sheets[s->sheet];if(!sheet(s->sheet))break;
        for(row=0;row<s->h;++row)for(col=0;col<s->w;++col){s32 px=x+(s32)(i*pitch+col),py=y+(s32)row;u32 pos=(s->y+row)*im->info->width+s->x+col;
            u32 alpha=im->alpha[pos],src=im->pixels[pos],dst,red,green,blue;
            if(!alpha || px<0 || py<0 || px>=PAL3_LOGICAL_WIDTH || py>=PAL3_LOGICAL_HEIGHT)continue;
            dst=r->pixels[py*PAL3_LOGICAL_WIDTH+px];
            red=(((src>>11)*(color>>11)/31u)*alpha+(dst>>11)*(255u-alpha)+127u)/255u;
            green=(((((src>>5)&63u)*((color>>5)&63u)/63u))*alpha+((dst>>5)&63u)*(255u-alpha)+127u)/255u;
            blue=(((src&31u)*(color&31u)/31u)*alpha+(dst&31u)*(255u-alpha)+127u)/255u;
            r->pixels[py*PAL3_LOGICAL_WIDTH+px]=(u16)((red<<11)|(green<<5)|blue);
        }
    }
    return n*pitch;
}
static void sprite(pal3_renderer_t *r,u32 id,s32 x,s32 y,s32 widget_height,u8 alpha)
{
    const pal3_battle_sprite_t *s;
    if(id>=BUI_SPRITE_COUNT || battle_ui.failed)return;
    s=&battle_sprites[id];if(!sheet(s->sheet))return;
    y+=(s->sheet<2u || s->sheet==3u ? hud_scale(widget_height):PAL3_BATTLE_SCALE(widget_height))+s->oy;
    pal3_renderer_front_image(r,&battle_ui.sheets[s->sheet],s->x,s->y,s->w,s->h,x+s->ox,y,alpha,0);
}
static void clipped(pal3_renderer_t *r,u32 id,s32 x,s32 y,s32 height,s32 current,s32 maximum,int vertical)
{
    const pal3_battle_sprite_t *s=&battle_sprites[id];u32 w=s->w,h=s->h,sy=s->y;
    if(!sheet(s->sheet) || maximum<=0 || current<=0)return;
    if(current>maximum)current=maximum;
    if(vertical){h=(u32)((long long)h*current/maximum);sy+=s->h-h;}
    else w=(u32)((long long)w*current/maximum);
    y+=(s->sheet<2u || s->sheet==3u?hud_scale(height):PAL3_BATTLE_SCALE(height))+s->oy;
    if(vertical)y+=s->h-h;
    if(w && h)pal3_renderer_front_image(r,&battle_ui.sheets[s->sheet],s->x,sy,w,h,x+s->ox,y,255u,0);
}
static const char *actor_name(const pal3_asset_bundle_t *a,u32 id)
{const pal3_combat_actor_disk_t *actor=pal3_asset_find_combat_actor(a,id);return actor?pal3_asset_combat_string(a,actor->name_offset):"";}
static void centered(pal3_renderer_t *r,const char *s,s32 x,s32 y,s32 w,u16 color)
{text(r,s,x+(w-width(s))/2,y,color);}

static const u16 battle_status[31]={
        0,0,0,0,0,
        BUI_STATE_SPECSTATE_ATTACKINC,BUI_STATE_SPECSTATE_ATTACKDEC,BUI_STATE_SPECSTATE_DEFENCEINC,BUI_STATE_SPECSTATE_DEFENCEDEC,
        BUI_STATE_SPECSTATE_LUCKINC,BUI_STATE_SPECSTATE_LUCKDEC,BUI_STATE_SPECSTATE_SPEEDINC,BUI_STATE_SPECSTATE_SPEEDDEC,
        BUI_STATE_SPECSTATE_STABLE,BUI_STATE_SPECSTATE_BLANK,BUI_STATE_SPECSTATE_FORBID,BUI_STATE_SPECSTATE_SLEEP,
        BUI_STATE_SPECSTATE_CHAOS,BUI_STATE_SPECSTATE_MAD,BUI_STATE_SPECSTATE_MIRROR,BUI_STATE_SPECSTATE_WALL,
        BUI_STATE_SPECSTATE_BOUND,BUI_STATE_SPECSTATE_HERMIT,0,0,BUI_STATE_SPECSTATE_IMMUNITY,
        BUI_STATE_SPECSTATE_IMMUNITY,BUI_STATE_SPECSTATE_IMMUNITY,BUI_STATE_SPECSTATE_IMMUNITY,0,0};
static void hud(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g)
{
    const pal3_combat_t *c=&g->combat;u32 i,j;const s32 top=223;
    for(i=0;i<c->ally_count;++i){
        const pal3_combatant_t *p=&c->allies[i];u32 role=actor_index(p->actor_id);s32 x;
        s32 mp_y=top+hud_scale(82),hp_y=top+hud_scale(28),sp_y=top+hud_scale(54);u32 n=0;
        x=c->ally_count>=5u?(s32)i*96:(s32)i*128;
        sprite(r,i==c->command_ally_index && c->phase==PAL3_COMBAT_PHASE_COMMAND?BUI_STATE_STATEPANEL0:BUI_STATE_STATEPANEL,x,top,106,p->alive?255u:125u);
        sprite(r,faces[role],x+hud_scale(6),top+hud_scale(12),82,p->alive?255u:90u);
        sprite(r,names[role],x+hud_scale(64),top+hud_scale(14),32,255u);
        sprite(r,BUI_STATE_PROGBAR,x+hud_scale(119),hp_y,12,255u);
        clipped(r,BUI_STATE_PROGBAR_HP,x+hud_scale(119),hp_y,12,p->hp,p->max_hp,0);
        sprite(r,BUI_STATE_PROGBAR,x+hud_scale(128),sp_y,12,255u);
        clipped(r,BUI_STATE_PROGBAR_GP,x+hud_scale(128),sp_y,12,p->sp,p->max_sp,0);
        sprite(r,BUI_STATE_PROGBAR,x+hud_scale(121),mp_y,12,255u);
        clipped(r,BUI_STATE_PROGBAR_MP,x+hud_scale(121),mp_y,12,p->mp,p->max_mp,0);
        ratio(r,p->hp,p->max_hp,x+53,hp_y-5);ratio(r,p->sp,p->max_sp,x+57,sp_y-5);ratio(r,p->mp,p->max_mp,x+54,mp_y-5);
        {u32 total=0,page;for(j=0;j<31u;++j)if((p->status_mask&(1u<<j)) && (battle_status[j] || j<5u))++total;
            page=total?(g->logic_ticks/60u)%((total+5u)/6u):0u;
            for(j=0;j<31u;++j)if((p->status_mask&(1u<<j)) && (battle_status[j] || j<5u)){
                if(n/6u==page){if(j<5u){static const u16 colors[5]={0x7e0u,0x7ffu,0x1fu,0xf800u,0xffe0u};text(r,"毒",x+7+(s32)(n%6u)*10,top+37,colors[j]);}
                    else sprite(r,battle_status[j],x+7+(s32)(n%6u)*10,top+38,23,255u);}
                ++n;
            }
        }
        if(role==0u && g->sword_enabled){sprite(r,BUI_STATE_SWORDBAR,x+hud_scale(12),top+hud_scale(17),86,255u);clipped(r,BUI_STATE_SWORD,x+hud_scale(12),top+hud_scale(17),86,g->sword.charge,200,1);}
    }
    sprite(r,BUI_ATTACKSEQUEN_BACK,334,4,32,255u);
    for(i=0;i<c->ally_count+c->enemy_count;++i){
        const pal3_combatant_t *p=i<c->ally_count?&c->allies[i]:&c->enemies[i-c->ally_count];u32 head=BUI_SPRITE_COUNT;
        s32 x;u32 gauge=p->time_gauge;
        if(!p->alive || p->escaped)continue;
        for(j=0;j<sizeof(battle_heads)/sizeof(battle_heads[0]);++j)if(battle_heads[j].id==p->actor_id){head=battle_heads[j].sprite;break;}
        if(head==BUI_SPRITE_COUNT)continue;
        if(gauge>PAL3_COMBAT_TIME_READY)gauge=PAL3_COMBAT_TIME_READY;
        x=334+(s32)(gauge*128u/PAL3_COMBAT_TIME_READY);
        sprite(r,head,x,1,64,p->casting?180u:255u);
        if(p->casting && p->cast_total_ticks){s32 w=(s32)((p->cast_total_ticks-p->cast_ticks)*15u/p->cast_total_ticks);pal3_renderer_front_outline(r,x+1,19,w,1,0x7ffu);}
    }
    (void)a;
}
static void command(pal3_renderer_t *r,const pal3_game_t *g,const pal3_input_state_t *input)
{
    const pal3_combat_t *c=&g->combat;const pal3_combatant_t *p=&c->allies[c->command_ally_index];u32 i;
    sprite(r,BUI_CONTROL_BACK,PAL3_BATTLE_WHEEL_X,PAL3_BATTLE_WHEEL_Y,256,255u);
    for(i=0;i<9u;++i){u32 state=i==c->selected_action?1u:0u;const s16 *rect=pal3_battle_command_rects[i];
        if((i==PAL3_COMBAT_ACTION_FLEE && (c->flee_disabled || c->unbeatable)) ||
           ((i==PAL3_COMBAT_ACTION_MAGIC || i==PAL3_COMBAT_ACTION_TECHNIQUE) && (p->status_mask&PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SEAL))) ||
           (i==PAL3_COMBAT_ACTION_ITEM && (p->status_mask&PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_FORBIDDEN))) ||
           (i==PAL3_COMBAT_ACTION_PROTECT && (p->slot!=PAL3_FORMATION_POSITION_COUNT-1u || c->ally_count<2u)))state=3u;
        else if(state==1u && (input->held&PAL3_ACTION_CONFIRM))state=2u;
        sprite(r,command_sprites[i][state],PAL3_BATTLE_WHEEL_X+PAL3_BATTLE_SCALE(rect[0]),PAL3_BATTLE_WHEEL_Y+PAL3_BATTLE_SCALE(rect[1]),rect[3],255u);
    }
    if(pal3_sword_ready(g,p->actor_id))sprite(r,BUI_CONTROL_MJ0,PAL3_BATTLE_WHEEL_X+PAL3_BATTLE_SCALE(-13),PAL3_BATTLE_WHEEL_Y+PAL3_BATTLE_SCALE(185),84,255u);
}
static const char *description(u32 id,int item)
{
    const pal3_battle_description_t *rows=item?battle_item_descriptions:battle_skill_descriptions;
    u32 i,count=item?sizeof(battle_item_descriptions)/sizeof(rows[0]):sizeof(battle_skill_descriptions)/sizeof(rows[0]);
    for(i=0;i<count;++i)if(rows[i].id==id)return rows[i].text;return "";
}
static void paragraph(pal3_renderer_t *r,const char *s,s32 x,s32 y,s32 max_width,u32 skip,u32 lines)
{
    char buf[180];u32 row=0,n=0; s32 used=0;
    while(s && *s && row<skip+lines){u32 bytes=1;u8 c=(u8)*s;s32 advance=c<128u?6:10;
        if(c>=0xe0u)bytes=3;else if(c>=0xc0u)bytes=2;
        if(c=='\n' || used+advance>max_width || n+bytes>=sizeof(buf)){
            buf[n]=0;if(row>=skip)text(r,buf,x,y+(s32)(row-skip)*12,0xffffu);++row;n=0;used=0;
            if(c=='\n'){++s;continue;}if(row>=skip+lines)break;
        }
        while(bytes-- && *s)buf[n++]=*s++;used+=advance;
    }
    if(n && row>=skip && row<skip+lines){buf[n]=0;text(r,buf,x,y+(s32)(row-skip)*12,0xffffu);}
}
static void list(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g)
{
    const pal3_combat_t *c=&g->combat;int item=c->phase==PAL3_COMBAT_PHASE_ITEM_SELECT;
    u16 options[PAL3_COMBAT_SKILL_OPTION_CAPACITY>PAL3_INVENTORY_CAPACITY?PAL3_COMBAT_SKILL_OPTION_CAPACITY:PAL3_INVENTORY_CAPACITY];
    u32 count=pal3_game_combat_ui_options(g,a,options,sizeof(options)/sizeof(options[0])),i,ordinal=0,first,selected=item?c->selected_item:c->selected_skill;
    u32 panel=item?BUI_CONTROL_ITEMLIST_ITEMPANEL:c->selected_action==PAL3_COMBAT_ACTION_MAGIC?BUI_CONTROL_MAGICLIST_MAGICPANEL:BUI_CONTROL_SKILLLIST_SKILLPANEL;
    u32 categories=item?3u:c->selected_action==PAL3_COMBAT_ACTION_MAGIC?6u:2u;
    const pal3_combat_skill_disk_t *chosen_skill=0;const pal3_game_item_disk_t *chosen_item=0;
    sprite(r,panel,PAL3_BATTLE_LIST_X,PAL3_BATTLE_LIST_Y,206,255u);
    for(i=0;i<categories;++i){u32 icon;
        if(item){static const u16 ids[3][2]={{BUI_CONTROL_ITEMLIST_RECOVER0,BUI_CONTROL_ITEMLIST_RECOVER1},{BUI_CONTROL_ITEMLIST_ATTACK0,BUI_CONTROL_ITEMLIST_ATTACK1},{BUI_CONTROL_ITEMLIST_TREASURE0,BUI_CONTROL_ITEMLIST_TREASURE1}};icon=ids[i][c->ui_category==i];}
        else if(c->selected_action==PAL3_COMBAT_ACTION_MAGIC)icon=magic_tabs[i][c->ui_category==i];
        else icon=i==0u?(c->ui_category==0u?BUI_CONTROL_SKILLLIST_SKILL1:BUI_CONTROL_SKILLLIST_SKILL0):(c->ui_category==1u?BUI_CONTROL_MJ1:BUI_CONTROL_MJ0);
        if(!item && c->selected_action!=PAL3_COMBAT_ACTION_MAGIC && i==1u){
            /* Sword action uses the original larger emblem, not a substitute. */
            if(pal3_sword_ready(g,c->allies[c->command_ally_index].actor_id))sprite(r,icon,PAL3_BATTLE_LIST_X+38,PAL3_BATTLE_LIST_Y-32,84,255u);
        }else sprite(r,icon,PAL3_BATTLE_LIST_X+8+(s32)i*23,PAL3_BATTLE_LIST_Y+16,32,255u);
    }
    for(i=0;i<count;++i)if(options[i]==selected){ordinal=i;break;}
    first=(ordinal/PAL3_BATTLE_LIST_ROWS)*PAL3_BATTLE_LIST_ROWS;
    for(i=first;i<count && i<first+PAL3_BATTLE_LIST_ROWS;++i){
        u32 pos=options[i],id=item?c->item_option_ids[pos]:c->skill_option_ids[pos];
        const pal3_game_item_disk_t *obj=item?pal3_asset_find_game_item(a,id):0;
        const pal3_combat_skill_disk_t *skill=!item?pal3_asset_find_combat_skill(a,id):0;
        const char *name=obj?pal3_asset_combat_string(a,obj->name_offset):skill?pal3_asset_combat_string(a,skill->name_offset):"";
        s32 y=PAL3_BATTLE_LIST_ROW_Y+(s32)(i-first)*PAL3_BATTLE_LIST_ROW_H;u16 color=0x0841u;
        if(pos==selected){sprite(r,BUI_LIST_SELECTION,PAL3_BATTLE_LIST_X+10,y-1,0,255u);color=0xffffu;chosen_skill=skill;chosen_item=obj;}
        if(!pal3_game_combat_ui_available(g,a,pos,item))color=0x7befu;
        text(r,name,PAL3_BATTLE_LIST_X+13,y,color);
        if(item)value(r,pal3_game_inventory_count(g,id),PAL3_BATTLE_LIST_X+128,y,color);
        else if(skill){const pal3_party_member_state_t *member=pal3_game_party_member_const(g,c->allies[c->command_ally_index].actor_id);u32 level=1u,uses=0u,j,cost=pal3_game_combat_ui_cost(g,skill,1);
            if(!cost)cost=pal3_game_combat_ui_cost(g,skill,0);
            if(member)for(j=0;j<member->skill_count;++j)if(member->skill_ids[j]==id){level=member->skill_levels[j];uses=member->skill_usage_counts[j];break;}
            value(r,cost,PAL3_BATTLE_LIST_X+82,y,color);value(r,level,PAL3_BATTLE_LIST_X+116,y,color);
            text(r,"/",PAL3_BATTLE_LIST_X+122,y,color);(void)digits(r,uses,PAL3_BATTLE_LIST_X+128,y+2,color,0u,4u);
        }
    }
    if(count==0u)text(r,item?"无物品":"未习得",PAL3_BATTLE_LIST_X+32,PAL3_BATTLE_LIST_ROW_Y+15,0x0841u);
    sprite(r,BUI_CONTROL_SCROLLBAR_SCROLLBAR4,PAL3_BATTLE_LIST_X+147,PAL3_BATTLE_LIST_ROW_Y-14,16,255u);
    sprite(r,BUI_CONTROL_SCROLLBAR_SCROLLBAR7,PAL3_BATTLE_LIST_X+147,PAL3_BATTLE_LIST_ROW_Y+66,16,255u);
    {char page[24];u32 n=number(page,count?ordinal/PAL3_BATTLE_LIST_ROWS+1u:0u);page[n++]='/';number(page+n,(count+PAL3_BATTLE_LIST_ROWS-1u)/PAL3_BATTLE_LIST_ROWS);text(r,page,PAL3_BATTLE_LIST_X+118,PAL3_BATTLE_LIST_Y+139,0xffffu);}
    if(chosen_item || chosen_skill){
        u32 id=chosen_item?chosen_item->item_id:chosen_skill->skill_id;
        const char *name=chosen_item?pal3_asset_combat_string(a,chosen_item->name_offset):pal3_asset_combat_string(a,chosen_skill->name_offset);
        sprite(r,BUI_DESCRIPTION_PANEL,203,80,0,255u);
        centered(r,name,207,87,160,0xffe0u);paragraph(r,description(id,item),213,104,150,c->ui_detail_line,5);
        text(r,c->ui_detail?"上下滚动  取消返回":"点击说明可滚动",213,173,0x7ffu);
    }
}
static void formation(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g)
{
    static const u16 portraits[5]={BUI_CONTROL_LINEUP_JINGTIAN,BUI_CONTROL_LINEUP_XUEJIAN,BUI_CONTROL_LINEUP_LONGKUI,BUI_CONTROL_LINEUP_ZIXUAN,BUI_CONTROL_LINEUP_CHANGQING};
    static const u16 disabled[5]={BUI_CONTROL_LINEUP_JINGTIAN_D,BUI_CONTROL_LINEUP_XUEJIAN_D,BUI_CONTROL_LINEUP_LONGKUI_D,BUI_CONTROL_LINEUP_ZIXUAN_D,BUI_CONTROL_LINEUP_CHANGQING_D};
    const pal3_combat_t *c=&g->combat;u32 i,j;s32 x=PAL3_BATTLE_TOOL_X,y=PAL3_BATTLE_TOOL_Y;
    sprite(r,BUI_CONTROL_LINEUP_BACK,x,y,250,255u);
    for(i=0;i<PAL3_FORMATION_POSITION_COUNT;++i){const s16 *rect=pal3_battle_formation_rects[i];
        for(j=0;j<c->ally_count;++j)if(c->allies[j].slot==i){u32 role=actor_index(c->allies[j].actor_id);sprite(r,c->allies[j].alive?portraits[role]:disabled[role],x+PAL3_BATTLE_SCALE(rect[0]),y+PAL3_BATTLE_SCALE(rect[1]),rect[3],255u);break;}
        if(i==c->selected_ally || i==c->selected_skill)pal3_renderer_front_outline(r,x+PAL3_BATTLE_SCALE(rect[0]),y+PAL3_BATTLE_SCALE(rect[1]),26,25,i==c->selected_skill?0x7ffu:0xffe0u);
    }
    text(r,c->selected_skill==255u?"选择要移动的队员":"选择阵位",x+36,y+166,0xffffu);(void)a;
}
static void ai(pal3_renderer_t *r,const pal3_game_t *g)
{
    static const u16 name[5]={BUI_CONTROL_AI_JINGTIAN,BUI_CONTROL_AI_XUEJIAN,BUI_CONTROL_AI_LONGKUI,BUI_CONTROL_AI_ZIXUAN,BUI_CONTROL_AI_CHANGQING};
    static const u16 buttons[8][2]={{0,0},{BUI_CONTROL_AI_AI0,BUI_CONTROL_AI_AI1},{BUI_CONTROL_AI_AFFIRMATIVE0,BUI_CONTROL_AI_AFFIRMATIVE1},{BUI_CONTROL_AI_ATTACK0,BUI_CONTROL_AI_ATTACK1},{BUI_CONTROL_AI_MAGIC0,BUI_CONTROL_AI_MAGIC1},{BUI_CONTROL_AI_SKILL0,BUI_CONTROL_AI_SKILL1},{BUI_CONTROL_AI_ITEM0,BUI_CONTROL_AI_ITEM1},{BUI_CONTROL_AI_OK0,BUI_CONTROL_AI_OK1}};
    static const u8 bits[8]={0,PAL3_COMBAT_AI_CONTROL,PAL3_COMBAT_AI_FULL_POWER,PAL3_COMBAT_AI_ATTACK,PAL3_COMBAT_AI_MAGIC,PAL3_COMBAT_AI_TECHNIQUE,PAL3_COMBAT_AI_ITEM,0};
    const pal3_combat_t *c=&g->combat;u32 i,settings=c->ai_settings[c->selected_ally];s32 x=PAL3_BATTLE_TOOL_X,y=PAL3_BATTLE_TOOL_Y;
    sprite(r,BUI_CONTROL_AI_BACK,x,y,158,255u);
    sprite(r,name[actor_index(c->allies[c->selected_ally].actor_id)],x+PAL3_BATTLE_SCALE(57),y+PAL3_BATTLE_SCALE(31),16,255u);
    for(i=1;i<8u;++i){const s16 *rect=pal3_battle_ai_rects[i];u32 state=i==7u?c->selected_skill==7u:(settings&bits[i])!=0u;
        sprite(r,buttons[i][state],x+PAL3_BATTLE_SCALE(rect[0]),y+PAL3_BATTLE_SCALE(rect[1]),rect[3],(i>=2u && i<7u && !(settings&PAL3_COMBAT_AI_CONTROL))?110u:255u);
    }
    {const s16 *rect=pal3_battle_ai_rects[c->selected_skill<8u?c->selected_skill:0u];pal3_renderer_front_outline(r,x+PAL3_BATTLE_SCALE(rect[0]),y+PAL3_BATTLE_SCALE(rect[1]),PAL3_BATTLE_SCALE(rect[2]),PAL3_BATTLE_SCALE(rect[3]),0xffe0u);}
}
static void protect(pal3_renderer_t *r,const pal3_game_t *g)
{
    static const u16 heads[5][2]={{BUI_CONTROL_LINEUP_JINGTIAN_D,BUI_CONTROL_LINEUP_JINGTIAN},
        {BUI_CONTROL_PROTECT_XUEJIAN0,BUI_CONTROL_PROTECT_XUEJIAN1},
        {BUI_CONTROL_PROTECT_LONGKUI0,BUI_CONTROL_PROTECT_LONGKUI1},
        {BUI_CONTROL_PROTECT_ZIXUAN0,BUI_CONTROL_PROTECT_ZIXUAN1},
        {BUI_CONTROL_LINEUP_CHANGQING_D,BUI_CONTROL_LINEUP_CHANGQING}};
    const pal3_combat_t *c=&g->combat;u32 i,n=0,first=pal3_battle_guard_first(c);s32 x=PAL3_BATTLE_TOOL_X,y=PAL3_BATTLE_TOOL_Y;
    sprite(r,BUI_CONTROL_PROTECT_BACK,x,y,200,255u);
    for(i=0;i<c->ally_count;++i){s32 ry,favor;u32 role;if(i==c->command_ally_index)continue;if(n<first || n>=first+3u){++n;continue;}ry=57+(s32)(n-first)*37;role=actor_index(c->allies[i].actor_id);
        favor=pal3_game_favor_get(g,role>0u && role<4u?role:0u);if(favor<0)favor=0;if(favor>100)favor=100;
        sprite(r,BUI_CONTROL_PROTECT_PROGRESSBAR,x+PAL3_BATTLE_SCALE(27),y+PAL3_BATTLE_SCALE(ry),38,255u);
        clipped(r,BUI_CONTROL_PROTECT_PROGRESS,x+PAL3_BATTLE_SCALE(75),y+PAL3_BATTLE_SCALE(ry+23),8,favor,100,0);
        sprite(r,heads[role][i==c->selected_ally],x+PAL3_BATTLE_SCALE(37),y+PAL3_BATTLE_SCALE(ry),32,c->allies[i].alive?255u:100u);
        sprite(r,BUI_CONTROL_PROTECT_BALL,x+PAL3_BATTLE_SCALE(67+125*favor/100),y+PAL3_BATTLE_SCALE(ry+17),16,255u);
        ++n;
    }
    sprite(r,BUI_CONTROL_PROTECT_OK0,x+PAL3_BATTLE_SCALE(68),y+PAL3_BATTLE_SCALE(170),26,255u);
    if(c->ally_count>4u){sprite(r,BUI_CONTROL_SCROLLBAR_SCROLLBAR4,x+133,y+24,16,255u);sprite(r,BUI_CONTROL_SCROLLBAR_SCROLLBAR7,x+133,y+105,16,255u);}
}
static void result(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g)
{
    static const u16 result_faces[5]={BUI_RESULT_FACE_0,BUI_RESULT_FACE_1,BUI_RESULT_FACE_2,BUI_RESULT_FACE_3,BUI_RESULT_FACE_4};
    const pal3_combat_t *c=&g->combat;u32 i,j,k,page=c->result_page,remaining=page,first;
    pal3_party_member_state_t after;int shown=0,victory=c->phase==PAL3_COMBAT_PHASE_VICTORY;
    if(!victory || c->phase_ticks){
        s32 slide=c->phase_ticks>30u?-(s32)(c->phase_ticks-30u)*3:0;
        sprite(r,victory?BUI_RESULT_BIGWIN:BUI_RESULT_BIGLOSE,223,28+slide,512,255u);return;
    }
    if(page==0u){
        static const u8 element[6]={2,3,1,0,4,5};
        sprite(r,BUI_RESULT_PANEL_LEVELUP,161,10,64,255u);
        text(r,"经验",170,13,0xffe0u);(void)digits(r,c->earned_experience,195,16,0xffffu,0u,4u);
        text(r,"金钱",170,25,0xffe0u);(void)digits(r,c->earned_money,195,28,0xffffu,0u,4u);
        for(i=0;i<c->ally_count;++i){const pal3_combatant_t *p=&c->allies[i];u32 role=actor_index(p->actor_id);s32 x=(s32)i*96,y=69;
            s32 stats[7]={p->max_hp,p->max_sp,p->max_mp,0,0,0,0};
            (void)pal3_game_combat_result_preview(g,a,i,&after);(void)pal3_game_combat_result_stats(g,a,i,stats);
            sprite(r,BUI_RESULT_BACK,x,y,256,255u);
            sprite(r,result_faces[role],x+hud_scale(15),y+hud_scale(-15),128,p->alive?255u:100u);
            text(r,actor_name(a,p->actor_id),x+33,y+5,0xffffu);
            sprite(r,BUI_RESULT_FACE_HP_GP_MP,x+hud_scale(66),y+hud_scale(42),67,255u);
            sprite(r,BUI_RESULT_FACE_SLOT,x+hud_scale(83),y+hud_scale(46),12,255u);clipped(r,BUI_RESULT_FACE_HP,x+hud_scale(83),y+hud_scale(46),12,after.current_hp,stats[0],0);
            sprite(r,BUI_RESULT_FACE_SLOT,x+hud_scale(86),y+hud_scale(71),12,255u);clipped(r,BUI_RESULT_FACE_GP,x+hud_scale(86),y+hud_scale(71),12,after.current_sp,stats[1],0);
            sprite(r,BUI_RESULT_FACE_SLOT,x+hud_scale(84),y+hud_scale(97),12,255u);clipped(r,BUI_RESULT_FACE_MP,x+hud_scale(84),y+hud_scale(97),12,after.current_mp,stats[2],0);
            for(j=0;j<6u;++j)(void)digits(r,c->ui_spell_experience[i][element[j]],x+hud_scale((j&1u)?136:51),y+hud_scale(118+(s32)(j/2u)*26),0xffffu,0u,4u);
            (void)digits(r,p->reward_experience,x+31,y+hud_scale(222),0xffffu,0u,4u);
            text(r,"等级",x+5,192,0x7ffu);value(r,p->reward_level,x+29,192,0xffffu);
        }
        shown=1;
    }else{
        --remaining;
        for(i=0;i<c->ally_count && !shown;++i){const pal3_party_member_state_t *before=&c->ui_member_before[i];
            u8 changed[PAL3_LEARNED_SKILL_CAPACITY],old_levels[PAL3_LEARNED_SKILL_CAPACITY];u32 n=0,notice_pages;
            if(!pal3_game_combat_result_preview(g,a,i,&after))continue;
            if(after.level>before->level){
                if(remaining==0u){static const char *const labels[7]={"精","气","神","武","防","速","运"};
                    sprite(r,BUI_REWARD_PANEL,75,47,0,255u);centered(r,actor_name(a,after.actor_id),75,53,330,0xffe0u);
                    text(r,"等级",101,72,0x7ffu);value(r,before->level,183,72,0xffffu);text(r,"→",240,72,0x7ffu);value(r,after.level,287,72,0xffe0u);
                    for(j=0;j<7u;++j){s32 y=91+(s32)j*15;text(r,labels[j],102,y,0xffffu);value(r,(u32)before->attributes[j],179,y,0xffffu);text(r,"→",240,y,0x7ffu);value(r,(u32)after.attributes[j],286,y,after.attributes[j]>before->attributes[j]?0x7e0u:0xffffu);}
                    shown=1;break;
                }
                --remaining;
            }
            for(j=0;j<after.skill_count;++j){for(k=0;k<before->skill_count;++k)if(before->skill_ids[k]==after.skill_ids[j])break;
                if(k==before->skill_count || after.skill_levels[j]>before->skill_levels[k]){changed[n]=(u8)j;old_levels[n++]=k<before->skill_count?before->skill_levels[k]:0u;}
            }
            notice_pages=(n+5u)/6u;
            if(remaining<notice_pages){
                first=remaining*6u;sprite(r,BUI_REWARD_PANEL,75,47,0,255u);text(r,actor_name(a,after.actor_id),95,55,0xffe0u);text(r,"仙术特技提升",236,55,0x7ffu);
                for(j=first;j<n && j<first+6u;++j){u32 index=changed[j];const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,after.skill_ids[index]);s32 y=85+(s32)(j-first)*19;
                    text(r,s?pal3_asset_combat_string(a,s->name_offset):"",95,y,0xffffu);
                    if(old_levels[j])value(r,old_levels[j],264,y,0xffffu);else text(r,"习得",250,y,0x7e0u);
                    text(r,"→",292,y,0x7ffu);value(r,after.skill_levels[index],327,y,0xffe0u);
                }
                shown=1;break;
            }
            remaining-=notice_pages;
        }
        if(!shown){first=remaining*4u;sprite(r,BUI_REWARD_PANEL,75,47,0,255u);centered(r,"获得物品",75,55,330,0x7ffu);
            for(i=first;i<c->loot_count && i<first+4u;++i){const pal3_game_item_disk_t *obj=pal3_asset_find_game_item(a,c->loot_item_ids[i]);s32 y=91+(s32)(i-first)*25;
                text(r,obj?pal3_asset_combat_string(a,obj->name_offset):"",100,y,0xffffu);value(r,c->loot_item_counts[i],329,y,0xffe0u);
            }
        }
    }
    value(r,page+1u,212,224,0xffffu);text(r,"/",228,224,0xffffu);value(r,c->result_page_count,239,224,0xffffu);
    text(r,"左右翻页  确定继续",153,244,0x7ffu);
}
static void event(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_combat_t *c)
{
    const char *name=0;
    if(!c->event_ticks)return;
    if(c->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO){const pal3_combo_definition_t *combo=pal3_combo_find(c->event_id);if(combo)name=combo->name;}
    else if(c->event_kind==PAL3_COMBAT_EVENT_ALLY_ITEM){const pal3_game_item_disk_t *obj=pal3_asset_find_game_item(a,c->event_id);if(obj)name=pal3_asset_combat_string(a,obj->name_offset);}
    else if(c->event_kind!=PAL3_COMBAT_EVENT_ALLY_ATTACK && c->event_kind!=PAL3_COMBAT_EVENT_ENEMY_ATTACK){const pal3_combat_skill_disk_t *skill=pal3_asset_find_combat_skill(a,c->event_id);if(skill)name=pal3_asset_combat_string(a,skill->name_offset);}
    if(name){sprite(r,c->event_source_side?BUI_TRICKNAMEBACK2:BUI_TRICKNAMEBACK,167,26,64,255u);centered(r,name,167,47,166,0xffffu);}
}
int pal3_combat_ui_draw(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_input_state_t *input)
{
    const pal3_combat_t *c=&g->combat;u32 phase=c->phase;
    if(c->skill_visual_pending && (phase==PAL3_COMBAT_PHASE_VICTORY || phase==PAL3_COMBAT_PHASE_DEFEAT))
        phase=PAL3_COMBAT_PHASE_TIME;
    battle_ui.assets=a;
    if(!battle_ui.ready && !battle_ui.failed){
        if(pal3_asset_load_font(&battle_ui.font,"A:\\PAL3\\ui\\battle\\font.p3f"))battle_ui.failed=1u;
        else{battle_ui.ready=1u;pal3_log_text("BATTLE_UI=RETAIL");}
    }
    if(battle_ui.failed)return 0;
    /* Only one modal group is resident; the HUD and live order strip persist. */
    if(phase!=PAL3_COMBAT_PHASE_SKILL_SELECT && phase!=PAL3_COMBAT_PHASE_ITEM_SELECT)pal3_asset_unload_image(&battle_ui.sheets[4]);
    if(phase!=PAL3_COMBAT_PHASE_AI_CONFIG && phase!=PAL3_COMBAT_PHASE_LINEUP_SELECT && phase!=PAL3_COMBAT_PHASE_PROTECT_SELECT)pal3_asset_unload_image(&battle_ui.sheets[5]);
    if(phase!=PAL3_COMBAT_PHASE_VICTORY && phase!=PAL3_COMBAT_PHASE_DEFEAT)pal3_asset_unload_image(&battle_ui.sheets[3]);
    if(phase==PAL3_COMBAT_PHASE_VICTORY || phase==PAL3_COMBAT_PHASE_DEFEAT)result(r,a,g);
    else{
        hud(r,a,g);event(r,a,c);
        if(phase==PAL3_COMBAT_PHASE_COMMAND)command(r,g,input);
        else if(phase==PAL3_COMBAT_PHASE_SKILL_SELECT || phase==PAL3_COMBAT_PHASE_ITEM_SELECT)list(r,a,g);
        else if(phase==PAL3_COMBAT_PHASE_AI_CONFIG)ai(r,g);
        else if(phase==PAL3_COMBAT_PHASE_LINEUP_SELECT)formation(r,a,g);
        else if(phase==PAL3_COMBAT_PHASE_PROTECT_SELECT)protect(r,g);
        else if(phase==PAL3_COMBAT_PHASE_FLEE || phase==PAL3_COMBAT_PHASE_ENEMY_FLEE){sprite(r,BUI_DIALOG,157,79,128,255u);centered(r,phase==PAL3_COMBAT_PHASE_ENEMY_FLEE?"敌人逃跑":c->flee_succeeded?"逃跑成功":"逃跑失败",160,112,156,0xffffu);}
        if(phase==PAL3_COMBAT_PHASE_ATTACK_TARGET || phase==PAL3_COMBAT_PHASE_SKILL_TARGET || phase==PAL3_COMBAT_PHASE_ITEM_TARGET || phase==17u || phase==18u){
            int enemy=phase==PAL3_COMBAT_PHASE_ATTACK_TARGET || phase==17u || phase==18u;u32 selected=enemy?c->selected_enemy:c->selected_ally;
            const pal3_combatant_t *target=enemy?(selected<c->enemy_count?&c->enemies[selected]:0):(selected<c->ally_count?&c->allies[selected]:0);
            if(target){sprite(r,BUI_TRICKNAMEBACK,167,26,64,255u);centered(r,actor_name(a,target->actor_id),167,47,166,0xffffu);}
        }
    }
    return !battle_ui.failed;
}
void pal3_combat_ui_feedback(pal3_renderer_t *r,const pal3_asset_bundle_t *a,const pal3_game_t *g,const pal3_combatant_t *p,const pal3_combat_feedback_t *f)
{
    s32 x,y;u32 i,n=0;
    if(!battle_ui.ready || !f->ticks || !pal3_game_combat_point(g,a,p,pal3_game_combat_head_height(a,p),&x,&y))return;
    y-=(s32)((PAL3_COMBAT_FEEDBACK_DURATION-f->ticks)/3u);x-=12;
    if(f->flags&PAL3_COMBAT_FEEDBACK_MISS){text(r,"回避",x,y,0xffffu);y-=12;}
    if(f->flags&PAL3_COMBAT_FEEDBACK_CRITICAL){text(r,"暴击",x,y-13,0xffe0u);}
    if(f->hp_delta){s32 delta=f->hp_delta;(void)digits(r,delta<0?(u32)(-(delta+1))+1u:(u32)delta,x,y,delta<0?0xffe0u:0x7e0u,2u,10u);y+=16;}
    for(i=0;i<2u;++i){s32 v=i?f->mp_delta:f->sp_delta;if(!v)continue;
        text(r,i?"神":"气",x-12,y+2,i?0xf81fu:0x7ffu);
        (void)digits(r,v<0?(u32)(-(v+1))+1u:(u32)v,x,y,i?0xf81fu:0x7ffu,2u,10u);y+=16;
    }
    for(i=0;i<31u;++i)if(((f->status_added|f->status_removed)&(1u<<i)) && battle_status[i]){
        sprite(r,battle_status[i],x+(s32)(n%6u)*12,y+(s32)(n/6u)*12,23,(f->status_removed&(1u<<i))?110u:255u);++n;
    }
}
