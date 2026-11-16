/* Retail presentation resources are loaded on demand from indexed banks. */
#include "pal3_emote.h"
typedef struct __attribute__((packed)) pal3_field_node {u16 object,kind;u32 variant;} pal3_field_node_t;
typedef struct __attribute__((packed)) pal3_field_clip {u32 kind,variant,first,count;} pal3_field_clip_t;
typedef struct pal3_retail_render_data {
    pal3_image_asset_t sky[6];
    u32 sky_id;
    u8 sky_ready;
    u8 mini_ready;
    pal3_image_asset_t mini[20];
    pal3_image_asset_t emotes[11];
    pal3_image_asset_t trade_page,trade_buttons,trade_model;
    u32 trade_page_id,trade_item_id;
    pal3_image_asset_t scene_visual,field[16];
    pal3_image_asset_t field_chunks[2];
    u32 field_chunk_keys[2],field_chunk_ages[2],field_chunk_tick;
    const u8 *scene_owner;
    u32 scene_crc,field_count,field_keys[16];
    u32 field_started[PAL3_MAX_SCENE_OBJECTS];
    u8 field_active[PAL3_MAX_SCENE_OBJECTS];
    pal3_scene_asset_t overlay;
    pal3_scene_info_t overlay_info;
    void *overlay_geometry;
    pal3_scene_asset_t camp_scene;
    void *camp_geometry;
    pal3_game_t *camp_game;
    u16 *camp_backdrop;
    u32 camp_backdrop_direction;
    u32 mini_failed;
} pal3_retail_render_data_t;

static pal3_retail_render_data_t *pal3_retail_data(pal3_renderer_t *renderer)
{
    if(!renderer->retail_data) {
        renderer->retail_data=pal3_memory_alloc(sizeof(pal3_retail_render_data_t));
        if(renderer->retail_data)bda_memset(renderer->retail_data,0,sizeof(pal3_retail_render_data_t));
    }
    return renderer->retail_data;
}

static void pal3_draw_role_emote(pal3_renderer_t *r,
    const pal3_asset_bundle_t *assets,const pal3_actor_asset_t *actor,
    u32 animation_frame,u16 scale_q8,const pal3_scene_info_t *scene,
    const pal3_game_t *game,s32 x,s32 z,s16 y,u16 id,u16 remaining)
{
    pal3_raster_vertex_t p;
    u16 duration=pal3_emote_duration(id);
    if(!duration || !remaining || !actor || !actor->info || !actor->frames)return;
    const pal3_vec3_disk_t *frame=actor->frames+
        (animation_frame%actor->info->frame_count)*actor->info->vertex_count;
    s32 top=0;
    for(u32 i=0;i<actor->info->vertex_count;++i)if(frame[i].y>top)top=frame[i].y;
    top=top*(s32)scale_q8/256+(s32)y;
    if(id==7u)top-=20; /* Retail sweat runs down beside the head. */
    if(!pal3_project_world_point(scene,game,x>>16,top,z>>16,&p))return;
    pal3_retail_render_data_t *data=pal3_retail_data(r);
    if(!data)return;
    pal3_image_asset_t *im=&data->emotes[id-1u];
    if(!im->info){
        char path[]="retail/ui/emote01.p3i";
        path[15]=(char)('0'+id/10u);path[16]=(char)('0'+id%10u);
        if(pal3_asset_load_image(assets,im,path)!=PAL3_ASSET_OK)return;
    }
    u32 count=pal3_emote_specs[id].frames;
    u32 w=im->info->width/count,h=im->info->height;
    u32 elapsed=remaining<duration ? (u32)duration-remaining : 0u;
    u8 reference=r->ui_reference;r->ui_reference=0u;
    pal3_draw_image_region(r,im,(elapsed/6u%count)*w,0u,w,h,p.x-(s32)w/2,p.y-(s32)h);
    r->ui_reference=reference;
}

static const pal3_image_asset_t *pal3_retail_mini_image(pal3_renderer_t *r,
    const pal3_asset_bundle_t *assets,u32 slot,const char *path)
{
    pal3_retail_render_data_t *data=pal3_retail_data(r);
    if(!data || slot>=20u)return 0;
    pal3_image_asset_t *image=&data->mini[slot];
    if(!image->info){
        pal3_asset_result_t result=pal3_asset_load_image(assets,image,path);
        if(result!=PAL3_ASSET_OK){
            if(!(data->mini_failed&(1u<<slot))){
                pal3_log_text(path);pal3_log_u32("RETAIL_IMAGE_LOAD_ERROR=",(u32)result);
                data->mini_failed|=1u<<slot;
            }
            return 0;
        }
        data->mini_failed&=~(1u<<slot);
    }
    return image;
}

