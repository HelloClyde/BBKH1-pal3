#include "pal3_frontend.h"
#include "pal3_ui_text.h"
#include "pal3_audio.h"
#include "pal3_config.h"
#include "pal3_diagnostics.h"
#include "pal3_input.h"
#include "pal3_memory.h"
#include "pal3_renderer.h"
#include "pal3_game_ui.h"
#ifdef H1PAL3_NATIVE
#include "h1_platform.h"
#define FRONT_CLOSING() h1pal3_is_closing()
#else
#define FRONT_CLOSING() 0
#endif

typedef struct pal3_front_rect {
    s32 x, y, width, height;
    u32 sx, sy;
} pal3_front_rect_t;
#include "pal3_title_layout.inc"
#include "pal3_title_cloud_art.inc"

typedef struct pal3_title_cloud {
    s32 x_milli, alpha_milli;
    u16 y;
    u8 art, speed, alpha_speed, fading;
} pal3_title_cloud_t;

enum { FRONT_HOME, FRONT_GALLERY, FRONT_CREDITS, FRONT_MINIGAMES,
       FRONT_MOVIE, FRONT_APPRAISE, FRONT_SKI, FRONT_LOAD };
enum { FRONT_CREDITS_HEADER_HEIGHT=56 };
static u8 front_load_slot;
u8 pal3_frontend_load_slot(void){return front_load_slot;}
enum { ART_LANDSCAPE, ART_FRAME, ART_LOGO, ART_TAIJI, ART_BUTTONS,
       ART_CLOUDS, ART_CREDITS, ART_GALLERY, ART_MINIGAMES, ART_MINI_CARDS,
       ART_BACK, ART_THUMBNAILS, ART_COUNT };
static const char *const front_art_names[ART_COUNT] = {
    "ui/title/landscape.p3i", "ui/title/frame.p3i", "ui/title/logo.p3i",
    "ui/title/taiji.p3i", "ui/title/buttons.p3i", "ui/title/clouds.p3i",
    "ui/title/credits.p3i", "ui/title/gallery.p3i", "ui/title/minigames.p3i",
    "ui/title/mini_cards.p3i", "ui/title/back.p3i", "ui/title/thumbnails.p3i"
};

typedef struct pal3_frontend {
    pal3_asset_bundle_t *assets;
    pal3_renderer_t renderer;
    pal3_image_asset_t art[ART_COUNT];
    pal3_input_state_t input;
    pal3_audio_t audio;
    pal3_movie_t movie;
    pal3_game_t *trial;
    pal3_sce_vm_t *trial_vm;
    pal3_config_t config;
    pal3_menu_t load_menu;
    u32 page, selected, gallery_selected, mini_selected;
    u32 opened_ms, page_ms, update_ms, draw_ms;
    u32 pending_ms, trial_actions;
    pal3_title_cloud_t clouds[48];
    u32 cloud_ms, cloud_rng;
    s32 pending, credits_scroll;
    u8 touch_latched, touch_armed, scene_changed, reserved;
    char old_scene[8], old_subscene[8];
    const char *status;
} pal3_frontend_t;

static void front_image(pal3_frontend_t *front, u32 art, s32 x, s32 y)
{
    const pal3_image_asset_t *image=&front->art[art];
    pal3_renderer_front_image(&front->renderer,image,0,0,
        image->info->width,image->info->height,x,y,255u,0);
}

static int front_inside(s32 x, s32 y, s32 left, s32 top, s32 w, s32 h)
{
    return x>=left && y>=top && x<left+w && y<top+h;
}

static int front_button_at(const pal3_frontend_t *front, u16 x, u16 y)
{
    const pal3_image_asset_t *image=&front->art[ART_BUTTONS];
    u32 index;
    for (index=0u;index<6u;++index) {
        const pal3_front_rect_t *r=&pal3_front_buttons[index];
        if (front_inside(x,y,r->x,r->y,r->width,r->height) &&
            image->alpha[(r->sy+y-r->y)*image->info->alpha_row_bytes+
                         r->sx+x-r->x]>=24u)
            return (int)index;
    }
    return -1;
}

