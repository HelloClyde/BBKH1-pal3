/* Offline only: exercises the production controllers, renderer and retail data.
 * This isolated fixture must never be installed on a physical H1. */
#include "../../src/renderer.c"
#include "../../src/sce_vm.c"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_renderer_t renderer;
static pal3_platform_t platform;
static pal3_sce_vm_t vm;
static pal3_input_state_t input;
static u16 reference[PAL3_FRAME_PIXELS];
volatile u32 pal3_trade_phase,pal3_trade_result,pal3_trade_checks[16];
#define CHECK(c,n) do{if(!(c)){pal3_trade_result=n;return n;}}while(0)
static void capture(u32 n)
{
    bda_gui_raw_event_t e;pal3_trade_phase=n;
    pal3_platform_present(&platform,renderer.pixels,PAL3_ROTATE_CW);bda_gui_raw_event_fetch(&e);
}
static void draw(u32 n)
{pal3_renderer_front_subgame(&renderer,&assets,&game,&vm);capture(n);}
static int key(u32 action)
{
    bda_memset(&input,0,sizeof(input));input.held=input.pressed=action;
    return pal3_trade_input(&vm,&assets,&game,&input);
}
static int tap(u32 x,u32 y)
{
    bda_memset(&input,0,sizeof(input));pal3_trade_input(&vm,&assets,&game,&input);
    input.pointer_down=1u;input.pointer_x=x;input.pointer_y=y;
    return pal3_trade_input(&vm,&assets,&game,&input);
}
static void begin(u8 subgame)
{
    pal3_sce_vm_init(&vm,0);vm.stack_depth=1u;
    pal3_subgame_begin(&vm,subgame,0,0u,0);
}
static int original_effect_delta(void)
{
    pal3_retail_render_data_t *data=pal3_retail_data(&renderer);
    const pal3_image_asset_t *base=pal3_retail_effect_image(data,&assets,4u,268u);
    const pal3_image_asset_t *delta=pal3_retail_effect_image(data,&assets,4u,272u);
    pal3_image_asset_t original;bda_memset(&original,0,sizeof(original));
    CHECK(base && delta && !pal3_asset_load_image(&assets,&original,"retail/field/effect_4_272.p3i"),135);
    const pal3_pack_section_t *stream=pal3_retail_section(&base->pack,0x2001eu,16u),
        *oq=pal3_retail_section(&original.pack,0x20017u,64u),*fr=pal3_retail_section(&base->pack,0x20016u,8u),
        *ix=pal3_retail_section(&delta->pack,0x2001cu,4u),*ch=pal3_retail_section(&delta->pack,0x2001du,64u);
    CHECK(stream && oq && fr && ix && ch && ix->count==ch->count,136);
    const u32 *s=(const void *)(base->pack.data+stream->offset);CHECK(s[2]==oq->count,136);
    const u32 *indices=(const void *)(delta->pack.data+ix->offset),*frames=(const void *)(base->pack.data+fr->offset);
    const u8 *expected=original.pack.data+oq->offset,*changes=delta->pack.data+ch->offset;
    u32 checked=0u;
    for(u32 i=0;i<fr->count;++i){
        u32 first=frames[i*2u],count=frames[i*2u+1u],cursor=0u,hi=ix->count;
        const u8 *canonical=(const void *)pal3_retail_field_quads(data,&assets,base,i,first,count);CHECK(canonical,140);
        while(cursor<hi){u32 mid=cursor+(hi-cursor)/2u;if(indices[mid]<first)cursor=mid+1u;else hi=mid;}
        for(u32 j=0;j<count;++j){
            const u8 *q=canonical+j*64u;
            if(cursor<ix->count && indices[cursor]==first+j)q=changes+cursor++*64u;
            for(u32 k=0;k<64u;++k)CHECK(q[k]==expected[(first+j)*64u+k],137);
            ++checked;
        }
    }
    CHECK(checked==103645u,138);pal3_trade_checks[4]=checked;
    pal3_asset_unload_image(&original);return 0;
}
int bda_main(void)
{
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(!pal3_asset_bundle_load(&assets),2);CHECK(!pal3_game_init(&game,&assets),3);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),4);
    game.money=600000u;game.pawnshop_investment=375000u;
    begin(PAL3_SCE_SUBGAME_PAWNSHOP);draw(1);
    CHECK(renderer.retail_data && ((pal3_retail_render_data_t *)renderer.retail_data)->trade_page.info,5);
    CHECK(!tap(85,68) && vm.pawnshop_mode==PAL3_SCE_PAWNSHOP_SETTINGS,6);draw(2);
    CHECK(!tap(118,78) && vm.subgame_selection==1u,7);
    CHECK(!tap(154,91) && game.pawnshop_period_type==2u,8);draw(3);
    CHECK(!key(PAL3_ACTION_CANCEL) && vm.pawnshop_mode==PAL3_SCE_PAWNSHOP_MAIN,9);
    CHECK(!tap(85,80) && vm.pawnshop_mode==PAL3_SCE_PAWNSHOP_INVEST,10);draw(4);
    u32 money=game.money,investment=game.pawnshop_investment;
    CHECK(!key(PAL3_ACTION_LEFT) && game.money==money && game.pawnshop_investment==investment,11);
    CHECK(!key(PAL3_ACTION_CANCEL) && game.money==money && game.pawnshop_investment==investment,12);
    CHECK(!tap(85,80),13);vm.trade_investment=125000u;
    CHECK(!key(PAL3_ACTION_CONFIRM) && game.money==money-125000u && game.pawnshop_investment==500000u,14);
    pal3_trade_checks[0]=game.pawnshop_investment;
    const pal3_script_asset_t *shop_script=0;
    CHECK(!pal3_asset_bundle_load_script(&assets,"Q01",&shop_script),130);
    begin(PAL3_SCE_SUBGAME_PAWNSHOP);vm.subgame_script=shop_script;vm.subgame_callback_procedure_id=1297u;
    vm.subgame_selection=7u;CHECK(!pal3_pawnshop_activate(&vm,&assets,&game,1) && vm.stack_depth==1u && vm.state==PAL3_SCE_VM_RUNNING,131);
    begin(PAL3_SCE_SUBGAME_PAWNSHOP);vm.subgame_script=shop_script;vm.subgame_callback_procedure_id=1297u;
    vm.subgame_selection=2u;CHECK(!pal3_pawnshop_activate(&vm,&assets,&game,1) && vm.stack_depth==2u && vm.stack[1].procedure->procedure_id==1297u,132);
    begin(PAL3_SCE_SUBGAME_PAWNSHOP);
    u32 available=0u;
    for(u32 i=0;i<assets.combat.item_count;++i)if(assets.combat.items[i].item_type==1u && assets.combat.items[i].price>1){available=assets.combat.items[i].item_id;break;}
    CHECK(available && !pal3_game_inventory_add(&game,available,5u),15);
    /* Select a real saleable object rather than assuming an ID's category. */
    pal3_pawnshop_set_mode(&vm,PAL3_SCE_PAWNSHOP_SELL);vm.trade_category=255u;
    u32 sale=pal3_sce_vm_pawnshop_item_id(&vm,&assets,&game,0u);CHECK(sale,16);
    CHECK(!pal3_game_inventory_add(&game,sale,4u),17);
    u32 owned=pal3_game_inventory_count(&game,sale),price=pal3_sce_vm_pawnshop_item_price(&vm,&assets,&game,0u);
    money=game.money;CHECK(!tap(205,47) && vm.trade_confirm,18);draw(5);
    CHECK(!key(PAL3_ACTION_RIGHT) && vm.trade_quantity==2u,19);draw(6);
    CHECK(!key(PAL3_ACTION_CANCEL) && game.money==money && pal3_game_inventory_count(&game,sale)==owned,20);
    CHECK(!tap(205,47) && !key(PAL3_ACTION_RIGHT) && !key(PAL3_ACTION_CONFIRM),21);
    CHECK(game.money==money+2u*price && pal3_game_inventory_count(&game,sale)==owned-2u,22);
    pal3_trade_checks[1]=price*2u;
    pal3_pawnshop_build_stock(&vm,&assets,&game,150100u);
    pal3_pawnshop_set_mode(&vm,PAL3_SCE_PAWNSHOP_BUY);CHECK(vm.pawnshop_stock_count,23);
    u32 buy=pal3_sce_vm_pawnshop_item_id(&vm,&assets,&game,0u);
    owned=pal3_game_inventory_count(&game,buy);money=game.money;
    game.money=0u;vm.trade_confirm=1u;CHECK(!key(PAL3_ACTION_CONFIRM) && pal3_game_inventory_count(&game,buy)==owned,24);
    game.money=money;vm.trade_confirm=1u;price=pal3_sce_vm_pawnshop_item_price(&vm,&assets,&game,0u);draw(7);
    CHECK(!key(PAL3_ACTION_CONFIRM) && game.money==money-price && pal3_game_inventory_count(&game,buy)==owned+1u,25);
    CHECK(pal3_sce_vm_pawnshop_item_bought(&vm,&game,0u),26);
    vm.trade_confirm=1u;money=game.money;CHECK(!key(PAL3_ACTION_CONFIRM) && game.money==money,27);
    const pal3_game_item_disk_t *recipe=0;
    for(u32 i=0;i<assets.combat.item_count;++i)if(assets.combat.items[i].item_type==12u &&
        assets.combat.items[i].ore_id && assets.combat.items[i].product_id){recipe=&assets.combat.items[i];break;}
    CHECK(recipe,28);CHECK(!pal3_game_inventory_add(&game,recipe->item_id,3u) && !pal3_game_inventory_add(&game,recipe->ore_id,2u),29);
    begin(PAL3_SCE_SUBGAME_SMELT);CHECK(pal3_sce_vm_smelt_recipe_count(&assets,&game),30);
    CHECK(!tap(161,30) && vm.trade_confirm,31);draw(8);
    u32 bone=pal3_game_inventory_count(&game,recipe->item_id),ore=pal3_game_inventory_count(&game,recipe->ore_id);
    owned=pal3_game_inventory_count(&game,recipe->product_id);
    CHECK(!key(PAL3_ACTION_CANCEL) && pal3_game_inventory_count(&game,recipe->item_id)==bone,32);
    CHECK(!tap(161,30) && !tap(95,230),33);
    CHECK(pal3_game_inventory_count(&game,recipe->item_id)==bone-1u && pal3_game_inventory_count(&game,recipe->ore_id)==ore-1u &&
        pal3_game_inventory_count(&game,recipe->product_id)==owned+1u,34);draw(9);
    CHECK(!pal3_game_inventory_remove(&game,recipe->ore_id,ore-1u) && !pal3_sce_vm_smelt_recipe_count(&assets,&game),133);
    CHECK(!key(PAL3_ACTION_CONFIRM) && pal3_game_inventory_count(&game,recipe->product_id)==owned+1u,134);
    pal3_trade_release(renderer.retail_data);
    /* Native GiveCloth removes the first owned whole entry, writes 0/1/2,
     * and reports a system note. It must never wait for a clothes picker. */
    pal3_sce_vm_init(&vm,0);vm.stack_depth=1u;
    CHECK(!pal3_game_inventory_add(&game,6309u,2u) && !pal3_game_inventory_add(&game,6310u,1u),35);
    pal3_script_procedure_disk_t proc;bda_memset(&proc,0,sizeof(proc));proc.procedure_id=1u;
    vm.stack[0].procedure=&proc;vm.stack[0].local_count=1u;
    pal3_script_instruction_disk_t ins;bda_memset(&ins,0,sizeof(ins));ins.opcode=149u;ins.operands[0]=0u;
    CHECK(pal3_vm_execute(&vm,&vm.stack[0],&ins,&assets,&game,0)==1,36);
    CHECK(vm.state==PAL3_SCE_VM_WAIT_CONFIRM && vm.subgame==PAL3_SCE_SUBGAME_NONE && vm.stack[0].locals[0]==1 &&
        !pal3_game_inventory_count(&game,6309u) && pal3_game_inventory_count(&game,6310u)==1u,37);
    pal3_trade_checks[2]=1u;
    for(u32 id=1u;id<12u;++id){
        CHECK(!pal3_game_role_emote(&game,0,(u16)id),40u+id);
        u16 duration=game.player.emoji_ticks;CHECK(duration==pal3_emote_duration(id),60u+id);
        pal3_clear(&renderer);pal3_draw_role_emote(&renderer,&assets,&assets.actor,0u,256u,assets.scene.info,&game,
            game.player.world_x_q16,game.player.world_z_q16,game.player.world_y,(u16)id,duration);capture(10u+id);
        pal3_retail_render_data_t *d=renderer.retail_data;CHECK(d->emotes[id-1u].info,80u+id);
        u32 pixels=0;for(u32 p=0;p<PAL3_FRAME_PIXELS;++p)if(renderer.pixels[p])++pixels;
        CHECK(pixels>2u,100u+id);
    }
    CHECK(!pal3_game_role_emote(&game,0,12u) && !game.player.emoji_ticks,120);
    const pal3_scn_node_disk_t *nodes=assets.scene.nodes;u32 node_count=assets.scene.node_count;
    const pal3_scene_pickup_disk_t *pickups=assets.scene.pickups;u32 pickup_count=assets.scene.pickup_count;
    pal3_scene_pickup_disk_t pickup={0u,1u};assets.scene.pickups=&pickup;assets.scene.pickup_count=1u;
    pal3_scn_node_disk_t node;bda_memset(&node,0,sizeof(node));node.node_type=24u;node.index=0u;
    node.position_x_q16=game.player.world_x_q16+200*65536;node.position_y_q16=(s32)game.player.world_y*65536;
    node.position_z_q16=game.player.world_z_q16+100*65536;node.nav_layer=game.player.nav_layer;
    assets.scene.nodes=&node;assets.scene.node_count=1u;game.pickup_taken_words[0]=0u;
    CHECK(!pal3_game_inventory_add(&game,6407u,2u),121);
    owned=pal3_game_inventory_count(&game,6407u);pal3_camera_state_t saved;
    CHECK(!pal3_game_camera_push(&game),126);saved=game.camera_stack[game.camera_stack_depth-1u];CHECK(!pal3_game_camera_pop(&game),127);
    CHECK(pal3_game_item_use_outside(&game,&assets,6407u,0u)==PAL3_OUTSIDE_ITEM_OK && game.treasure_hint_ticks>30u,122);
    u32 ticks=game.treasure_hint_ticks;s32 px=game.player.world_x_q16,pz=game.player.world_z_q16;
    bda_memset(&input,0,sizeof(input));input.held=input.pressed=PAL3_ACTION_RIGHT;
    for(u32 i=0;i<ticks;++i)pal3_game_update(&game,&assets,&input);
    pal3_camera_state_t after;CHECK(!pal3_game_camera_push(&game),128);after=game.camera_stack[game.camera_stack_depth-1u];CHECK(!pal3_game_camera_pop(&game),129);
    CHECK(!game.treasure_hint_ticks && !game.treasure_hint_object && game.player.world_x_q16==px && game.player.world_z_q16==pz,123);
    for(u32 i=0;i<sizeof(saved);++i)CHECK(((const u8 *)&saved)[i]==((const u8 *)&after)[i],124);
    CHECK(pal3_game_inventory_count(&game,6407u)==owned-1u,124);
    game.objects[0].disabled=1u;
    CHECK(pal3_game_item_use_outside(&game,&assets,6407u,0u)==PAL3_OUTSIDE_ITEM_NO_EFFECT && pal3_game_inventory_count(&game,6407u)==owned-1u,125);
    assets.scene.nodes=nodes;assets.scene.node_count=node_count;
    assets.scene.pickups=pickups;assets.scene.pickup_count=pickup_count;pal3_trade_checks[3]=ticks;
    CHECK(!original_effect_delta(),139);
    pal3_renderer_shutdown(&renderer);pal3_asset_bundle_unload(&assets);
    pal3_game_ui_release();pal3_platform_shutdown(&platform);pal3_trade_result=0x600du;return 0;
}