static s32 pal3_ui_sine(u32 phase);
static const pal3_pack_section_t *pal3_retail_section(const pal3_pack_t *,u32,u32);
static const pal3_image_asset_t *pal3_retail_effect_image(pal3_retail_render_data_t *,const pal3_asset_bundle_t *,u32,u32);
static int pal3_draw_retail_camp_scene(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,const pal3_sce_vm_t *vm)
{
    pal3_retail_render_data_t *data=pal3_retail_data(r);
    const pal3_image_asset_t *image=pal3_retail_mini_image(r,assets,19u,"retail/mini/encamp_scene.p3i");
    if(!data || !image)return 0;
    if(!data->camp_game){
        const pal3_pack_t *p=&image->pack;
        const pal3_pack_section_t *info=pal3_retail_section(p,PAL3_SECTION_SCENE_INFO,32u);
        const pal3_pack_section_t *tri=pal3_retail_section(p,PAL3_SECTION_SCENE_TRIANGLES,44u);
        const pal3_pack_section_t *tex=pal3_retail_section(p,PAL3_SECTION_SCENE_TEXTURES,32768u);
        const pal3_pack_section_t *sec=pal3_retail_section(p,PAL3_SECTION_SCENE_SECTORS,24u);
        const pal3_pack_section_t *ani=pal3_retail_section(p,PAL3_SECTION_SCENE_OBJECT_ANIMATIONS,24u);
        const pal3_pack_section_t *verts=pal3_retail_section(p,PAL3_SECTION_SCENE_OBJECT_ANIMATION_VERTICES,6u);
        if(!info || !info->count || !tri || !tex || !sec || !ani || !verts)return 0;
        const pal3_scene_info_t *si=(const void *)(p->data+info->offset);
        if(si->triangle_count!=tri->count || si->texture_count!=tex->count || tex->count>255u ||
            si->texture_width!=128u || si->texture_height!=128u)return 0;
        const pal3_scene_sector_disk_t *ss=(const void *)(p->data+sec->offset);
        for(u32 i=0;i<sec->count;++i)if(ss[i].first_triangle>tri->count || ss[i].triangle_count>tri->count-ss[i].first_triangle ||
            (ss[i].object_id!=PAL3_NO_OBJECT_ID && ss[i].object_id>=PAL3_MAX_SCENE_OBJECTS))return 0;
        const pal3_scene_object_animation_disk_t *aa=(const void *)(p->data+ani->offset);
        for(u32 i=0;i<ani->count;++i)if(!aa[i].frame_count || aa[i].object_id>=PAL3_MAX_SCENE_OBJECTS || aa[i].first_triangle>tri->count ||
            aa[i].triangle_count>tri->count-aa[i].first_triangle || aa[i].first_vertex>verts->count || aa[i].vertex_count>verts->count-aa[i].first_vertex ||
            aa[i].vertex_count!=(u32)aa[i].frame_count*aa[i].triangle_count*3u)return 0;
        data->camp_game=pal3_memory_alloc(sizeof(pal3_game_t));
        if(!data->camp_game)return 0;
        bda_memset(data->camp_game,0,sizeof(pal3_game_t));
        pal3_scene_asset_t *s=&data->camp_scene;s->pack=*p;s->info=(const void *)(p->data+info->offset);
        s->triangles=(const void *)(p->data+tri->offset);s->textures=(const void *)(p->data+tex->offset);
        s->sectors=(const void *)(p->data+sec->offset);s->sector_count=sec->count;
        s->object_animations=(const void *)(p->data+ani->offset);s->object_animation_count=ani->count;
        s->object_animation_vertices=(const void *)(p->data+verts->offset);s->object_animation_vertex_count=verts->count;
        /* EncampMgr camera, evaluated by original 0x47c830 at yaw603,pitch-12.
         * H1 uses the same world units and a native 480x272 projection. */
        pal3_game_t *c=data->camp_game;c->camera_mode=PAL3_CAMERA_SCRIPT;
        c->camera_eye_x_q16=39981884;c->camera_eye_y_q16=10848631;c->camera_eye_z_q16=-20371792;
        c->camera_right_x_q15=-14876;c->camera_right_y_q15=0;c->camera_right_z_q15=-29196;
        c->camera_up_x_q15=-6070;c->camera_up_y_q15=32051;c->camera_up_z_q15=3093;
        c->camera_forward_x_q15=-28558;c->camera_forward_y_q15=-6813;c->camera_forward_z_q15=14551;
    }
    if(!data->camp_scene.info)return 0;
    pal3_game_t *c=data->camp_game;c->logic_ticks=game->logic_ticks;
    for(u32 i=0;i<5u;++i){
        c->objects[i].disabled=!pal3_game_team_member_in_team(game,i);
        const pal3_scene_object_animation_disk_t *a=pal3_asset_find_object_animation(&data->camp_scene,(u16)i);
        if(a && a->duration_ticks){c->objects[i].animation_duration_ticks=a->duration_ticks;
            c->objects[i].animation_elapsed_ticks=game->logic_ticks%a->duration_ticks;}
    }
    for(u32 i=0;i<4u;++i)c->objects[10u+i].disabled=i!=(vm->encamp_direction&3u);
    void *base=r->map_geometry;r->map_geometry=data->camp_geometry;
    pal3_render_metrics_t metrics;bda_memset(&metrics,0,sizeof(metrics));
    const u32 count=PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT;
    if(!data->camp_backdrop){
        data->camp_backdrop=pal3_memory_alloc(count*4u);
        data->camp_backdrop_direction=0xffffffffu;
    }
    if(data->camp_backdrop){
        if(data->camp_backdrop_direction!=(vm->encamp_direction&3u)){
            pal3_clear_scene(r,&data->camp_scene);
            pal3_draw_map_subset(r,&data->camp_scene,c,&metrics,1u);
            bda_memcpy(data->camp_backdrop,r->pixels,count*2u);
            bda_memcpy(data->camp_backdrop+count,r->depth,count*2u);
            data->camp_backdrop_direction=vm->encamp_direction&3u;
        }else{
            bda_memcpy(r->pixels,data->camp_backdrop,count*2u);
            bda_memcpy(r->depth,data->camp_backdrop+count,count*2u);
        }
        pal3_draw_map_subset(r,&data->camp_scene,c,&metrics,2u);
    }else{
        pal3_clear_scene(r,&data->camp_scene);pal3_draw_map(r,&data->camp_scene,c,&metrics);
    }
    data->camp_geometry=r->map_geometry;r->map_geometry=base;
    const pal3_image_asset_t *fire=pal3_retail_effect_image(data,assets,3u,3u);
    if(fire){
        const pal3_pack_t *p=&fire->pack;
        const pal3_pack_section_t *frames=pal3_retail_section(p,0x20016u,8u),*quads=pal3_retail_section(p,0x20017u,64u);
        const pal3_pack_section_t *tex=pal3_retail_section(p,0x20018u,24u),*pixels=pal3_retail_section(p,0x20019u,2u),*alpha=pal3_retail_section(p,0x2001au,1u);
        if(frames && frames->count && quads && tex && pixels && alpha){
            const u32 *frame=(const void *)(p->data+frames->offset+(game->logic_ticks%frames->count)*8u);
            if(frame[0]<=quads->count && frame[1]<=quads->count-frame[0]){
                pal3_accel_camera_t camera;pal3_camera_build(c,&camera);pal3_effect_camera_t effect;
                for(u32 i=0;i<3u;++i)effect.eye_q4[i]=camera.eye[i]*16;
                for(u32 i=0;i<9u;++i)effect.basis_q15[i]=camera.basis[i];
                effect.focal=data->camp_scene.info->focal_length;effect.center_y=data->camp_scene.info->screen_center_y;
                const pal3_performance_quad_t *qs=(const void *)(p->data+quads->offset+frame[0]*64u);
                const pal3_performance_texture_t *ts=(const void *)(p->data+tex->offset);
                for(u32 n=0;n<frame[1];++n){pal3_performance_quad_t q=qs[n];if(q.texture>=tex->count)continue;
                    for(u32 k=0;k<4u;++k){q.xyz_q4[k*3]-=42;q.xyz_q4[k*3+1]+=125;q.xyz_q4[k*3+2]-=3792;}
                    pal3_renderer_effect_quad(r,&effect,&q,&ts[q.texture],(const void *)(p->data+pixels->offset),p->data+alpha->offset);
                }
            }
        }
    }
    return 1;
}
static void pal3_draw_retail_encamp(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,const pal3_sce_vm_t *vm)
{
    const pal3_image_asset_t *ui=pal3_retail_mini_image(r,assets,17u,"retail/mini/encamp_ui.p3i");
    const pal3_image_asset_t *bg=pal3_retail_mini_image(r,assets,18u,"retail/mini/encamp_background.p3i");
    if(!ui || !bg)return;
    r->ui_reference=0u;pal3_fill_rect(r,0,0,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT,0u);r->ui_reference=1u;
    if(!pal3_draw_retail_camp_scene(r,assets,game,vm))pal3_draw_image(r,bg,0,0);
    if(vm->encamp_phase==0u){
        pal3_draw_image_region(r,ui,0u,205u,220u,102u,50,69);
        const pal3_pack_section_t *text=pal3_retail_section(&ui->pack,PAL3_SECTION_STRINGS,1u);
        if(text && text->count && ui->pack.data[text->offset+text->size-1u]==0u){
            const char *p=(const char *)ui->pack.data+text->offset;s32 x=pal3_ui_x(77),y=pal3_ui_y(88),left=x;
            r->ui_reference=0u;
            while(*p && y<pal3_ui_y(151)){
                u32 cp=pal3_ui_text_next(&p);s32 advance=pal3_ui_text_advance(cp,1u);
                if(x+advance>pal3_ui_x(243)){x=left;y+=10;}
                pal3_draw_font_glyph(r,pal3_ui_text_font(1u),x,y,cp,0xffdfu);x+=advance;
            }
            r->ui_reference=1u;
        }
        pal3_draw_utf8_line(r,&assets->font,"点击或Z入梦",110,178,0xffe0u);
        return;
    }
    pal3_draw_image_region(r,ui,0u,0u,167u,167u,80,64);
    static const s16 xy[4][2]={{148,64},{81,134},{148,198},{215,134}};
    for(u32 i=0;i<4u;++i)if(vm->encamp_heads[i]<5u)pal3_draw_image_region(r,ui,
        vm->encamp_heads[i]*31u,170u,31u,31u,xy[i][0],xy[i][1]);
    /* Original 48x192 textured pointer, rotated about its centre. */
    s32 cx=pal3_ui_x(163),cy=pal3_ui_y(147),radius=pal3_ui_y(41);
    s32 sine=pal3_ui_sine(vm->encamp_angle),cosine=pal3_ui_sine(vm->encamp_angle+16384u);
    for(s32 dy=-radius;dy<=radius;++dy)for(s32 dx=-radius;dx<=radius;++dx){
        s32 x=cx+dx,y=cy+dy;
        if(x<0 || y<0 || x>=(s32)PAL3_LOGICAL_WIDTH || y>=(s32)PAL3_LOGICAL_HEIGHT)continue;
        s32 rx=(dx*cosine+dy*sine)/32768,ry=(-dx*sine+dy*cosine)/32768;
        s32 sx=rx*240/(s32)PAL3_LOGICAL_HEIGHT+9,sy=ry*240/(s32)PAL3_LOGICAL_HEIGHT+38;
        if(sx<0 || sy<0 || sx>=19 || sy>=77)continue;
        u32 at=(u32)sy*ui->info->width+170u+(u32)sx;
        if(ui->alpha[at]>=128u)r->pixels[(u32)y*PAL3_LOGICAL_WIDTH+(u32)x]=ui->pixels[at];
    }
    if(vm->encamp_phase==1u){
        pal3_draw_utf8_line(r,&assets->font,vm->encamp_stopping?"转盘减速中":"点击转盘或Z醒来",100,16,0xffe0u);
    }else {
        const pal3_image_asset_t *note=pal3_retail_mini_image(r,assets,16u,"retail/mini/note.p3i");
        if(note)pal3_draw_image(r,note,50,15);
        pal3_draw_utf8_line(r,&assets->font,"全队精恢复",88,36,0xffffu);
        pal3_draw_metric(r,206,40,"",vm->encamp_recovery_percent);
        if(vm->encamp_match_role<5u){
            static const char *const names[]={"景天","雪见","龙葵","紫萱","长卿"};
            pal3_draw_utf8_line(r,&assets->font,names[vm->encamp_match_role],88,61,0xffe0u);
            pal3_draw_utf8_line(r,&assets->font,vm->encamp_match_role==0u || vm->encamp_match_role==4u?
                "精气神全满":"好感增加10",132,61,0xffe0u);
        }
        pal3_draw_utf8_line(r,&assets->font,"Z或点击返回",110,97,0xffffu);
    }
    (void)game;
}

