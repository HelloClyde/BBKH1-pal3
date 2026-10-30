/* Retail KillFly: one ordinary fly, or a 10% three-fly round with one gold.
 * Positions and the swatter hit rectangle retain the original 800x600 units.
 * Reference: 0x52aab0 (round), 0x529e40 (flight), 0x52aa50 (settlement).
 * Fixed Q8 math replaces the native per-frame floats; two 60Hz steps per tick. */
static void pal3_kill_fly_begin(pal3_sce_vm_t *vm,pal3_game_t *game)
{
    pal3_party_member_state_t *role=pal3_game_party_member(game,101u);
    bda_memset(vm->kill_fly_targets,0,sizeof(vm->kill_fly_targets));
    vm->kill_fly_ticks=0u;vm->kill_fly_reward=0u;vm->kill_fly_hits=0u;
    vm->kill_fly_misses=0u;vm->kill_fly_cursor_x=160;vm->kill_fly_cursor_y=120;
    vm->kill_fly_net_ticks=0u;vm->kill_fly_touch_latched=1u;vm->kill_fly_reserved=0u;
    /* Native x87 multiplies by binary32 0.01 then truncates. Preserve its
     * exact integer boundary behavior, including 200 HP -> 1 HP. */
    vm->kill_fly_hp_cost=role && role->current_hp>0?
        (u32)(((unsigned long long)(u32)role->current_hp*10737418u)>>30):0u;
    if(role && role->current_hp>0 && !vm->kill_fly_hp_cost)vm->kill_fly_hp_cost=1u;
    vm->kill_fly_count=pal3_vm_random_u32(vm)%1024u<102u?3u:1u;
    for(u32 i=0;i<vm->kill_fly_count;++i){
        pal3_sce_kill_fly_target_t *t=&vm->kill_fly_targets[i];
        t->x=160;t->y=120;t->world_x_q8=400*256;t->world_y_q8=300*256;
        t->goal_x_q8=t->world_x_q8;t->goal_y_q8=t->world_y_q8;t->retarget=1u;
        t->speed_q8=(s16)((2u+pal3_vm_random_u32(vm)%12u)*256u/10u);
        t->kind=vm->kill_fly_count==3u && i==0u?2u:1u;
        t->reward=(u16)(t->kind==2u?100u+pal3_vm_random_u32(vm)%100u:1u+pal3_vm_random_u32(vm)%20u);
        if(t->kind==2u)t->speed_q8=(s16)((s32)t->speed_q8*8/5);
    }
}

static int pal3_kill_fly_swat(pal3_sce_vm_t *vm,pal3_game_t *game,int touch)
{
    s32 x=(s32)vm->kill_fly_cursor_x*5/2-32;
    s32 y=(s32)vm->kill_fly_cursor_y*5/2-29;
    u32 hit=0u;(void)game;(void)touch;vm->kill_fly_net_ticks=3u;
    /* Retail uses the upper-left 45x45 region of the 64x58 swatter. All
     * overlapping flies can be struck by the same click. No miss HP loss. */
    for(u32 i=0;i<vm->kill_fly_count;++i){
        pal3_sce_kill_fly_target_t *t=&vm->kill_fly_targets[i];
        s32 tx=(t->world_x_q8>>8)-16,ty=(t->world_y_q8>>8)-16;
        if((t->kind==1u || t->kind==2u) && x<tx+32 && x+45>tx && y<ty+32 && y+45>ty){
            t->kind=3u;t->speed_q8=77;t->fall_fraction=0u;++vm->kill_fly_hits;hit=1u;
        }
    }
    if(!hit)++vm->kill_fly_misses;
    return 0;
}

