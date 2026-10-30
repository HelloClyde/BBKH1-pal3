#include "pal3_trade.h"

static u32 pal3_trade_maximum(const pal3_game_t *g)
{return g->pawnshop_investment<500000u ?
    (g->money<500000u-g->pawnshop_investment ? g->money:500000u-g->pawnshop_investment):0u;}

static int pal3_trade_input(pal3_sce_vm_t *v,const pal3_asset_bundle_t *a,
    pal3_game_t *g,const pal3_input_state_t *in)
{
    u32 count=pal3_subgame_count(v,a,g),first=pal3_trade_first(v,count),key=in->pressed;
    int touch=in->pointer_down && !v->subgame_touch_latched;
    if(!in->pointer_down)v->subgame_touch_latched=0u;
    if(touch)v->subgame_touch_latched=1u;
    s32 x=in->pointer_x,y=in->pointer_y;
    int pawn=v->subgame==PAL3_SCE_SUBGAME_PAWNSHOP;
    if(pawn && v->pawnshop_mode==PAL3_SCE_PAWNSHOP_INVEST){
        u32 maximum=pal3_trade_maximum(g);
        if(v->trade_investment>maximum)v->trade_investment=maximum;
        if(in->pointer_down && pal3_trade_hit(x,y,74,84,164,20)){
            v->trade_investment=(u32)(x-74)*maximum/163u;
            if(v->trade_investment>maximum)v->trade_investment=maximum;
        }
        if(key&(PAL3_ACTION_LEFT|PAL3_ACTION_DOWN))v->trade_investment=v->trade_investment>10000u ? v->trade_investment-10000u:0u;
        if(key&(PAL3_ACTION_RIGHT|PAL3_ACTION_UP))v->trade_investment=maximum-v->trade_investment<10000u ? maximum:v->trade_investment+10000u;
        if((key&PAL3_ACTION_CANCEL) || (touch && pal3_trade_hit(x,y,160,110,40,18)))return pal3_pawnshop_back(v);
        if((key&PAL3_ACTION_CONFIRM) || (touch && pal3_trade_hit(x,y,84,110,40,18))){
            u32 n=v->trade_investment;
            if(!n){pal3_subgame_set_status(v,"无法增资");return 0;}
            if(n>maximum || pal3_game_money_add(g,-(s32)n))return -1;
            g->pawnshop_investment+=n;
            pal3_pawnshop_build_stock(v,a,g,v->pawnshop_story_progress);
            pal3_pawnshop_set_mode(v,PAL3_SCE_PAWNSHOP_MAIN);
            pal3_subgame_set_status(v,"投资成功");
        }
        return 0;
    }
    if(pawn && (v->pawnshop_mode==PAL3_SCE_PAWNSHOP_MAIN || v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS)){
        if(touch && pal3_trade_hit(x,y,68,44,38,84)){
            u32 row=(u32)(y-44)*5u/52u;if(row>7u)row=7u;
            pal3_pawnshop_set_mode(v,PAL3_SCE_PAWNSHOP_MAIN);
            v->subgame_selection=pal3_trade_menu_order[row];
            return pal3_pawnshop_activate(v,a,g,1);
        }
        if(v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS){
            if(key&PAL3_ACTION_CANCEL){pal3_pawnshop_set_mode(v,PAL3_SCE_PAWNSHOP_MAIN);return 0;}
            if(key&PAL3_ACTION_UP)v->subgame_selection=(v->subgame_selection+3u)%4u;
            if(key&PAL3_ACTION_DOWN)v->subgame_selection=(v->subgame_selection+1u)%4u;
            if(touch && pal3_trade_hit(x,y,105,64,38,46)){
                v->subgame_selection=(u8)((y-64)/12);if(v->subgame_selection>3u)v->subgame_selection=3u;
            }
            if(key&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT|PAL3_ACTION_CONFIRM))
                return pal3_pawnshop_activate(v,a,g,(key&PAL3_ACTION_LEFT)?-1:1);
            if(touch && pal3_trade_hit(x,y,143,64,40,46)){
                u32 option=(u32)(y-64)/12u,range=v->subgame_selection==0u ? 4u:3u;
                if(option<range){
                    u8 *value=v->subgame_selection==0u ? &g->pawnshop_manage_type:
                        v->subgame_selection==1u ? &g->pawnshop_period_type:
                        v->subgame_selection==2u ? &g->pawnshop_accrual_type:&g->pawnshop_unhock_type;
                    *value=(u8)option;pal3_subgame_set_status(v,"经营设定已更新");
                }
            }
            return 0;
        }
        if(key&PAL3_ACTION_CANCEL)return pal3_pawnshop_back(v);
        if(key&(PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT)){
            u32 row=0u;while(row<7u && pal3_trade_menu_order[row]!=v->subgame_selection)++row;
            row=(row+((key&(PAL3_ACTION_UP|PAL3_ACTION_LEFT))?7u:1u))%8u;
            v->subgame_selection=pal3_trade_menu_order[row];
        }
        return key&PAL3_ACTION_CONFIRM ? pal3_pawnshop_activate(v,a,g,1):0;
    }
    int smelt=v->subgame==PAL3_SCE_SUBGAME_SMELT;
    if(pawn && v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL && touch &&
        pal3_trade_hit(x,y,188,10,128,23)){
        u32 cat=(u32)(x-188)/21u;if(cat>5u)cat=5u;
        v->trade_category=v->trade_category==cat ? 255u:(u8)cat;
        v->subgame_selection=0u;v->trade_confirm=0u;return 0;
    }
    s32 left=smelt?144:190,top=pal3_trade_row_y(v,0u);
    if(touch && pal3_trade_hit(x,y,left,top,smelt?139:103,pal3_trade_row_y(v,pal3_trade_visible(v))-top)){
        u32 row=0u;while(row+1u<pal3_trade_visible(v) && y>=pal3_trade_row_y(v,row+1u))++row;
        if(first+row<count){v->subgame_selection=(u8)(first+row);v->trade_confirm=1u;v->trade_quantity=1u;}
        return 0;
    }
    if(key&(PAL3_ACTION_UP|PAL3_ACTION_DOWN)){
        pal3_subgame_move_selection(v,a,g,(key&PAL3_ACTION_DOWN)!=0u);
        v->trade_confirm=1u;v->trade_quantity=1u;
    }
    int cancel=(key&PAL3_ACTION_CANCEL)!=0u || (touch &&
        (pal3_trade_hit(x,y,304,217,16,23) || pal3_trade_hit(x,y,smelt?200:244,224,40,16)));
    if(cancel){
        if(v->trade_confirm){v->trade_confirm=0u;v->trade_quantity=1u;return 0;}
        return pawn ? pal3_pawnshop_back(v):pal3_subgame_finish(v,0,0);
    }
    if(pawn && v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL && v->trade_confirm){
        u32 id=pal3_sce_vm_pawnshop_item_id(v,a,g,v->subgame_selection),maximum=pal3_game_inventory_count(g,id);
        if((key&PAL3_ACTION_LEFT) || (touch && pal3_trade_hit(x,y,225,195,14,19)))if(v->trade_quantity>1u)--v->trade_quantity;
        if((key&PAL3_ACTION_RIGHT) || (touch && pal3_trade_hit(x,y,273,195,14,19)))if(v->trade_quantity<maximum)++v->trade_quantity;
    }
    int confirm=(key&PAL3_ACTION_CONFIRM)!=0u || (touch && pal3_trade_hit(x,y,smelt?82:120,224,40,16));
    if(confirm && count){
        if(!v->trade_confirm){v->trade_confirm=1u;return 0;}
        int result=pal3_subgame_activate(v,a,g);
        v->trade_confirm=0u;v->trade_quantity=1u;return result;
    }
    return 0;
}