static void pal3_draw_retail_kill_fly(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_sce_vm_t *vm)
{
    const pal3_image_asset_t *im=pal3_retail_mini_image(r,assets,15u,"retail/mini/killfly.p3i");
    if(!im)return;
    for(u32 i=0;i<vm->kill_fly_count;++i){
        const pal3_sce_kill_fly_target_t *t=&vm->kill_fly_targets[i];
        if(!t->kind)continue;
        pal3_draw_image_region(r,im,(t->kind==2u?13u:t->kind==3u?26u:0u),52u,13u,13u,t->x-6,t->y-6);
    }
    if(!vm->kill_fly_reserved)pal3_draw_image_region(r,im,vm->kill_fly_net_ticks?52u:0u,0u,
        52u,52u,vm->kill_fly_cursor_x-26,vm->kill_fly_cursor_y-26);
    if(vm->kill_fly_reserved){
        const pal3_image_asset_t *note=pal3_retail_mini_image(r,assets,16u,"retail/mini/note.p3i");
        if(note)pal3_draw_image(r,note,50,65);
        pal3_draw_utf8_line(r,&assets->font,"打苍蝇结果",114,87,0xffe0u);
        pal3_draw_utf8_line(r,&assets->font,"打中",94,115,0xffffu);
        pal3_draw_metric(r,196,119,"",vm->kill_fly_hits);
        pal3_draw_utf8_line(r,&assets->font,"获得金钱",94,137,0xffffu);
        pal3_draw_metric(r,196,141,"",vm->kill_fly_reward);
        pal3_draw_utf8_line(r,&assets->font,"Z或点击返回",110,166,0xffffu);
    }else if(vm->kill_fly_ticks<66u){
        pal3_draw_utf8_line(r,&assets->font,"本次消耗精值",116,64,0xffe0u);
        pal3_draw_metric(r,224,68,"",vm->kill_fly_hp_cost);
    }
}

static void pal3_retail_scene_release(pal3_renderer_t *renderer,pal3_retail_render_data_t *data)
{
    void *base=renderer->map_geometry;renderer->map_geometry=data->overlay_geometry;
    pal3_free_map_geometry(renderer);renderer->map_geometry=base;data->overlay_geometry=0;
    pal3_asset_unload_image(&data->scene_visual);
    for(u32 i=0;i<data->field_count;++i)pal3_asset_unload_image(&data->field[i]);
    pal3_skill_visual_release();
    for(u32 i=0;i<2u;++i){pal3_asset_unload_image(&data->field_chunks[i]);data->field_chunk_keys[i]=data->field_chunk_ages[i]=0u;}
    data->field_chunk_tick=0u;
    data->field_count=0u;data->scene_owner=0;
    bda_memset(data->field_active,0,sizeof(data->field_active));
    bda_memset(&data->overlay,0,sizeof(data->overlay));
}