static int front_page_art(pal3_frontend_t *front, u32 page)
{
    u32 mask = page == FRONT_HOME || page == FRONT_LOAD ? 31u :
        page == FRONT_GALLERY ? (1u<<ART_GALLERY)|(1u<<ART_THUMBNAILS)|(1u<<ART_BACK) :
        page == FRONT_CREDITS ? (1u<<ART_CREDITS)|(1u<<ART_BACK) :
        page == FRONT_MINIGAMES ? (1u<<ART_MINIGAMES)|(1u<<ART_MINI_CARDS)|(1u<<ART_BACK) : 0u;
    u32 index;
    for (index=0u;index<ART_COUNT;++index) {
        if (!(mask & (1u<<index)) || front->art[index].info) continue;
        if (pal3_asset_load_image(front->assets,&front->art[index],front_art_names[index])!=PAL3_ASSET_OK) {
            pal3_log_text("FRONTEND=ART_LOAD_FAILED");
            pal3_log_text(front_art_names[index]);
            return -1;
        }
    }
    return 0;
}

static void front_page(pal3_frontend_t *front, u32 page, u32 now)
{
    static const char *const names[]={"FRONTEND=HOME","FRONTEND=GALLERY",
        "FRONTEND=CREDITS","FRONTEND=MINIGAMES","FRONTEND=MOVIE",
        "FRONTEND=APPRAISE","FRONTEND=SKI","FRONTEND=LOAD"};
    if (front_page_art(front,page)!=0) {
        front->status="画面读取失败";
        front->pending=-1;
        return;
    }
    /* Page I/O must not count toward animation/simulation elapsed time. */
    now=pal3_platform_time_ms();
    front->page=page;
    front->page_ms=front->update_ms=now;
    front->pending=-1;
    front->touch_armed=0u;
    front->touch_latched=1u;
    front->credits_scroll=-20;
    pal3_input_require_release(&front->input);
    pal3_log_text(names[page]);
}

static int front_restore_scene(pal3_frontend_t *front, pal3_asset_bundle_t *assets)
{
    int result=0;
    if (front->scene_changed) {
        result=pal3_asset_bundle_switch_scene(assets,front->old_scene,front->old_subscene);
        front->scene_changed=0u;
        pal3_log_u32("FRONTEND=RESTORE_SCENE=",(u32)result);
    }
    pal3_memory_free(front->trial);
    front->trial=0;
    if (front->trial_vm) pal3_sce_vm_shutdown(front->trial_vm);
    pal3_memory_free(front->trial_vm);
    front->trial_vm=0;
    return result;
}

static int front_begin_trial(pal3_frontend_t *front, pal3_asset_bundle_t *assets, u32 now)
{
    if (pal3_asset_bundle_prepare_gameplay(assets)!=PAL3_ASSET_OK) return -1;
    front->trial_actions=0u;
    front->trial=pal3_memory_alloc(sizeof(*front->trial));
    front->trial_vm=pal3_memory_alloc(sizeof(*front->trial_vm));
    if (!front->trial || !front->trial_vm) {
        /* Initialize before cleanup; a failed second allocation owns no VM. */
        if (front->trial_vm) pal3_sce_vm_init(front->trial_vm,0);
        return -1;
    }
    pal3_sce_vm_init(front->trial_vm,0);
    if (!front->mini_selected) {
        if (pal3_game_init_menu_trial(front->trial,assets)!=0 ||
            pal3_asset_bundle_load_portrait(assets,"APPRAISE")!=PAL3_ASSET_OK)
            return -1;
        pal3_sce_vm_appraise_begin(front->trial_vm);
        front_page(front,FRONT_APPRAISE,now);
        return 0;
    }
    bda_memcpy(front->old_scene,assets->current_scene,8u);
    bda_memcpy(front->old_subscene,assets->current_subscene,8u);
    /* Mark before switching: even a failed partial load must be restored. */
    front->scene_changed=1u;
    if (pal3_asset_bundle_switch_scene(assets,"M22","6")!=PAL3_ASSET_OK ||
        pal3_game_init_menu_trial(front->trial,assets)!=0 ||
        pal3_asset_bundle_load_actor_clip(assets,PAL3_SKI_BOARD_ACTOR_ID,
            PAL3_SKI_BOARD_ACTOR_ACTION)!=PAL3_ASSET_OK ||
        pal3_asset_bundle_load_actor_clip(assets,PAL3_SKI_ITEM_ACTOR_ID,
            PAL3_SKI_ITEM_ACTOR_ACTION)!=PAL3_ASSET_OK ||
        pal3_asset_bundle_load_actor_clip(assets,PAL3_SKI_BALL_ACTOR_ID,
            PAL3_SKI_BALL_ACTOR_ACTION)!=PAL3_ASSET_OK ||
        pal3_asset_bundle_load_portrait(assets,"SKITIME")!=PAL3_ASSET_OK ||
        pal3_game_sailing_begin(front->trial,2u)!=0)
        return -1;
    pal3_game_scene_changed(front->trial,assets);
    if (!front->trial->sailing_active) return -1;
    front_page(front,FRONT_SKI,now);
    return 0;
}

