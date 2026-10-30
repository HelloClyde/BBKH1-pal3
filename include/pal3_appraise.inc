/* Retail appraisal state machine. The five genuine/fake meshes and DFT
 * descriptions are private assets; no answer text substitutes for the models.
 * Reference: retail 0x527130 (random sides), 0x527230 (three magnifiers),
 * 0x5273d0/0x527510 (feedback/queue), 0x527610 (results). */
u32 pal3_sce_vm_appraise_score(const pal3_sce_vm_t *vm)
{
    const pal3_appraise_state_t *a=&vm->appraise;
    u32 score=80u;
    for(u32 i=0;i<5u;++i)if(a->correct_mask&(1u<<i))score=(score+i*10u)*2u;
    return score+(u32)a->glasses*40u;
}

static void pal3_appraise_question(pal3_sce_vm_t *vm,u32 question)
{
    vm->subgame_question=(u8)question;
    vm->subgame_selection=0u;vm->appraise.selected_side=0u;
    vm->appraise.yaw=0u;vm->appraise.pitch=0;
    /* CEffQueue randomizes the genuine object's left/right position every
     * time a remaining pair is selected. */
    vm->rng_state=vm->rng_state*1664525u+1013904223u;
    vm->appraise.genuine_sides=(u8)((vm->appraise.genuine_sides&~(1u<<question))|
        (((vm->rng_state>>30)&1u)<<question));
}

static void pal3_appraise_submit(pal3_sce_vm_t *vm)
{
    u32 bit=1u<<vm->subgame_question;
    u32 real=(vm->appraise.genuine_sides>>vm->subgame_question)&1u;
    vm->appraise.done_mask|=(u8)bit;
    vm->appraise.feedback=vm->appraise.selected_side==real?1u:2u;
    if(vm->appraise.feedback==1u){vm->appraise.correct_mask|=(u8)bit;++vm->subgame_correct;}
    vm->appraise.phase=2u;vm->appraise.zoom=0u;vm->appraise.glass_armed=0u;
}

static int pal3_appraise_input(pal3_sce_vm_t *vm,pal3_game_t *game,
    const pal3_input_state_t *input)
{
    pal3_appraise_state_t *a=&vm->appraise;
    s32 x=(s32)input->pointer_x*5/2,y=(s32)input->pointer_y*5/2;
    int tap=input->pointer_down && !vm->subgame_touch_latched;
    int confirm=(input->pressed&PAL3_ACTION_CONFIRM)!=0;
    int cancel=(input->pressed&PAL3_ACTION_CANCEL)!=0;
    if(!input->pointer_down){vm->subgame_touch_latched=0u;a->dragging=0u;}
    if(tap)vm->subgame_touch_latched=1u;
    if(a->phase==1u && !a->zoom){
        if(a->ticks_left)--a->ticks_left;
        if(!a->ticks_left){a->phase=3u;vm->appraise_result=0u;}
    }
    if(a->zoom){
        if(cancel || confirm){a->zoom=0u;a->dragging=0u;return 0;}
        if(input->held&PAL3_ACTION_LEFT)a->yaw-=768u;
        if(input->held&PAL3_ACTION_RIGHT)a->yaw+=768u;
        if(input->held&PAL3_ACTION_UP)a->pitch-=512;
        if(input->held&PAL3_ACTION_DOWN)a->pitch+=512;
        if(input->pointer_down){
            if(a->dragging){a->yaw+=(s32)(x-a->drag_x)*96;a->pitch+=(y-a->drag_y)*96;}
            a->drag_x=(s16)x;a->drag_y=(s16)y;a->dragging=1u;
        }
        if(a->pitch < -16384)a->pitch=-16384;
        if(a->pitch > 16384)a->pitch=16384;
        return 0;
    }
    if(cancel && a->phase!=3u){vm->appraise_result=0u;return pal3_subgame_finish(vm,0,0);}
    if(a->phase==2u){
        if(confirm || tap){
            if(a->done_mask==31u){a->phase=3u;vm->appraise_result=1u;}
            else {
                u32 next=vm->subgame_question;
                do{next=(next+1u)%5u;}while(a->done_mask&(1u<<next));
                pal3_appraise_question(vm,next);a->phase=1u;
            }
        }
        return 0;
    }
    if(a->phase==3u){
        if(confirm || tap || cancel){
            if(vm->subgame_script)for(u32 i=0;i<5u;++i)
                if(a->correct_mask&(1u<<i))pal3_game_inventory_add(game,6301u+i,1u);
            pal3_log_u32(PAL3_LOG_SCE "APPRAISE_RESULT=",vm->appraise_result);
            return pal3_subgame_finish(vm,0,0);
        }
        return 0;
    }
    if(a->phase==0u){
        if(input->pressed&(PAL3_ACTION_LEFT|PAL3_ACTION_UP))vm->subgame_question=(vm->subgame_question+4u)%5u;
        if(input->pressed&(PAL3_ACTION_RIGHT|PAL3_ACTION_DOWN))vm->subgame_question=(vm->subgame_question+1u)%5u;
        if(tap && y>=180 && y<530){
            u32 n=y<330?(x<400?0u:1u):(x<295?2u:x<505?3u:4u);
            vm->subgame_question=(u8)n;a->zoom=1u;a->yaw=0u;a->pitch=0;
        }
        if(confirm || (tap && x>=338 && x<454 && y>=550)){
            a->phase=1u;pal3_appraise_question(vm,0u);
        }
        return 0;
    }
    if(input->pressed&PAL3_ACTION_UP){
        u32 next=vm->subgame_question;
        do{next=(next+1u)%5u;}while(a->done_mask&(1u<<next));
        pal3_appraise_question(vm,next);
    }
    if(input->pressed&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT))a->selected_side^=1u;
    if(input->pressed&PAL3_ACTION_DOWN)a->glass_armed^=1u;
    if(tap && y>=162 && y<208 && x>=120 && x<320){
        u32 q=(u32)(x-120)/40u;
        if(!(a->done_mask&(1u<<q)))pal3_appraise_question(vm,q);
    }else if(tap && y>=145 && y<211 && x>=550 && x<600){
        if(a->glasses)a->glass_armed^=1u;
    }else if(tap && y>=240 && y<535 && x>=120 && x<690){
        a->selected_side=x<400?0u:1u;
        if(a->glass_armed && a->glasses){a->zoom=(u8)(a->selected_side+1u);--a->glasses;a->glass_armed=0u;}
    }else if(tap && y>=545 && y<573){
        if(x>=213 && x<307)a->selected_side=0u;
        if(x>=507 && x<601)a->selected_side=1u;
    }else if(tap && x>=350 && x<455 && y>=573)confirm=1;
    if(confirm){
        if(a->glass_armed && a->glasses){a->zoom=(u8)(a->selected_side+1u);--a->glasses;a->glass_armed=0u;}
        else pal3_appraise_submit(vm);
    }
    vm->subgame_selection=a->selected_side;
    return 0;
}