static void pal3_retail_mini_release(pal3_renderer_t *renderer,pal3_retail_render_data_t *data)
{
    void *base=renderer->map_geometry;renderer->map_geometry=data->camp_geometry;
    pal3_free_map_geometry(renderer);renderer->map_geometry=base;
    pal3_memory_free(data->camp_game);
    pal3_memory_free(data->camp_backdrop);
    for(u32 i=0;i<20u;++i)pal3_asset_unload_image(&data->mini[i]);
    data->camp_geometry=0;data->camp_game=0;data->mini_ready=0u;
    data->camp_backdrop=0;data->mini_failed=0u;
    bda_memset(&data->camp_scene,0,sizeof(data->camp_scene));
}

static void pal3_retail_release(pal3_renderer_t *renderer)
{
    pal3_retail_render_data_t *data=renderer->retail_data;
    if(!data)return;
    pal3_retail_scene_release(renderer,data);
    pal3_retail_mini_release(renderer,data);
    for(u32 i=0;i<6u;++i)pal3_asset_unload_image(&data->sky[i]);
    for(u32 i=0;i<11u;++i)pal3_asset_unload_image(&data->emotes[i]);
    pal3_asset_unload_image(&data->trade_page);
    pal3_asset_unload_image(&data->trade_buttons);
    pal3_asset_unload_image(&data->trade_model);
    pal3_memory_free(data);renderer->retail_data=0;
}

static const pal3_pack_section_t *pal3_retail_section(const pal3_pack_t *pack,u32 type,u32 stride)
{
    const pal3_pack_section_t *s=pal3_pack_find_section(pack,type);
    u32 limit=type==0x20021u ? 16u*1024u*1024u :
        (type==0x20019u || type==0x2001au) ? 4u*1024u*1024u : 1000000u;
    if(!s || !stride || s->stride!=stride || s->count>limit || s->size%stride || s->count!=s->size/stride)return 0;
    return s;
}

static pal3_retail_render_data_t *pal3_retail_scene(pal3_renderer_t *r,const pal3_asset_bundle_t *assets)
{
    pal3_retail_render_data_t *data=pal3_retail_data(r);
    if(!data)return 0;
    if(data->scene_owner==assets->scene.pack.data && data->scene_crc==assets->scene.pack.header->payload_crc32)return data;
    pal3_retail_scene_release(r,data);
    data->scene_owner=assets->scene.pack.data;data->scene_crc=assets->scene.pack.header->payload_crc32;
    char path[64]="retail/field/";u32 at=13u;
    const char *p=assets->current_scene;
    while(*p && at<30u){char c=*p++;path[at++]=(c>='A'&&c<='Z')?(char)(c+32):c;}
    path[at++]='/';p=assets->current_subscene;
    while(*p && at<48u){char c=*p++;path[at++]=(c>='A'&&c<='Z')?(char)(c+32):c;}
    path[at++]='.';path[at++]='p';path[at++]='3';path[at++]='i';path[at]=0;
    if(pal3_asset_load_image(assets,&data->scene_visual,path)!=PAL3_ASSET_OK)return data;
    pal3_pack_t *pack=&data->scene_visual.pack;
    const pal3_pack_section_t *info=pal3_retail_section(pack,PAL3_SECTION_SCENE_INFO,32u);
    if(!info)return data;
    const pal3_pack_section_t *tri=pal3_retail_section(pack,PAL3_SECTION_SCENE_TRIANGLES,44u);
    const pal3_pack_section_t *tex=pal3_retail_section(pack,PAL3_SECTION_SCENE_TEXTURES,32768u);
    const pal3_pack_section_t *sectors=pal3_retail_section(pack,PAL3_SECTION_SCENE_SECTORS,24u);
    const pal3_pack_section_t *ani=pal3_retail_section(pack,PAL3_SECTION_SCENE_OBJECT_ANIMATIONS,24u);
    const pal3_pack_section_t *verts=pal3_retail_section(pack,PAL3_SECTION_SCENE_OBJECT_ANIMATION_VERTICES,6u);
    if(!tri || !tex || !sectors || !ani || !verts || !info->count)return data;
    const pal3_scene_info_t *source=(const void *)(pack->data+info->offset);
    if(source->triangle_count!=tri->count || source->texture_count!=tex->count || tex->count>255u ||
        source->texture_width!=128u || source->texture_height!=128u)return data;
    const pal3_scene_sector_disk_t *ss=(const void *)(pack->data+sectors->offset);
    for(u32 i=0;i<sectors->count;++i)if(ss[i].first_triangle>tri->count || ss[i].triangle_count>tri->count-ss[i].first_triangle || ss[i].object_id>=PAL3_MAX_SCENE_OBJECTS)return data;
    const pal3_scene_object_animation_disk_t *aa=(const void *)(pack->data+ani->offset);
    for(u32 i=0;i<ani->count;++i)if(!aa[i].frame_count || aa[i].first_triangle>tri->count || aa[i].triangle_count>tri->count-aa[i].first_triangle || aa[i].first_vertex>verts->count || aa[i].vertex_count>verts->count-aa[i].first_vertex || aa[i].vertex_count!=(u32)aa[i].frame_count*aa[i].triangle_count*3u)return data;
    data->overlay=assets->scene;data->overlay.pack=*pack;
    data->overlay_info=*assets->scene.info;data->overlay_info.triangle_count=tri->count;
    data->overlay_info.texture_count=tex->count;data->overlay_info.texture_width=data->overlay_info.texture_height=128u;
    data->overlay.info=&data->overlay_info;data->overlay.triangles=(const void *)(pack->data+tri->offset);
    data->overlay.textures=(const void *)(pack->data+tex->offset);data->overlay.sectors=ss;data->overlay.sector_count=sectors->count;
    data->overlay.object_animations=aa;data->overlay.object_animation_count=ani->count;
    data->overlay.object_animation_vertices=(const void *)(pack->data+verts->offset);data->overlay.object_animation_vertex_count=verts->count;
    return data;
}

static void pal3_draw_retail_overlay(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,pal3_render_metrics_t *metrics)
{
    pal3_retail_render_data_t *data=pal3_retail_scene(r,assets);
    if(!data || !data->overlay.info)return;
    void *base=r->map_geometry;r->map_geometry=data->overlay_geometry;
    u32 triangles=metrics->visible_triangles,sectors=metrics->visible_sectors;
    pal3_retail_overlay_active=1u;pal3_draw_map(r,&data->overlay,game,metrics);pal3_retail_overlay_active=0u;
    data->overlay_geometry=r->map_geometry;r->map_geometry=base;
    metrics->visible_triangles+=triangles;metrics->visible_sectors+=sectors;
}

