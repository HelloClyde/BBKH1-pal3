#include "h1_sdk.h"
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_input.h"
#include "pal3_accel.h"
#include "pal3_clock_control.h"
volatile h1pal3_stats_t h1pal3_stats={.magic=0x334c4150u,.version=1};
static volatile u32 *lcd;
static unsigned opened, timer_started, closing, combo_start, combo_active;
static unsigned view_width=480, view_height=272, view_left, view_top;
static unsigned logical_width=480, logical_height=272;
static u16 xmap[480],ymap[272],previous[480*272];
static u32 output_row[480];
static unsigned previous_valid;
static u16 touch_x,touch_y;
static int touch_active;
static bda_gui_raw_event_t events[64];
static unsigned event_head,event_tail;
extern void h1pal3_compat_shutdown(void);
static void *gui(unsigned offset) { return h1_runtime_entry(h1_runtime_table(H1_RUNTIME_GUI_TABLE_SLOT),offset); }
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
#if defined(PAL3_DMA_PRESENT) && PAL3_DMA_PRESENT
#error LCD565 and DMA presentation require separate ownership
#endif
#include "pal3_lcd565.inc"
static unsigned lcd565_requested,lcd565_unavailable;
/* magic/version/native565 frames/dirty rows/bytes copied to LCD */
volatile u32 h1pal3_lcd565_present_stats[5]={0x50334642u,1u};
int h1pal3_video_native32(void) {
    lcd565_requested=0;
    if(h1_lcd565_stats[1]) {
        int ok=h1_lcd565_close();previous_valid=0;
        if(!ok)h1pal3_stats.error=14;
    }
    return h1_lcd565_stats[1]==0u;
}
void h1pal3_lcd565_request(int enabled) {
    if(enabled)lcd565_requested=1u;else (void)h1pal3_video_native32();
}
static int lcd565_present(const u16 *pixels,unsigned *changed) {
    if(!lcd565_requested || lcd565_unavailable || !h1_lcd565_enabled || closing)return 0;
    u32 source=(u32)pixels&0x1fffffffu,destination=(u32)lcd&0x1fffffffu;
    if(source>0x4000000u-480u*272u*2u ||
       (source<destination+480u*272u*4u && destination<source+480u*272u*2u))return -1;
    if(!h1_lcd565_owns((const void *)lcd)) {
        if(!h1_lcd565_stage((u32 *)lcd)) {
            lcd565_unavailable=1u;
            return h1_lcd565_stats[1]? -1:0;
        }
        previous_valid=0;
    }
    for(unsigned y=0;y<272u;++y) {
        const u16 *source=pixels+y*480u;u16 *old=previous+y*480u;
        unsigned dirty=!previous_valid;
        if(!dirty)for(unsigned x=0;x<480u;++x)if(old[x]!=source[x]){dirty=1u;break;}
        if(dirty) {
            bda_memcpy((u16 *)lcd+y*480u,source,960u);
            bda_memcpy(old,source,960u);++*changed;
        }
    }
    if(!h1_lcd565_commit()) {
        lcd565_unavailable=1u;previous_valid=0;
        return h1_lcd565_stats[1]? -1:0;
    }
    ++h1pal3_lcd565_present_stats[2];h1pal3_lcd565_present_stats[3]+=*changed;
    h1pal3_lcd565_present_stats[4]+=*changed*960u;
    return 1;
}
#endif
#if defined(PAL3_DMA_PRESENT) && PAL3_DMA_PRESENT && defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
#define PAL3_DMA_PRESENT_ACTIVE 1
#include "pal3_dma_present.inc"
#endif
static unsigned native_code(unsigned key) {
    static const u8 codes[43]={0,16,17,18,19,20,21,22,30,31,32,33,34,35,36,104,44,45,46,47,48,49,109,57,1,28,105,108,106,23,24,25,37,38,86,106,50,103,111,28,105,1,42};
    return key<43 ? codes[key] : 0;
}
static int key_down(unsigned key) {
    typedef int (*fn)(unsigned);
    fn query=(fn)gui(0x9d8);unsigned code=native_code(key);
    return code && query ? query(code)!=0 : 0;
}
static int key_value(int value) {
    switch(value) {
        case H1_KEY_UP:return BDA_KEY_UP;case H1_KEY_DOWN:return BDA_KEY_DOWN;
        case H1_KEY_LEFT:return BDA_KEY_LEFT;case H1_KEY_RIGHT:return BDA_KEY_RIGHT;
        case H1_KEY_ENTER:case H1_KEY_CONFIRM:case H1_KEY_Z:case H1_KEY_SPACE:return BDA_KEY_ENTER;
        case H1_KEY_ESCAPE:case H1_KEY_X:return BDA_KEY_ESCAPE;
        default:return 0;
    }
}
static void enqueue(int code,int value) {
    unsigned next=(event_tail+1)%64;
    if(next==event_head) { event_head=(event_head+1)%64; }
    events[event_tail].code=code;events[event_tail].value=value;event_tail=next;
}
static int sample_touch(void) {
    typedef void (*fn)(u16 *,u16 *);
    const u32 *code=gui(0x6c0);u16 x=65535,y=65535;
    if(!code || code[0]!=0x27bdffa8u || code[1]!=0xafbf0050u || code[4]!=0x00a0b821u || code[5]!=0x0080b021u) return 0;
    ((fn)code)(&x,&y);
    if(x>=480 || y>=272) return 0;
    if(x<view_left || y<view_top || x>=view_left+view_width || y>=view_top+view_height) return 0;
    touch_x=(u16)((x-view_left)*logical_width/view_width);
    touch_y=(u16)((y-view_top)*logical_height/view_height);
    return 1;
}
void h1pal3_platform_init(void) {
    h1_timer_start();timer_started=1;
    h1pal3_set_view(PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT);
}
unsigned h1pal3_milliseconds(void) { return timer_started ? h1_timer_read_ms() : 0; }
int h1pal3_is_closing(void) { return closing!=0; }
u32 h1pal3_keyboard_actions(void) {
    u32 actions=0;
    int left=key_down(H1_KEY_A),right=key_down(H1_KEY_D);
    int up=key_down(H1_KEY_W),down=key_down(H1_KEY_S);
    if(left!=right)actions|=left ? PAL3_ACTION_LEFT : PAL3_ACTION_RIGHT;
    if(up!=down)actions|=up ? PAL3_ACTION_UP : PAL3_ACTION_DOWN;
    if(key_down(H1_KEY_M))actions|=PAL3_ACTION_MENU;
    return actions;
}
void h1pal3_pump(void) {
    unsigned i;int combo;
    if(!opened)return;
    for(i=0;i<32;++i) {
        int code=-1,value=-1,mapped;
        h1_event_fetch(&code,&value);
        if(code==-1 && value==-1)break;
        if(code==H1_EVENT_KEY_DOWN || code==H1_EVENT_KEY_UP) {
            if(code==H1_EVENT_KEY_DOWN) { ++h1pal3_stats.keys; if(value==H1_KEY_BACK)closing=1; }
            mapped=key_value(value);if(mapped)enqueue(code,mapped);
        } else if(code==11) { /* H1 DOWN is 11; source SDK DOWN is 8. */
            if(sample_touch()) { touch_active=1;enqueue(BDA_INPUT_EVENT_TOUCH_DOWN,0);++h1pal3_stats.taps; }
        } else if(code==12 && touch_active) {
            sample_touch();enqueue(BDA_INPUT_EVENT_TOUCH_MOVE,0);
        } else if(code==8 && touch_active) {
            sample_touch();touch_active=0;enqueue(BDA_INPUT_EVENT_TOUCH_UP,0);
        }
    }
    combo=key_down(H1_KEY_ENTER) && key_down(H1_KEY_ESCAPE);
    if(combo) { if(!combo_active) { combo_start=h1pal3_milliseconds();combo_active=1; }
        else if(h1pal3_milliseconds()-combo_start>=1500)closing=1;
    } else combo_active=0;
}
int bda_gui_raw_event_fetch(bda_gui_raw_event_t *event) {
    if(!event)return -1;
    if(event_head==event_tail)h1pal3_pump();
    if(event_head==event_tail) {event->code=-1;event->value=-1;return -1;}
    *event=events[event_head];event_head=(event_head+1)%64;return event->code;
}
int bda_gui_input_packet(bda_gui_input_packet_t *p) {
    if(!p)return -1;
    p->bytes[0]=key_down(H1_KEY_RIGHT);p->bytes[1]=key_down(H1_KEY_LEFT);
    p->bytes[2]=key_down(H1_KEY_DOWN);p->bytes[3]=key_down(H1_KEY_UP);
    p->bytes[4]=key_down(H1_KEY_ESCAPE)||key_down(H1_KEY_X);
    p->bytes[5]=key_down(H1_KEY_ENTER)||key_down(H1_KEY_Z)||key_down(H1_KEY_SPACE);
    return 0;
}
void bda_gui_touch_position(u16 *x,u16 *y) { if(touch_active)sample_touch();if(x)*x=touch_x;if(y)*y=touch_y; }
void h1pal3_set_view(unsigned width,unsigned height) {
    unsigned i;
    if(!width || !height || width>480 || height>272)return;
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return;
#endif
    logical_width=width;logical_height=height;
    if(width*272>height*480) { view_width=480;view_height=height*480/width; }
    else { view_height=272;view_width=width*272/height; }
    view_left=(480-view_width)/2;view_top=(272-view_height)/2;
    for(i=0;i<view_width;++i)xmap[i]=(u16)(i*width/view_width);
    for(i=0;i<view_height;++i)ymap[i]=(u16)(i*height/view_height);
    previous_valid=0;
    if(lcd)for(i=0;i<480*272;++i)lcd[i]=0;
}
int h1pal3_video_open(void) {
    typedef int (*open_fn)(void);typedef volatile u32 *(*buffer_fn)(u16 *,void *);
    u16 info[6]={0};open_fn open=(open_fn)gui(0x84c);buffer_fn buffer=(buffer_fn)gui(0x8f4);
    if(opened)return 1;
    if(!open || !buffer || !open())return 0;
    opened=1;lcd=buffer(info,0);
    if(!lcd || info[1]!=480 || info[2]!=272 || info[3]!=1920 || info[5]!=32) {h1pal3_stats.error=11;h1pal3_video_close();return 0;}
    h1pal3_set_view(logical_width,logical_height);return 1;
}
void h1pal3_video_close(void) {
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return;
#endif
#ifdef PAL3_DMA_PRESENT_ACTIVE
    if(!dma_present_close())return;
#endif
    typedef int (*fn)(void);
    if(opened) { fn close=(fn)gui(0x850);if(close)close(); }
    opened=0;lcd=0;previous_valid=0;
}
int h1pal3_present_rgb565(const u16 *pixels,unsigned width,unsigned height,unsigned pitch) {
    unsigned y,x,changed=0,last_source=~0u,last_changed=0;
    if(!lcd || !pixels || !width || !height || pitch<width || width>480 || height>272)return -1;
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if((width!=480u || height!=272u || pitch!=480u) && !h1pal3_video_native32())return -1;
#endif
    if(logical_width!=width || logical_height!=height)h1pal3_set_view(width,height);
    if(width==480 && height==272 && pitch==480 && view_width==480 && view_height==272) {
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
        int native565=lcd565_present(pixels,&changed);
        if(native565) {
            if(native565<0){h1pal3_stats.error=14;return -1;}
            previous_valid=1;++h1pal3_stats.frames;
            if(!changed)++h1pal3_stats.presents_skipped;
            return 0;
        }
        if(!h1pal3_video_native32())return -1;
#endif
#ifdef PAL3_DMA_PRESENT_ACTIVE
        int dma_result=dma_present_native(pixels,&changed);
        if(dma_result){
            if(dma_result<0)return -1;
            previous_valid=1;++h1pal3_stats.frames;
            if(!changed)++h1pal3_stats.presents_skipped;
            return 0;
        }
        ++pal3_dma_present_diag[9];
#endif
        for(y=0;y<272;++y) {
            const u16 *source=pixels+y*480;u16 *old=previous+y*480;
            unsigned dirty=!previous_valid;
            if(!dirty)for(x=0;x<480;++x)if(old[x]!=source[x]){dirty=1;break;}
            if(dirty){
#if defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
                pal3_accel_rgb565_copy((u32 *)(lcd+y*480),source,480,old);
#else
                pal3_accel_rgb565((u32 *)(lcd+y*480),source,480);
                bda_memcpy(old,source,960);
#endif
                ++changed;}
        }
        previous_valid=1;++h1pal3_stats.frames;
        if(!changed)++h1pal3_stats.presents_skipped;
        return 0;
    }
    for(y=0;y<view_height;++y) {
        unsigned sy=ymap[y];const u16 *source=pixels+sy*pitch;u16 *old=previous+sy*width;
        if(sy!=last_source) {
            unsigned dirty=!previous_valid;
            if(!dirty)for(x=0;x<width;++x)if(old[x]!=source[x]) { dirty=1;break; }
            if(dirty) {
                if(view_width==width)pal3_accel_rgb565(output_row,source,width);
                else for(x=0;x<view_width;++x) {unsigned c=source[xmap[x]],r=c>>11,g=(c>>5)&63,b=c&31;
                    output_row[x]=(((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|(b<<3)|(b>>2);}
                bda_memcpy(old,source,width*2);
            }
            last_source=sy;last_changed=dirty;
        }
        if(last_changed) { volatile u32 *destination=lcd+(y+view_top)*480+view_left;
            for(x=0;x<view_width;++x)destination[x]=output_row[x];
            ++changed;
        }
    }
    previous_valid=1;++h1pal3_stats.frames;
    if(!changed)++h1pal3_stats.presents_skipped;
    return 0;
}
void h1pal3_platform_shutdown(void) {
    bda_audio_stop();
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return;
#endif
#if PAL3_CPU_MHZ > 336
    (void)h1pal3_clock_stop();
#endif
    h1pal3_compat_shutdown();h1pal3_video_close();
    if(timer_started) {h1_timer_stop();timer_started=0;}
}
void h1pal3_shutdown(void) { h1pal3_platform_shutdown(); }
