#include "pal3_trade.h"

static void pal3_trade_release(pal3_retail_render_data_t *d)
{
    if(!d)return;
    pal3_asset_unload_image(&d->trade_page);pal3_asset_unload_image(&d->trade_buttons);
    pal3_asset_unload_image(&d->trade_model);d->trade_item_id=0u;
}
static void pal3_trade_text(pal3_renderer_t *r,const char *s,s32 x,s32 y,s32 w,u16 color)
{
    u8 reference=r->ui_reference;r->ui_reference=0u;
    pal3_ui_text_fit(r,s,pal3_ui_x(x),pal3_ui_y(y),pal3_ui_y(w),color,1u);
    r->ui_reference=reference;
}
static void pal3_trade_number(pal3_renderer_t *r,u32 n,s32 x,s32 y,u16 color)
{
    char text[12],reverse[12];u32 count=0u;
    do{reverse[count++]=(char)('0'+n%10u);n/=10u;}while(n && count<11u);
    for(u32 i=0;i<count;++i)text[i]=reverse[count-i-1u];
    text[count]='\0';
    pal3_trade_text(r,text,x,y,64,color);
}
static void pal3_trade_button(pal3_renderer_t *r,const pal3_image_asset_t *art,
    u32 group,u32 state,s32 x,s32 y,const char *label,u16 color)
{
    u32 slot=group*3u+state%3u,w=group<3u ? 36u:group==3u ? 15u:10u;
    u32 h=group<3u ? 11u:group==3u ? 19u:16u;
    if(art->info)pal3_draw_image_region(r,art,slot%8u*64u,slot/8u*24u,w,h,x,y);
    if(label){s32 width=pal3_ui_text_width(label,1u);
        pal3_trade_text(r,label,x+(s32)w/2-width*120/(s32)PAL3_LOGICAL_HEIGHT,y+1,(s32)w,color);}
}
static void pal3_trade_item_info(pal3_renderer_t *r,const pal3_asset_bundle_t *a,
    const pal3_game_t *g,pal3_retail_render_data_t *d,u32 id,int smelt)
{
    const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,id);
    if(!item)return;
    s32 left=smelt?37:93,top=smelt?56:60;
    pal3_trade_text(r,pal3_asset_combat_string(a,item->name_offset),left,top,78,0x1948u);
    if(d->trade_item_id!=id || !d->trade_model.info){
        char path[48]="ui/models/i_",rev[12];u32 n=12u,count=0u,number=id;
        do{rev[count++]=(char)('0'+number%10u);number/=10u;}while(number);
        while(count)path[n++]=rev[--count];
        bda_memcpy(path+n,".p3i",5u);
        pal3_asset_unload_image(&d->trade_model);d->trade_item_id=id;
        (void)pal3_asset_load_image(a,&d->trade_model,path);
    }
    if(d->trade_model.info){u8 reference=r->ui_reference;r->ui_reference=0u;
        pal3_renderer_front_model(r,&d->trade_model,pal3_ui_x(left+38),pal3_ui_y(top+42),
            (u32)pal3_ui_y(73),(g->logic_ticks%180u)*65536u/180u,0u,0);
        r->ui_reference=reference;
    }
    const char *text=pal3_game_ui_item_description(id);s32 y=smelt?154:157;
    for(u32 row=0;*text && row<5u;++row){
        char out[96];u32 count=0u; s32 width=0;
        while(*text && *text!='\n' && count+5u<sizeof(out)){
            const char *p=text;u32 cp=pal3_ui_text_next(&p);s32 advance=pal3_ui_text_advance(cp,1u);
            if(width+advance>pal3_ui_y(82))break;
            while(text<p)out[count++]=*text++;
            width+=advance;
        }
        if(*text=='\n')++text;
        out[count]='\0';pal3_trade_text(r,out,left,y,83,0x1948u);y+=9;
    }
    pal3_trade_text(r,"持有",left,smelt?207:211,24,0x1948u);
    pal3_trade_number(r,pal3_game_inventory_count(g,id),left+27,smelt?207:211,0x1948u);
}
static void pal3_draw_retail_trade(pal3_renderer_t *r,const pal3_asset_bundle_t *a,
    const pal3_game_t *g,const pal3_sce_vm_t *v)
{
    pal3_retail_render_data_t *d=pal3_retail_data(r);if(!d)return;
    int smelt=v->subgame==PAL3_SCE_SUBGAME_SMELT;
    int root=!smelt && (v->pawnshop_mode==PAL3_SCE_PAWNSHOP_MAIN || v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS);
    int invest=!smelt && v->pawnshop_mode==PAL3_SCE_PAWNSHOP_INVEST;
    u32 page=smelt?0u:root?3u:invest?4u:v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL?1u:2u;
    static const char *paths[]={"retail/ui/smelt.p3i","retail/ui/sale.p3i","retail/ui/buy.p3i","retail/ui/pawn.p3i","retail/ui/invest.p3i"};
    if(!d->trade_page.info || d->trade_page_id!=page){
        pal3_asset_unload_image(&d->trade_page);d->trade_page_id=page;
        (void)pal3_asset_load_image(a,&d->trade_page,paths[page]);
    }
    if(!d->trade_buttons.info)(void)pal3_asset_load_image(a,&d->trade_buttons,"retail/ui/buttons.p3i");
    r->ui_reference=0u;if(!root && !invest)pal3_fill_rect(r,0,0,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT,0u);
    r->ui_reference=1u;
    if(d->trade_page.info)pal3_draw_image(r,&d->trade_page,0,0);
    const pal3_image_asset_t *buttons=&d->trade_buttons;
    if(root){
        static const char *names[]={"典 当","收 购","经 营","增 资","聊 天","休 息","陈 列","退 出"};
        u32 level=g->pawnshop_investment/125000u;
        for(u32 row=0;row<8u;++row){u32 index=pal3_trade_menu_order[row];
            int disabled=(index==1u || index==6u) && !level;
            disabled|=index==3u && level<2u;disabled|=index==5u && level<3u;
            disabled|=index==4u && level>=4u;
            int selected=v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS ? index==3u:index==v->subgame_selection;
            pal3_trade_button(r,buttons,0u,selected?1u:0u,69,44+(s32)row*52/5,names[row],disabled?0x7befu:0x1948u);
        }
        if(v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS){
            static const char *labels[]={"经营重点","当期","利率","拆当率"};
            static const char *manage[]={"来者不拒","灵丹妙药","南北杂货","奇珍异宝"};
            static const char *period[]={"长","中","短"},*rate[]={"高","中","低"};
            for(u32 i=0;i<4u;++i)pal3_trade_button(r,buttons,0u,i==v->subgame_selection?1u:0u,106,64+(s32)i*12,labels[i],0x1948u);
            u32 choice=v->subgame_selection,range=choice?3u:4u;
            u32 current=choice==0u?g->pawnshop_manage_type:choice==1u?g->pawnshop_period_type:choice==2u?g->pawnshop_accrual_type:g->pawnshop_unhock_type;
            for(u32 i=0;i<range;++i)pal3_trade_button(r,buttons,0u,i==current?2u:0u,143,64+(s32)i*12,
                choice==0u?manage[i]:choice==1u?period[i]:rate[i],0x1948u);
        }
    }else if(invest){
        static const char *levels[]={"E级","D级","C级","B级","A级"};u32 level=g->pawnshop_investment/125000u;if(level>4u)level=4u;
        pal3_trade_text(r,levels[level],161,35,48,0xff55u);
        pal3_trade_number(r,g->pawnshop_investment,114,51,0xff55u);
        pal3_trade_number(r,g->money,223,51,0xff55u);
        pal3_trade_number(r,g->pawnshop_investment+v->trade_investment,114,67,0xff55u);
        pal3_trade_number(r,g->money>=v->trade_investment?g->money-v->trade_investment:0u,223,67,0xff55u);
        /* Original drag-bar artwork and its 26x28 thumb. */
        if(buttons->info)pal3_draw_image_region(r,buttons,0u,72u,162u,15u,74,86);
        u32 maximum=g->money<500000u-g->pawnshop_investment?g->money:500000u-g->pawnshop_investment;
        u32 position=maximum?v->trade_investment*160u/maximum:0u;
        if(buttons->info)pal3_draw_image_region(r,buttons,192u,72u,10u,11u,74+(s32)position,87);
        pal3_trade_button(r,buttons,1u,0u,84,113,0,0u);pal3_trade_button(r,buttons,2u,0u,160,113,0,0u);
    }else{
        u32 count=smelt?pal3_sce_vm_smelt_recipe_count(a,g):0u;
        if(!smelt)while(pal3_sce_vm_pawnshop_item_id(v,a,g,count))++count;
        u32 first=pal3_trade_first(v,count),visible=pal3_trade_visible(v),selected=0u;
        s32 left=smelt?145:190;
        if(smelt){pal3_trade_text(r,"尸块",145,16,42,0x1948u);pal3_trade_text(r,"数",188,16,16,0x1948u);
            pal3_trade_text(r,"矿石",204,16,42,0x1948u);pal3_trade_text(r,"数",247,16,16,0x1948u);
        }else{pal3_trade_text(r,"名称",191,v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL?36:21,64,0x1948u);
            pal3_trade_text(r,"价格",256,v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL?36:21,25,0x1948u);}
        for(u32 row=0;row<visible && first+row<count;++row){
            u32 ordinal=first+row,id;const pal3_game_item_disk_t *recipe=0;
            if(smelt){recipe=pal3_sce_vm_smelt_recipe(a,g,ordinal);id=recipe?recipe->item_id:0u;}
            else id=pal3_sce_vm_pawnshop_item_id(v,a,g,ordinal);
            const pal3_game_item_disk_t *item=pal3_asset_find_game_item(a,id);
            s32 y=pal3_trade_row_y(v,row),step=pal3_trade_row_y(v,row+1u)-y;
            u16 color=ordinal==v->subgame_selection?0xffffu:0x1948u;
            if(ordinal==v->subgame_selection){pal3_fill_rect(r,left,y,smelt?130:103,step,0x2a94u);selected=recipe?recipe->product_id:id;}
            pal3_trade_text(r,item?pal3_asset_combat_string(a,item->name_offset):"",left,y,smelt?43:64,color);
            if(recipe){const pal3_game_item_disk_t *ore=pal3_asset_find_game_item(a,recipe->ore_id);
                pal3_trade_number(r,pal3_game_inventory_count(g,id),189,y,color);
                pal3_trade_text(r,ore?pal3_asset_combat_string(a,ore->name_offset):"",204,y,43,color);
                pal3_trade_number(r,pal3_game_inventory_count(g,recipe->ore_id),248,y,color);
            }else pal3_trade_number(r,pal3_sce_vm_pawnshop_item_price(v,a,g,ordinal),257,y,color);
        }
        if(!count)pal3_trade_text(r,smelt?"没有可冶炼的材料":"无物品",left,85,105,0x1948u);
        pal3_trade_item_info(r,a,g,d,selected,smelt);
        if(v->trade_confirm && selected){
            const pal3_game_item_disk_t *product=pal3_asset_find_game_item(a,selected);
            pal3_trade_text(r,smelt?"炼成物品":"您确定吗？",smelt?158:197,174,90,0x1948u);
            pal3_trade_text(r,product?pal3_asset_combat_string(a,product->name_offset):"",smelt?158:197,185,105,0x1948u);
            pal3_trade_text(r,"数量",smelt?158:197,200,30,0x1948u);
            pal3_trade_number(r,v->trade_quantity?v->trade_quantity:1u,242,200,0x1948u);
            if(!smelt && v->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL){
                pal3_trade_button(r,buttons,5u,0u,226,196,0,0u);pal3_trade_button(r,buttons,4u,0u,274,196,0,0u);
            }
        }
        pal3_trade_button(r,buttons,1u,0u,smelt?82:120,228,0,0u);
        pal3_trade_button(r,buttons,2u,0u,smelt?201:245,228,0,0u);
        pal3_trade_button(r,buttons,3u,0u,305,219,0,0u);
        if(!smelt){pal3_trade_text(r,"持有金钱",8,216,70,0x1948u);pal3_trade_number(r,g->money,8,227,0x1948u);}
    }
    if(v->subgame_status[0])pal3_trade_text(r,v->subgame_status,105,134,185,0xffdfu);
    r->ui_reference=1u;
}