static u32 pal3_retail_number(char *path,u32 at,u32 value)
{
    char digits[10];u32 count=0u;do{digits[count++]=(char)('0'+value%10u);value/=10u;}while(value && count<10u);
    while(count)path[at++]=digits[--count];
    return at;
}

static s32 pal3_ui_sine(u32 phase);
static void pal3_retail_rotate_world(const pal3_game_t *game,s32 *x,s32 *y,s32 *z)
{
    if(!game->world_rotation_active)return;
    s32 px=game->player.world_x_q16/4096,py=game->player.world_y*16,pz=game->player.world_z_q16/4096;
    s32 dx=*x-px,dy=*y-py,dz=*z-pz;const s16 *m=game->world_rotation_q15;
    *x=px+(s32)(((long long)dx*m[0]+(long long)dy*m[1]+(long long)dz*m[2])/32767);
    *y=py+(s32)(((long long)dx*m[3]+(long long)dy*m[4]+(long long)dz*m[5])/32767);
    *z=pz+(s32)(((long long)dx*m[6]+(long long)dy*m[7]+(long long)dz*m[8])/32767);
}

static const pal3_image_asset_t *pal3_retail_effect_image(pal3_retail_render_data_t *data,
    const pal3_asset_bundle_t *assets,u32 kind,u32 variant)
{
    const pal3_image_asset_t *base=0;
    if(kind==4u && variant==272u){
        base=pal3_retail_effect_image(data,assets,4u,268u);
        if(!base)return 0;
    }
    u32 key=(kind<<16)|variant,slot;
    for(slot=0;slot<data->field_count;++slot)if(data->field_keys[slot]==key)break;
    if(slot==data->field_count){
        if(slot>=16u || kind>4u || variant>65535u)return 0;
        ++data->field_count;data->field_keys[slot]=key;
        char path[64]="retail/field/effect_";u32 at=20u;
        at=pal3_retail_number(path,at,kind);path[at++]='_';at=pal3_retail_number(path,at,variant);
        path[at++]='.';path[at++]='p';path[at++]='3';path[at++]='i';path[at]=0;
        if(kind==4u && variant==268u)bda_memcpy(path,"retail/ui/effect_4_268_base.p3i",sizeof("retail/ui/effect_4_268_base.p3i"));
        if(base)bda_memcpy(path,"retail/ui/effect_4_272_delta.p3i",sizeof("retail/ui/effect_4_272_delta.p3i"));
        if(pal3_asset_load_image(assets,&data->field[slot],path)!=PAL3_ASSET_OK)return 0;
        if(base){
            const pal3_pack_t *p=&data->field[slot].pack;
            const pal3_pack_section_t *meta=pal3_retail_section(p,0x2001bu,32u),
                *indices=pal3_retail_section(p,0x2001cu,4u),*changes=pal3_retail_section(p,0x2001du,64u);
            const pal3_pack_section_t *stream=pal3_retail_section(&base->pack,0x2001eu,16u);
            int valid=meta && meta->count==1u && indices && changes && stream && stream->count==1u && indices->count==changes->count;
            if(valid){
                const u32 *m=(const void *)(p->data+meta->offset),*ix=(const void *)(p->data+indices->offset);
                const u32 *s=(const void *)(base->pack.data+stream->offset);
                valid=m[0]==4u && m[1]==268u && m[2]==4u && m[3]==272u && m[4]==s[2] && m[5]==indices->count && m[6]==64u && m[7]==1u;
                for(u32 j=0;valid && j<indices->count;++j)if(ix[j]>=s[2] || (j && ix[j]<=ix[j-1u]))valid=0;
            }
            if(!valid){pal3_asset_unload_image(&data->field[slot]);return 0;}
        }
    }
    return data->field[slot].info?&data->field[slot]:0;
}

static const pal3_performance_quad_t *pal3_retail_field_quads(pal3_retail_render_data_t *data,
    const pal3_asset_bundle_t *assets,const pal3_image_asset_t *image,u32 frame,u32 first,u32 count)
{
    const pal3_pack_t *p=&image->pack;
    const pal3_pack_section_t *stream=pal3_retail_section(p,0x2001eu,16u);
    if(!stream){
        const pal3_pack_section_t *q=pal3_retail_section(p,0x20017u,64u);
        if(!q || first>q->count || count>q->count-first)return 0;
        return (const void *)(p->data+q->offset+first*64u);
    }
    if(stream->count!=1u)return 0;
    const u32 *s=(const void *)(p->data+stream->offset);
    if(s[0]!=64u || frame>=s[1] || first>s[2] || count>s[2]-first || s[3]!=1u)return 0;
    u32 chunk=frame/64u,slot;
    for(slot=0u;slot<2u;++slot)if(data->field_chunk_keys[slot]==chunk+1u)break;
    if(slot==2u){
        slot=!data->field_chunk_keys[0]?0u:!data->field_chunk_keys[1]?1u:
            data->field_chunk_ages[0]<=data->field_chunk_ages[1]?0u:1u;
        pal3_asset_unload_image(&data->field_chunks[slot]);data->field_chunk_keys[slot]=chunk+1u;
        char path[48]="retail/ui/fx268_";u32 at=pal3_retail_number(path,16u,chunk);
        bda_memcpy(path+at,".p3i",5u);
        (void)pal3_asset_load_image(assets,&data->field_chunks[slot],path);
    }
    data->field_chunk_ages[slot]=++data->field_chunk_tick;
    const pal3_image_asset_t *im=&data->field_chunks[slot];if(!im->info)return 0;
    p=&im->pack;
    const pal3_pack_section_t *meta=pal3_retail_section(p,0x2001fu,16u),*q=pal3_retail_section(p,0x20017u,64u);
    if(!meta || meta->count!=1u || !q)return 0;
    const u32 *m=(const void *)(p->data+meta->offset);
    if(m[0]!=chunk*64u || !m[1] || m[1]>64u || frame<m[0] || frame-m[0]>=m[1] ||
        m[2]>first || m[3]!=q->count || first-m[2]>q->count || count>q->count-(first-m[2]))return 0;
    return (const void *)(p->data+q->offset+(first-m[2])*64u);
}

static u32 pal3_baked_skill_ticks(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,u32 slot,u32 group)
{
    (void)r;(void)assets;
    return pal3_skill_visual_prepare(slot,group);
}