static u32 front_cloud_random(pal3_frontend_t *front)
{
    /* A separate MSVC-style stream keeps title decoration out of story RNG. */
    front->cloud_rng=front->cloud_rng*214013u+2531011u;
    return (front->cloud_rng>>16)&32767u;
}

static void front_cloud_reset(pal3_frontend_t *front, u32 index, int initial)
{
    pal3_title_cloud_t *cloud=&front->clouds[index];
    u32 layer=index<22u ? 0u:index<38u ? 1u:2u;
    cloud->y=(u16)((layer==0u ? 238u:layer==1u ? 111u:70u)+
        front_cloud_random(front)%(layer==0u ? 160u:layer==1u ? 50u:40u));
    cloud->x_milli=(s32)((initial ? 150u:698u)+
        front_cloud_random(front)%(initial ? 500u:120u))*1000;
    cloud->speed=(u8)(20u+2u*(front_cloud_random(front)%16u));
    cloud->alpha_milli=(s32)(front_cloud_random(front)%255u)*1000;
    cloud->alpha_speed=(u8)(30u+3u*(front_cloud_random(front)%10u));
    cloud->fading=1u;
}

static void front_clouds_init(pal3_frontend_t *front)
{
    static const u8 middle[8]={1,16,13,11,4,5,9,8};
    static const u8 sky[8]={4,5,8,2,12,9,14,10};
    u32 index;
    front->cloud_rng=front->opened_ms^0x5033434cu;
    front->cloud_ms=front->opened_ms;
    for(index=0u;index<48u;++index) {
        u32 local=index<22u ? index:index<38u ? index-22u:index-38u;
        front->clouds[index].art=(u8)(index<22u ?
            (local<18u ? local:front_cloud_random(front)%18u):
            (index<38u ? middle:sky)[local<8u ? local:front_cloud_random(front)%8u]);
        front_cloud_reset(front,index,1);
    }
}

static void front_clouds_update(pal3_frontend_t *front, u32 now)
{
    u32 delta=now-front->cloud_ms,index;
    front->cloud_ms=now;
    /* A hidden submenu resumes from its cloud state, without a giant jump. */
    if(delta>250u)delta=250u;
    for(index=0u;index<48u;++index) {
        pal3_title_cloud_t *cloud=&front->clouds[index];
        cloud->x_milli-=(s32)(cloud->speed*delta);
        cloud->alpha_milli+=cloud->fading ? -(s32)(cloud->alpha_speed*delta):
            (s32)(cloud->alpha_speed*delta);
        if(cloud->alpha_milli<=0){cloud->alpha_milli=0;cloud->fading=0u;}
        else if(cloud->alpha_milli>=255000){cloud->alpha_milli=255000;cloud->fading=1u;}
        if(cloud->x_milli+(s32)title_cloud_original_width[cloud->art]*1000<=150000)
            front_cloud_reset(front,index,0);
    }
}

static void front_cloud_layer(pal3_frontend_t *front, u32 first, u32 count)
{
    u32 index;
    for(index=first;index<first+count;++index) {
        const pal3_title_cloud_t *cloud=&front->clouds[index];
        const pal3_image_asset_t *art=&title_cloud_art[cloud->art];
        s32 x=59+(cloud->x_milli*34+37500)/75000;
        s32 y=(cloud->y*272+300)/600;
        pal3_renderer_front_image(&front->renderer,art,0u,0u,
            art->info->width,art->info->height,x,y,(u8)(cloud->alpha_milli/1000),1);
    }
}