static void pal3_kill_fly_move_targets(pal3_sce_vm_t *vm)
{
    u32 active=0u;
    for(u32 i=0;i<vm->kill_fly_count;++i){
        pal3_sce_kill_fly_target_t *t=&vm->kill_fly_targets[i];
        if(!t->kind)continue;
        for(u32 step=0;step<2u && t->kind;++step){
            if(t->kind==3u){
                t->world_y_q8+=t->speed_q8;t->speed_q8+=2;t->fall_fraction+=56u;
                if(t->fall_fraction>=100u){++t->speed_q8;t->fall_fraction-=100u;}
                if(t->world_y_q8>=544*256){vm->kill_fly_reward+=t->reward;t->kind=0u;}
            }else if(t->retarget){
                t->goal_x_q8=(s32)(pal3_vm_random_u32(vm)%800u)*256;
                t->goal_y_q8=(s32)(pal3_vm_random_u32(vm)%600u)*256;t->retarget=0u;
            }else{
                s32 d=t->goal_x_q8-t->world_x_q8;
                if(d){
                    s32 n=d<0?-t->speed_q8:t->speed_q8;
                    if(d>-t->speed_q8 && d<t->speed_q8)t->world_x_q8=t->goal_x_q8;
                    else t->world_x_q8+=n;
                    if(t->world_x_q8<=28*256 || t->world_x_q8>=772*256)++t->edge_count;
                }
                if(t->edge_count<2u){
                    d=t->goal_y_q8-t->world_y_q8;
                    if(d){
                        s32 n=d<0?-t->speed_q8:t->speed_q8;
                        if(d>-t->speed_q8 && d<t->speed_q8)t->world_y_q8=t->goal_y_q8;
                        else t->world_y_q8+=n;
                        if(t->world_y_q8<=28*256 || t->world_y_q8>=572*256)++t->edge_count;
                    }
                }
                if(t->edge_count>1u)t->kind=0u;
                else if(t->world_x_q8==t->goal_x_q8 && t->world_y_q8==t->goal_y_q8)t->retarget=1u;
            }
        }
        t->x=(s16)(t->world_x_q8*2/(5*256));t->y=(s16)(t->world_y_q8*2/(5*256));
        if(t->kind)++active;
    }
    if(!active)vm->kill_fly_reserved=1u;
}

static void pal3_kill_fly_complete(pal3_sce_vm_t *vm,pal3_game_t *game,int cancelled)
{
    pal3_party_member_state_t *role=pal3_game_party_member(game,101u);
    (void)pal3_game_money_add(game,(s32)vm->kill_fly_reward);
    if(role){role->current_hp-=(s32)vm->kill_fly_hp_cost;if(role->current_hp<1)role->current_hp=1;}
    pal3_log_text(cancelled?PAL3_LOG_SCE "KILL_FLY=EARLY_COMPLETE":PAL3_LOG_SCE "KILL_FLY=COMPLETE");
    pal3_log_u32(PAL3_LOG_SCE_KILL_FLY "REWARD=",vm->kill_fly_reward);
    pal3_log_u32(PAL3_LOG_SCE_KILL_FLY "HP_COST=",vm->kill_fly_hp_cost);
    vm->state=PAL3_SCE_VM_RUNNING;
}

static void pal3_kill_fly_input(pal3_sce_vm_t *vm,pal3_game_t *game,const pal3_input_state_t *input)
{
    pal3_kill_fly_move_targets(vm);++vm->kill_fly_ticks;
    if(vm->kill_fly_net_ticks)--vm->kill_fly_net_ticks;
    if(!input)return;
    int tap=input->pointer_down && !vm->kill_fly_touch_latched;
    if(!input->pointer_down)vm->kill_fly_touch_latched=0u;
    else vm->kill_fly_touch_latched=1u;
    if(input->pressed&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)){
        pal3_kill_fly_complete(vm,game,1);return;
    }
    if(vm->kill_fly_reserved){
        if(tap || (input->pressed&PAL3_ACTION_CONFIRM))pal3_kill_fly_complete(vm,game,0);
        return;
    }
    if(input->held&PAL3_ACTION_LEFT)vm->kill_fly_cursor_x-=3;
    if(input->held&PAL3_ACTION_RIGHT)vm->kill_fly_cursor_x+=3;
    if(input->held&PAL3_ACTION_UP)vm->kill_fly_cursor_y-=3;
    if(input->held&PAL3_ACTION_DOWN)vm->kill_fly_cursor_y+=3;
    if(input->pointer_down){vm->kill_fly_cursor_x=(s16)input->pointer_x;vm->kill_fly_cursor_y=(s16)input->pointer_y;}
    if(vm->kill_fly_cursor_x<0)vm->kill_fly_cursor_x=0;
    if(vm->kill_fly_cursor_x>319)vm->kill_fly_cursor_x=319;
    if(vm->kill_fly_cursor_y<0)vm->kill_fly_cursor_y=0;
    if(vm->kill_fly_cursor_y>239)vm->kill_fly_cursor_y=239;
    if(tap || (input->pressed&PAL3_ACTION_CONFIRM))pal3_kill_fly_swat(vm,game,tap);
}