static int pal3_draw_baked_skill(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,u32 slot,u32 group,u32 age,s32 x,s32 y,s32 z)
{
    if(!pal3_skill_visual_prepare(slot,group))return 0;
    const pal3_performance_quad_t *quads;u32 count;
    int result=pal3_skill_visual_frame(slot,age,&quads,&count);
    if(result<0)return 0;
    if(!result)return 1;
    pal3_accel_camera_t c;pal3_camera_build(game,&c);
    pal3_effect_camera_t camera;
    for(u32 i=0;i<3u;++i)camera.eye_q4[i]=c.eye[i]*16;
    for(u32 i=0;i<9u;++i)camera.basis_q15[i]=c.basis[i];
    camera.focal=pal3_camera_focal_length(assets->scene.info,game);
    camera.center_y=pal3_camera_center_y(assets->scene.info,game);
    s32 origin[3]={x,y,z};
    for(u32 i=0;i<count;++i) {
        pal3_performance_quad_t q=quads[i];
        for(u32 j=0;j<12u;++j) {
            long long v=(long long)q.xyz_q4[j]+origin[j%3u];
            if(v<(-2147483647LL-1LL) || v>2147483647LL)return 0;
            q.xyz_q4[j]=(s32)v;
        }
        pal3_renderer_effect_quad(r,&camera,&q,pal3_skill_visual_texture(slot,q.texture),
            pal3_skill_visual_pixels(slot),pal3_skill_visual_alpha(slot));
    }
    return 1;
}

static void pal3_draw_retail_field(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game)
{
    pal3_retail_render_data_t *data=pal3_retail_scene(r,assets);
    if(!data || !data->scene_visual.info)return;
    const pal3_pack_t *pack=&data->scene_visual.pack;
    const pal3_pack_section_t *meta=pal3_retail_section(pack,0x20014u,8u);
    if(!meta || meta->count>256u)return;
    const pal3_field_node_t *nodes=(const void *)(pack->data+meta->offset);
    pal3_accel_camera_t c;pal3_camera_build(game,&c);
    pal3_effect_camera_t camera;for(u32 i=0;i<3u;++i)camera.eye_q4[i]=c.eye[i]*16;
    for(u32 i=0;i<9u;++i)camera.basis_q15[i]=c.basis[i];
    camera.focal=pal3_camera_focal_length(assets->scene.info,game);camera.center_y=pal3_camera_center_y(assets->scene.info,game);
    for(u32 i=0;i<meta->count;++i){
        const pal3_scn_node_disk_t *node=0;
        u32 id=nodes[i].object;
        if(id>=PAL3_MAX_SCENE_OBJECTS)continue;
        if(!pal3_game_object_is_active(game,id)){data->field_active[id]=0u;continue;}
        if(!data->field_active[id]){data->field_active[id]=1u;data->field_started[id]=game->logic_ticks;}
        for(u32 n=0;n<assets->scene.node_count;++n)if(assets->scene.nodes[n].index==nodes[i].object){node=&assets->scene.nodes[n];break;}
        if(!node)continue;
        s32 ox,oy,oz,x,y,z,cx,cy,cz;
        pal3_game_object_offset(game,nodes[i].object,&ox,&oy,&oz);
        x=(node->position_x_q16>>16)+ox;y=(node->position_y_q16>>16)+oy;z=(node->position_z_q16>>16)+oz;
        pal3_world_to_camera(game,x,y+40,z,&cx,&cy,&cz);
        /* Bound the emitter before reading its textures or walking particles. */
        s32 radius=nodes[i].kind==0u?256:nodes[i].kind==4u?1024:160;
        if(cz < -radius || cz>10000 || (long long)(pal3_abs_s32(cx)-radius)*camera.focal>(long long)(cz+radius)*PAL3_LOGICAL_WIDTH/2 ||
            (long long)(pal3_abs_s32(cy)-radius)*camera.focal>(long long)(cz+radius)*PAL3_LOGICAL_HEIGHT)continue;
        const pal3_image_asset_t *image=pal3_retail_effect_image(data,assets,nodes[i].kind,nodes[i].variant);
        if(!image)continue;
        const pal3_pack_t *delta=0;
        if(nodes[i].kind==4u && nodes[i].variant==272u){
            delta=&image->pack;image=pal3_retail_effect_image(data,assets,4u,268u);
            if(!image)continue;
        }
        const pal3_pack_t *fx=&image->pack;
        const pal3_pack_section_t *clip=pal3_retail_section(fx,0x20015u,16u),*frames=pal3_retail_section(fx,0x20016u,8u);
        const pal3_pack_section_t *textures=pal3_retail_section(fx,0x20018u,24u);
        const pal3_pack_section_t *pixels=pal3_retail_section(fx,0x20019u,2u),*alpha=pal3_retail_section(fx,0x2001au,1u);
        if(!clip || clip->count!=1u || !frames || !textures || !pixels || !alpha)continue;
        const pal3_field_clip_t *cl=(const void *)(fx->data+clip->offset);
        if(cl->kind!=nodes[i].kind || cl->variant!=(delta?268u:nodes[i].variant) || !cl->count || cl->first>frames->count || cl->count>frames->count-cl->first)continue;
        u32 age=game->logic_ticks-data->field_started[id];
        u32 frame_index=cl->first+age%cl->count;
        const u32 *frame=(const void *)(fx->data+frames->offset+frame_index*8u);
        const pal3_performance_quad_t *qs=pal3_retail_field_quads(data,assets,image,frame_index,frame[0],frame[1]);
        if(!qs)continue;
        const u32 *indices=0;const pal3_performance_quad_t *changes=0;u32 changed_count=0u,cursor=0u;
        if(delta){
            const pal3_pack_section_t *ix=pal3_retail_section(delta,0x2001cu,4u),*ch=pal3_retail_section(delta,0x2001du,64u);
            if(!ix || !ch || ix->count!=ch->count)continue;
            indices=(const void *)(delta->data+ix->offset);changes=(const void *)(delta->data+ch->offset);changed_count=ix->count;
            u32 hi=changed_count;
            while(cursor<hi){u32 mid=cursor+(hi-cursor)/2u;if(indices[mid]<frame[0])cursor=mid+1u;else hi=mid;}
        }
        const pal3_performance_texture_t *ts=(const void *)(fx->data+textures->offset);
        u32 yaw=(u32)(node->rotation_degrees_q16/360);
        s32 sine=yaw?pal3_ui_sine(yaw):0,cosine=yaw?pal3_ui_sine(yaw+16384u):32768;
        for(u32 j=0;j<frame[1];++j){
            pal3_performance_quad_t q=qs[j];
            if(cursor<changed_count && indices[cursor]==frame[0]+j)q=changes[cursor++];
            if(q.texture>=textures->count)continue;
            const pal3_performance_texture_t *t=&ts[q.texture];
            if(!t->width || !t->height || t->width>1024u || t->height>1024u || t->first_pixel>pixels->count || t->width*t->height>pixels->count-t->first_pixel ||
                t->first_alpha>alpha->count || t->width*t->height>alpha->count-t->first_alpha)continue;
            if(q.flags&PAL3_PERFORMANCE_BILLBOARD){
                s32 center[3]={0,0,0};for(u32 k=0;k<4u;++k)for(u32 axis=0;axis<3u;++axis)center[axis]+=q.xyz_q4[k*3+axis];
                for(u32 axis=0;axis<3u;++axis)center[axis]/=4;
                s32 ax=x*16+(s32)(((long long)center[0]*cosine+(long long)center[2]*sine)/32768),ay=y*16+center[1];
                s32 az=z*16+(s32)((-(long long)center[0]*sine+(long long)center[2]*cosine)/32768);
                pal3_retail_rotate_world(game,&ax,&ay,&az);
                for(u32 k=0;k<4u;++k){q.xyz_q4[k*3]+=ax-center[0];q.xyz_q4[k*3+1]+=ay-center[1];q.xyz_q4[k*3+2]+=az-center[2];}
            }else for(u32 k=0;k<4u;++k){
                s32 ax=q.xyz_q4[k*3],az=q.xyz_q4[k*3+2];
                s32 wx=x*16+(s32)(((long long)ax*cosine+(long long)az*sine)/32768),wy=q.xyz_q4[k*3+1]+y*16;
                s32 wz=z*16+(s32)((-(long long)ax*sine+(long long)az*cosine)/32768);
                pal3_retail_rotate_world(game,&wx,&wy,&wz);
                q.xyz_q4[k*3]=wx;q.xyz_q4[k*3+1]=wy;q.xyz_q4[k*3+2]=wz;
            }
            pal3_renderer_effect_quad(r,&camera,&q,t,(const void *)(fx->data+pixels->offset),fx->data+alpha->offset);
        }
    }
}