static void front_draw_home(pal3_frontend_t *front, u32 now)
{
    u32 elapsed=now-front->opened_ms;
    u32 index;
    u8 logo_opacity=elapsed<250u ? 0u : elapsed<950u
        ? (u8)((elapsed-250u)*255u/700u) : 255u;
    front_image(front,ART_LANDSCAPE,0,0);
    front_clouds_update(front,now);
    /* Retail child order: sky, mountain A, upper mist, mountain B, sea. */
    front_cloud_layer(front,38u,10u);
    pal3_renderer_front_image(&front->renderer,&title_cloud_art[18],0u,0u,150u,105u,94,87,255u,1);
    front_cloud_layer(front,22u,16u);
    pal3_renderer_front_image(&front->renderer,&title_cloud_art[19],0u,0u,24u,52u,311,92,255u,1);
    front_cloud_layer(front,0u,22u);
    if (logo_opacity<255u)
        pal3_renderer_front_image(&front->renderer,&front->art[ART_TAIJI],
            0u,0u,480u,272u,0,0,(u8)(255u-logo_opacity),0);
    front_image(front,ART_FRAME,0,0);
    pal3_renderer_front_image(&front->renderer,&front->art[ART_LOGO],0u,0u,
        pal3_front_logo.width,pal3_front_logo.height,
        pal3_front_logo.x,pal3_front_logo.y,logo_opacity,0);
    for (index=0u;index<6u;++index) {
        const pal3_front_rect_t *r=&pal3_front_buttons[index];
        u32 state=front->pending==(s32)index ||
            (front->touch_armed && front->selected==index) ? 2u :
            front->selected==index ? 1u : 0u;
        pal3_renderer_front_image(&front->renderer,&front->art[ART_BUTTONS],
            r->sx,r->sy+144u*state,r->width,r->height,r->x,r->y,255u,0);
    }
}

static void front_gallery_rect(u32 index, s32 *x, s32 *y)
{
    /* Original 8x7 thumbnail grid at (45+89*c,61+69*r), 86x63. */
    *x=59+(s32)((45u+89u*(index%8u))*272u+300u)/600;
    *y=(s32)((61u+69u*(index/8u))*272u+300u)/600;
}

static void front_number(char out[12], u32 number)
{
    out[0]=(char)('0'+number/10u);
    out[1]=(char)('0'+number%10u);
    out[2]=' '; out[3]='/'; out[4]=' '; out[5]='5'; out[6]='2'; out[7]='\0';
}

static void front_draw_page(pal3_frontend_t *front, const pal3_asset_bundle_t *assets, u32 now)
{
    u32 index;
    if (front->page==FRONT_HOME) front_draw_home(front,now);
    else if(front->page==FRONT_LOAD) {
        front_draw_home(front,now);
        (void)pal3_game_ui_draw(&front->renderer,assets,front->trial,&front->load_menu,
            front->config.edge_aa,front->config.bilinear_filter);
        return;
    }
    else if (front->page==FRONT_GALLERY) {
        char number[12];
        front_image(front,ART_GALLERY,0,0);
        for (index=0u;index<52u;++index) {
            s32 x,y;
            front_gallery_rect(index,&x,&y);
            pal3_renderer_front_image(&front->renderer,&front->art[ART_THUMBNAILS],
                (index%8u)*39u,(index/8u)*29u,39u,29u,x,y,255u,0);
            if (index==front->gallery_selected)
                pal3_renderer_front_outline(&front->renderer,x-1,y-1,41,31,0xffe0u);
        }
        front_number(number,front->gallery_selected+1u);
        pal3_ui_text_draw(&front->renderer,front->gallery_selected ? "剧情动画" : "开场动画",247,223,0xffffu,0u);
        pal3_ui_text_draw(&front->renderer,number,330,223,0xffffu,0u);
    } else if (front->page==FRONT_CREDITS) {
        bda_memset(front->renderer.pixels,0,PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT*2u);
        s32 y=-front->credits_scroll;
        pal3_ui_text_draw(&front->renderer,"H1 移植",
            ((s32)PAL3_LOGICAL_WIDTH-pal3_ui_text_width("H1 移植",0u))/2,y,0xffffu,0u);
        pal3_ui_text_draw(&front->renderer,"HelloClyde",
            ((s32)PAL3_LOGICAL_WIDTH-pal3_ui_text_width("HelloClyde",0u))/2,y+24,0xffffu,0u);
        front_image(front,ART_CREDITS,124,y+FRONT_CREDITS_HEADER_HEIGHT);
    } else if (front->page==FRONT_MINIGAMES) {
        front_image(front,ART_MINIGAMES,0,0);
        for (index=0u;index<2u;++index) {
            s32 x=118+(s32)index*130;
            pal3_renderer_front_image(&front->renderer,&front->art[ART_MINI_CARDS],
                index*125u,0u,114u,147u,x,84,255u,0);
            if (index==front->mini_selected)
                pal3_renderer_front_outline(&front->renderer,x-2,82,118,151,0xffe0u);
        }
        pal3_ui_text_draw(&front->renderer,front->mini_selected ? "滑雪" : "鉴定",230,43,0xffffu,0u);
    } else if (front->page==FRONT_MOVIE) {
        pal3_renderer_front_movie(&front->renderer,&front->movie);
        return;
    } else if (front->page==FRONT_APPRAISE) {
        pal3_renderer_front_subgame(&front->renderer,assets,front->trial,front->trial_vm);
        return;
    } else if (front->page==FRONT_SKI) {
        pal3_render_metrics_t metrics;
        pal3_renderer_render(&front->renderer,assets,front->trial,front->trial_vm,
            0,&front->audio,front->trial->logic_ticks,&front->input,
            front->config.rotation,front->config.edge_aa,front->config.bilinear_filter,&metrics);
        return;
    }
    if (front->page!=FRONT_HOME)
        pal3_renderer_front_image(&front->renderer,&front->art[ART_BACK],0u,0u,26u,29u,399,242,255u,0);
    if (front->status && front->status[0])
        pal3_ui_text_fit(&front->renderer,front->status,8,252,370,0xffffu,0u);
}