static const char *pal3_appraise_text(pal3_retail_render_data_t *data,u32 index)
{
    pal3_pack_t *pack=&data->mini[4].pack;
    const pal3_pack_section_t *s=pal3_pack_find_section(pack,PAL3_SECTION_STRINGS);
    if(!s)return "";
    const char *p=(const char *)pack->data+s->offset,*end=p+s->size;
    while(index && p<end){if(!*p)--index;++p;}
    const char *check=p;while(check<end && *check)++check;
    if(p>=end || check==end)return "";
    return p;
}

static void pal3_retail_wrap(pal3_renderer_t *r,const pal3_font_asset_t *font,
    const char *text,s32 x,s32 y,s32 width,s32 height,u16 color)
{
    s32 cx=x;
    while(text && *text && y+14<=height){
        u32 code=pal3_utf8_next(&text);s32 advance=code<128u?7:14;
        if(cx+advance>x+width){cx=x;y+=15;}
        if(y+14>height)break;
        pal3_draw_font_glyph(r,font,cx,y,code,color);cx+=advance;
    }
}

static void pal3_retail_text(pal3_renderer_t *r,const char *text,s32 x,s32 y,s32 width,u16 color)
{
    pal3_ui_text_fit(r,text,pal3_ui_x(x),pal3_ui_y(y),pal3_ui_y(width),color,0u);
    r->ui_reference=1u;
}

static int pal3_draw_retail_appraise(pal3_renderer_t *r,const pal3_asset_bundle_t *assets,
    const pal3_sce_vm_t *vm)
{
    pal3_retail_render_data_t *data=pal3_retail_data(r);
    if(!data)return 0;
    if(!data->mini_ready){
        static const char *const pages[]={"exhibit","appraise","appraise_zoom","appraise_buttons","appraise_text"};
        for(u32 i=0;i<15u;++i){
            char path[64]="retail/mini/";u32 k=12u;
            if(i<5u){const char *p=pages[i];while(*p)path[k++]=*p++;}
            else {const char *p="antique";while(*p)path[k++]=*p++;path[k++]=(char)('0'+i-5u);}
            path[k++]='.';path[k++]='p';path[k++]='3';path[k++]='i';path[k]=0;
            if(pal3_asset_load_image(assets,&data->mini[i],path)!=PAL3_ASSET_OK){
                pal3_log_text("RETAIL_APPRAISE=RESOURCE_MISSING");data->mini_ready=2u;break;
            }
        }
        if(!data->mini_ready)data->mini_ready=1u;
    }
    r->ui_reference=0u;pal3_fill_rect(r,0,0,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT,0u);r->ui_reference=1u;
    if(data->mini_ready!=1u){pal3_draw_utf8_line(r,&assets->font,"请安装原版界面补充包",50,110,0xffffu);return 0;}
    const pal3_appraise_state_t *a=&vm->appraise;
    u32 q=vm->subgame_question<5u?vm->subgame_question:0u;
    pal3_draw_image(r,&data->mini[a->zoom?2u:a->phase==0u?0u:1u],0,0);
    pal3_retail_text(r,pal3_appraise_text(data,q),80,20,170,0xeffbu);
    if(a->zoom){
        u32 fake=a->phase==0u?0u:((a->zoom-1u)!=((a->genuine_sides>>q)&1u));
        pal3_renderer_front_model_tilt(r,&data->mini[5u+q+fake*5u],pal3_ui_x(160),pal3_ui_y(148),
            (u32)pal3_ui_y(142),a->yaw,a->pitch,0,0);
        pal3_retail_text(r,"拖动或方向键旋转，Z返回",80,37,168,0xffffu);
    }else if(a->phase==0u){
        static const s16 centers[5][2]={{110,102},{208,102},{76,173},{160,173},{244,173}};
        for(u32 i=0;i<5u;++i)pal3_renderer_front_model_tilt(r,&data->mini[5u+i],
            pal3_ui_x(centers[i][0]),pal3_ui_y(centers[i][1]),(u32)pal3_ui_y(62),0u,0,0u,0);
        pal3_retail_text(r,"点击古董查看，Z开始鉴定",80,37,168,0xffffu);
    }else if(a->phase==1u){
        for(u32 side=0;side<2u;++side){
            u32 fake=side!=((a->genuine_sides>>q)&1u);
            pal3_renderer_front_model_tilt(r,&data->mini[5u+q+fake*5u],
                pal3_ui_x(side?220:100),pal3_ui_y(150),(u32)pal3_ui_y(104),0u,0,0u,0);
        }
        const pal3_image_asset_t *buttons=&data->mini[3];
        for(u32 i=0;i<5u;++i){
            pal3_draw_image_region(r,buttons,i==q?16u:0u,16u,16u,18u,48+(s32)i*16,65);
            if(a->done_mask&(1u<<i))pal3_outline_rect(r,48+(s32)i*16,65,16,18,0x4208u);
        }
        /* The atlas is in retail pixels; draw controls at their 800x600
         * reference size, with the same rectangles used by the input code. */
        for(u32 side=0;side<2u;++side){
            pal3_draw_image_region(r,buttons,0u,side==a->selected_side?8u:0u,38u,8u,
                side?203:85,219);
        }
        pal3_retail_text(r,"确定",144,230,40,0xffffu);
        pal3_draw_image_region(r,buttons,32u,a->glasses?16u:36u,18u,a->glasses?20u:15u,221,59);
        if(a->glass_armed)pal3_outline_rect(r,219,57,22,25,0xffe0u);
        pal3_draw_metric(r,232,76,"",a->glasses);
        pal3_draw_metric(r,26,6,"",(a->ticks_left+29u)/30u);
        pal3_retail_text(r,"左右选择，下键放大，Z确定",80,37,168,0xffffu);
    }else {
        const pal3_image_asset_t *note=pal3_retail_mini_image(r,assets,16u,"retail/mini/note.p3i");
        if(note)pal3_draw_image(r,note,50,85);
        if(a->phase==2u){
            pal3_draw_utf8_line(r,&assets->font,a->feedback==1u?"鉴定正确":"鉴定有误",120,101,0xffe0u);
            if(a->feedback==2u)pal3_retail_wrap(r,&assets->font,pal3_appraise_text(data,q+5u),65,121,190,191,0xffffu);
        }else {
            pal3_draw_utf8_line(r,&assets->font,"鉴定结果",122,104,0xffe0u);
            pal3_draw_utf8_line(r,&assets->font,"鉴定正确数",80,130,0xffffu);
            pal3_draw_metric(r,215,134,"",vm->subgame_correct);
            pal3_draw_utf8_line(r,&assets->font,"得分",80,155,0xffffu);
            pal3_draw_metric(r,200,159,"",pal3_sce_vm_appraise_score(vm));
        }
        pal3_draw_utf8_line(r,&assets->font,"Z或点击继续",114,194,0xffffu);
    }
    r->ui_reference=1u;return 1;
}