/* Navigation remaps arrow actions, while title artwork and hit regions use
 * the native screen. The story's 320x240 reference UI remains independent. */
static void front_poll(pal3_frontend_t *front)
{
    u16 x,y;
    u8 down;
    pal3_input_poll(&front->input,front->config.rotation);
    x=front->input.pointer_x; y=front->input.pointer_y;
    down=front->input.pointer_down;
    pal3_input_use_navigation(&front->input);
    front->input.pointer_x=x; front->input.pointer_y=y;
    front->input.pointer_down=down;
}

int pal3_frontend_run(pal3_platform_t *platform,
    pal3_asset_bundle_t *assets, const char *status)
{
    pal3_frontend_t front;
    u32 index;
    int choice=4;
    bda_memset(&front,0,sizeof(front));
    front.assets=assets;
    front.pending=-1;
    front.status=status;
    pal3_config_init(&front.config);
    (void)pal3_config_load(&front.config);
    pal3_input_init(&front.input);
    pal3_audio_init(&front.audio);
    pal3_audio_set_volumes(&front.audio,front.config.music_volume,front.config.sfx_volume);
    pal3_movie_init(&front.movie);
    if (pal3_renderer_init(&front.renderer,pal3_asset_max_actor_vertices(assets))!=0)
        return 4;
    pal3_movie_bind_framebuffer(front.renderer.pixels,PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT);
    if (front_page_art(&front,FRONT_HOME)!=0) goto done;
    pal3_log_text("TITLE=OPEN");
    (void)pal3_audio_play_music(&front.audio,"PI01",-1);
    front.opened_ms=pal3_platform_time_ms();
    front_clouds_init(&front);
    front_page(&front,FRONT_HOME,front.opened_ms);
    for (;;) {
        u32 now=pal3_platform_time_ms();
        u32 actions;
        int activate=0, touch=-1, back=0;
        front_poll(&front);
        if (FRONT_CLOSING()) break;
        actions=front.input.pressed;
        if (!front.input.pointer_down) {
            front.touch_latched=0u;
            if (front.touch_armed) {
                front.touch_armed=0u;
                if (front.page==FRONT_HOME &&
                    front_button_at(&front,front.input.pointer_x,front.input.pointer_y)==(s32)front.selected) {
                    front.pending=(s32)front.selected;
                    front.pending_ms=now;
                }
            }
        } else if (front.input.accepting && !front.touch_latched) {
            front.touch_latched=1u;
            touch=1;
            back=front_inside(front.input.pointer_x,front.input.pointer_y,399,242,26,29);
        }
        if (front.page==FRONT_HOME) {
            static const u8 up[]={3,5,0,2,1,4}, down[]={2,4,3,0,5,1};
            static const u8 across[]={1,0,4,5,2,3};
            u32 old=front.selected;
            if (front.pending<0) {
                if (actions&PAL3_ACTION_UP) front.selected=up[front.selected];
                else if (actions&PAL3_ACTION_DOWN) front.selected=down[front.selected];
                else if (actions&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT)) front.selected=across[front.selected];
                if (touch>=0 || (front.input.pointer_down && front.input.pointer_moved)) {
                    int hit=front_button_at(&front,front.input.pointer_x,front.input.pointer_y);
                    if (hit>=0) {front.selected=(u32)hit;front.touch_armed=1u;}
                    else front.touch_armed=0u;
                }
                if (actions&PAL3_ACTION_CONFIRM) {
                    front.pending=(s32)front.selected;
                    front.pending_ms=now;
                }
                if (old!=front.selected) pal3_log_u32("FRONTEND=SELECT=",front.selected);
            }
            if (front.pending>=0 && now-front.pending_ms>=80u) {
                if(front.pending==0){choice=0;break;}
                if(front.pending==1) {
                    pal3_input_state_t quiet=front.input;
                    front.trial=pal3_memory_alloc(sizeof(*front.trial));
                    if(!front.trial){front.status="进度读取失败";front.pending=-1;continue;}
                    bda_memset(front.trial,0,sizeof(*front.trial));
                    pal3_menu_init(&front.load_menu);pal3_menu_open(&front.load_menu,&front.input);
                    front.load_menu.mode=PAL3_MENU_MODE_TITLE_LOAD;front.load_menu.ui_slot=front_load_slot;
                    front.load_menu.ui_first_slot=front_load_slot>=3u ? front_load_slot-2u:0u;
                    quiet.pressed=0u;quiet.pointer_down=0u;quiet.accepting=0u;
                    (void)pal3_game_ui_update(&front.load_menu,front.trial,assets,&quiet,&front.config,&front.audio);
                    front.status="";front_page(&front,FRONT_LOAD,now);
                }
                if (front.pending==5) {choice=4;break;}
                if(front.page==FRONT_HOME) {
                    front.status="";
                    front_page(&front,front.pending==2 ? FRONT_GALLERY :
                        front.pending==3 ? FRONT_CREDITS : FRONT_MINIGAMES,now);
                }
            } else if (actions&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)) break;
        } else if(front.page==FRONT_LOAD) {
            pal3_menu_command_t command=pal3_game_ui_update(&front.load_menu,front.trial,
                assets,&front.input,&front.config,&front.audio);
            if(command==PAL3_MENU_COMMAND_LOAD) {
                front_load_slot=front.load_menu.ui_slot;
                pal3_log_u32("TITLE_LOAD_SLOT=",front_load_slot);choice=1;break;
            }
            if(command==PAL3_MENU_COMMAND_EXIT)front.load_menu.open=0u;
            if(command==PAL3_MENU_COMMAND_EDGE_AA)front.config.edge_aa^=1u;
            if(command==PAL3_MENU_COMMAND_BILINEAR)front.config.bilinear_filter^=1u;
            if(command==PAL3_MENU_COMMAND_EDGE_AA || command==PAL3_MENU_COMMAND_BILINEAR)
                (void)pal3_config_save(&front.config);
            if(!front.load_menu.open) {
                front_load_slot=front.load_menu.ui_slot;pal3_game_ui_release();
                (void)front_restore_scene(&front,assets);front.status="";front_page(&front,FRONT_HOME,now);
            }
        } else if (front.page==FRONT_MOVIE) {
            int skip=(actions&(PAL3_ACTION_CONFIRM|PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)) || touch>=0;
            if (skip || now-front.update_ms>=33u) {
                int result;
                front.update_ms=now;
                result=pal3_movie_update(&front.movie,skip);
                if (result!=0) {
                    pal3_movie_close(&front.movie);
                    pal3_audio_stop_movie(&front.audio);
                    (void)pal3_audio_play_music(&front.audio,"PI01",-1);
                    front_page(&front,FRONT_GALLERY,now);
                }
            }
        } else if (front.page==FRONT_APPRAISE) {
            pal3_input_state_t reference=front.input;
            if (actions&PAL3_ACTION_MENU) reference.pressed|=PAL3_ACTION_CANCEL;
            /* This existing subgame uses the uniformly scaled reference UI. */
            pal3_input_use_navigation(&reference);
            if (pal3_sce_vm_appraise_step(front.trial_vm,assets,front.trial,&reference)<=0) {
                (void)front_restore_scene(&front,assets);
                front_page(&front,FRONT_HOME,now);
            }
        } else if (front.page==FRONT_SKI) {
            front.trial_actions|=actions;
            if (actions&PAL3_ACTION_MENU) back=1;
            if (now-front.update_ms>=33u && !back) {
                pal3_input_state_t step_input=front.input;
                u32 steps=0u;
                step_input.pressed=front.trial_actions;
                front.trial_actions=0u;
                /* Run the original 30 Hz course independently of draw rate.
                 * Bound recovery after an OS stall to avoid a large jump. */
                while (now-front.update_ms>=33u && steps++<4u) {
                    front.update_ms+=33u;
                    pal3_game_update(front.trial,assets,&step_input);
                    step_input.pressed=0u;
                    if (front.trial->sailing_reached_exit) {back=1;break;}
                }
                if (now-front.update_ms>=33u)front.update_ms=now;
            }
            if (back) {
                if (front_restore_scene(&front,assets)!=0) goto done;
                front_page(&front,FRONT_HOME,now);
            }
        } else if (back || (actions&(PAL3_ACTION_CANCEL|PAL3_ACTION_MENU))) {
            front.status="";
            front_page(&front,FRONT_HOME,now);
        } else if (front.page==FRONT_GALLERY) {
            if (actions&PAL3_ACTION_LEFT) front.gallery_selected=(front.gallery_selected+51u)%52u;
            if (actions&PAL3_ACTION_RIGHT) front.gallery_selected=(front.gallery_selected+1u)%52u;
            if (actions&PAL3_ACTION_UP) front.gallery_selected=(front.gallery_selected+44u)%52u;
            if (actions&PAL3_ACTION_DOWN) front.gallery_selected=(front.gallery_selected+8u)%52u;
            if (touch>=0) {
                for (index=0u;index<52u;++index) {
                    s32 x,y;
                    front_gallery_rect(index,&x,&y);
                    if (front_inside(front.input.pointer_x,front.input.pointer_y,x,y,39,29)) {
                        front.gallery_selected=index; activate=1; break;
                    }
                }
            }
            if (activate || (actions&PAL3_ACTION_CONFIRM)) {
                pal3_audio_stop_music(&front.audio);
                if (pal3_movie_open(&front.movie,pal3_front_movies[front.gallery_selected])==0) {
                    (void)pal3_audio_play_movie(&front.audio,pal3_front_movies[front.gallery_selected]);
                    front_page(&front,FRONT_MOVIE,now);
                } else {
                    front.status="动画读取失败";
                    (void)pal3_audio_play_music(&front.audio,"PI01",-1);
                }
            }
        } else if (front.page==FRONT_CREDITS) {
            if (now-front.update_ms>=80u) {++front.credits_scroll;front.update_ms=now;}
            if (actions&PAL3_ACTION_UP) front.credits_scroll-=24;
            if (actions&PAL3_ACTION_DOWN) front.credits_scroll+=24;
            if (front.credits_scroll < -20) front.credits_scroll=-20;
            if (front.credits_scroll>496+FRONT_CREDITS_HEADER_HEIGHT) front.credits_scroll=-20;
        } else if (front.page==FRONT_MINIGAMES) {
            if (actions&(PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT|PAL3_ACTION_UP|PAL3_ACTION_DOWN))
                front.mini_selected^=1u;
            if (touch>=0) {
                for (index=0u;index<2u;++index)
                    if (front_inside(front.input.pointer_x,front.input.pointer_y,
                            118+(s32)index*130,84,114,147)) {
                        front.mini_selected=index; activate=1; break;
                    }
            }
            if (activate || (actions&PAL3_ACTION_CONFIRM)) {
                front.status="";
                if (front_begin_trial(&front,assets,now)!=0) {
                    if (front_restore_scene(&front,assets)!=0) goto done;
                    front.status="小游戏读取失败";
                }
            }
        }
        pal3_audio_pump(&front.audio);
        if (now-front.draw_ms>=33u || actions || touch>=0) {
            front_draw_page(&front,assets,now);
            (void)pal3_platform_present(platform,pal3_renderer_pixels(&front.renderer),front.config.rotation);
            front.draw_ms=now;
        }
    }
done:
    pal3_game_ui_release();
    (void)front_restore_scene(&front,assets);
    pal3_movie_close(&front.movie);
    pal3_audio_shutdown(&front.audio);
    for (index=0u;index<ART_COUNT;++index) pal3_asset_unload_image(&front.art[index]);
    pal3_renderer_shutdown(&front.renderer);
    pal3_log_u32("TITLE=CHOICE=",(u32)choice);
    return choice;
}