/* Retail cube names: +X/-X/+Y/-Y/+Z/-Z -> rt/lf/dn/up/bk/fr.
 * Set01's bottom DDS is rotated 180 degrees relative to sets02..05.
 * All twelve edge correspondences were checked for each set; names are not a D3D
 * convention (retail UP is the dark underside, DN the cloud ceiling).
 * Q8 texture coordinates keep the inner span loop free of division. */
static u32 pal3_sky_coordinate(const pal3_accel_camera_t *camera,
    s32 x,s32 y,s32 focal,u32 sky_id,s32 *u,s32 *v)
{
    s32 dx=camera->basis[0]*x+camera->basis[3]*y+camera->basis[6]*focal;
    s32 dy=camera->basis[1]*x+camera->basis[4]*y+camera->basis[7]*focal;
    s32 dz=camera->basis[2]*x+camera->basis[5]*y+camera->basis[8]*focal;
    s32 ax=pal3_abs_s32(dx),ay=pal3_abs_s32(dy),az=pal3_abs_s32(dz),a,b,m;
    u32 face;
    if(ax>=ay && ax>=az){face=dx>0?0u:1u;m=ax;a=dx>0?-dz:dz;b=-dy;}
    else if(ay>=az){face=dy>0?2u:3u;m=ay;
        a=dy>0 || sky_id!=1u?dx:-dx;b=dy>0 || sky_id==1u?dz:-dz;}
    else {face=dz>0?4u:5u;m=az;a=dz>0?dx:-dx;b=-dy;}
    if(!m){*u=*v=32768;return face;}
    u32 reciprocal=0x40000000u/(u32)m;
    *u=32768+(s32)(((long long)a*reciprocal)>>15);
    *v=32768+(s32)(((long long)b*reciprocal)>>15);
    return face;
}

static u16 pal3_sky_sample(const pal3_image_asset_t *face,s32 u,s32 v)
{
    u=pal3_clamp(u,0,65535);v=pal3_clamp(v,0,65535);
    u32 x=(u32)u>>8,y=(u32)v>>8,nx=x<255u?x+1u:x,ny=y<255u?y+1u:y;
    u16 a=pal3_rgb565_lerp_q2(face->pixels[y*256u+x],face->pixels[y*256u+nx],((u32)u>>6)&3u);
    u16 b=pal3_rgb565_lerp_q2(face->pixels[ny*256u+x],face->pixels[ny*256u+nx],((u32)u>>6)&3u);
    return pal3_rgb565_lerp_q2(a,b,((u32)v>>6)&3u);
}

static void pal3_draw_retail_sky(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,pal3_audio_t *audio)
{
    u32 id=assets->scene.scn_info?assets->scene.scn_info->skybox_id:0u;
    if(!id || id>5u)return;
    pal3_retail_render_data_t *data=pal3_retail_data(renderer);
    if(!data)return;
    if(data->sky_id!=id || !data->sky_ready) {
        static const char *const faces[]={"rt","lf","dn","up","bk","fr"};
        data->sky_ready=0u;data->sky_id=id;
        for(u32 i=0;i<6u;++i){
            char path[]="retail/sky/1_rt.p3i";
            path[11]=(char)('0'+id);path[13]=faces[i][0];path[14]=faces[i][1];
            if(pal3_asset_load_image(assets,&data->sky[i],path)!=PAL3_ASSET_OK)return;
            if(data->sky[i].info->width!=256u || data->sky[i].info->height!=256u)return;
            pal3_audio_pump(audio);
        }
        data->sky_ready=1u;
    }
    pal3_accel_camera_t camera;pal3_camera_build(game,&camera);
    s32 focal=pal3_camera_focal_length(assets->scene.info,game);
    s32 cx=pal3_camera_center_x(game),cy=pal3_camera_center_y(assets->scene.info,game);
    for(s32 y=0;y<pal3_view_height;++y){
        u32 row=(u32)y*PAL3_LOGICAL_WIDTH;
        s32 py=cy-y*(s32)PAL3_LOGICAL_HEIGHT/pal3_view_height;
        for(s32 x=0;x<pal3_view_width;x+=8){
            s32 count=pal3_view_width-x;if(count>8)count=8;
            u32 needed=0u;for(s32 i=0;i<count;++i)needed|=renderer->depth[row+x+i]==0xffffu;
            if(!needed)continue;
            s32 u,v,eu,ev;
            u32 first=pal3_sky_coordinate(&camera,x*(s32)PAL3_LOGICAL_WIDTH/pal3_view_width-cx,py,focal,id,&u,&v);
            u32 last=pal3_sky_coordinate(&camera,(x+count)*(s32)PAL3_LOGICAL_WIDTH/pal3_view_width-cx,py,focal,id,&eu,&ev);
            s32 du=(eu-u)/count,dv=(ev-v)/count;
            for(s32 i=0;i<count;++i){
                if(renderer->depth[row+x+i]==0xffffu){
                    u32 face=first;
                    if(first!=last)face=pal3_sky_coordinate(&camera,(x+i)*(s32)PAL3_LOGICAL_WIDTH/pal3_view_width-cx,py,focal,id,&u,&v);
                    renderer->pixels[row+x+i]=pal3_sky_sample(&data->sky[face],u,v);
                }
                if(first==last){u+=du;v+=dv;}
            }
        }
    }
}
