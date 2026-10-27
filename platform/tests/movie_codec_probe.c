/* Production movie API, native display, real clips, legacy streams and failures. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_movie.h"
#include "pal3_memory.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
static pal3_platform_t platform;
static pal3_movie_t movie;
static u16 *pixels;
volatile u32 pal3_movie_probe_step,pal3_movie_probe_result,pal3_movie_probe_checks,pal3_movie_probe_pixels;
volatile u32 pal3_movie_probe_cases[80][10];
#define CHECK(c,n) do{++pal3_movie_probe_checks;if(!(c)){pal3_movie_probe_result=(n);return(n);}}while(0)
int bda_main(void)
{
    u32 count,i,baseline;int list;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    pixels=pal3_memory_alloc(480u*272u*2u);CHECK(pixels,2);pal3_movie_probe_pixels=(u32)pixels;
    pal3_movie_init(&movie);pal3_movie_bind_framebuffer(pixels,480u*272u);baseline=pal3_memory_current();
    list=bda_fs_fopen_raw("A:\\PAL3\\movie\\cases.lst","rb");CHECK(bda_fs_file_is_valid(list),3);
    CHECK(bda_fs_read_raw(list,&count,4u)==4 && count<=80u,4);
    for(i=0;i<count;++i){
        char name[16];u32 flags,steps,w=0,h=0,version=0,frames=0,ticks=0;int status;
        bda_gui_raw_event_t event;
        CHECK(bda_fs_read_raw(list,name,16u)==16,5);CHECK(bda_fs_read_raw(list,&flags,4u)==4,6);CHECK(bda_fs_read_raw(list,&steps,4u)==4,7);
        status=pal3_movie_open(&movie,name);
        if(flags&4u){CHECK(status<0 && !movie.active,8);}
        else {
            CHECK(status==0 && movie.active && pal3_movie_pixels(&movie),9);
            w=movie.header.width;h=movie.header.height;version=movie.header.format_version;frames=movie.header.frame_count;
            if(flags&2u){CHECK(version==3u && movie.owns_pixels && w==88u && h==50u && movie.pixels[0]==0xf800u,10);}
            else CHECK(version==4u && w==480u && h==272u && !movie.owns_pixels && movie.pixels==pixels,11);
            if(flags&16u){status=pal3_movie_update(&movie,1);CHECK(status==1 && !movie.active,12);}
            else if(flags&(1u|8u)){
                while(movie.active && ticks++<steps*2u+4u)status=pal3_movie_update(&movie,0);
                CHECK(!movie.active && status==((flags&8u)?-1:1),13);
            } else {
                while(movie.frame_index<steps && ticks++<steps*2u+4u){status=pal3_movie_update(&movie,0);CHECK(status==0,14);}
                CHECK(movie.frame_index==steps,15);
            }
            if(!(flags&2u))pal3_platform_present(&platform,pixels,PAL3_ROTATE_CW);
            pal3_movie_close(&movie);
        }
        CHECK(pal3_memory_current()==baseline && !pal3_memory_failed_allocations() && !pal3_memory_invalid_frees(),16);
        pal3_movie_probe_cases[i][0]=flags;pal3_movie_probe_cases[i][1]=frames;pal3_movie_probe_cases[i][2]=version;
        pal3_movie_probe_cases[i][3]=w;pal3_movie_probe_cases[i][4]=h;pal3_movie_probe_cases[i][5]=ticks;
        pal3_movie_probe_cases[i][6]=(u32)status;pal3_movie_probe_cases[i][7]=pal3_memory_high_water();
        pal3_movie_probe_step=i+1u;bda_gui_raw_event_fetch(&event);
    }
    bda_fs_close_raw(list);
    {
        pal3_renderer_t owner,other;u32 n,before=0u,after=0u;
        CHECK(!pal3_renderer_init(&owner,1u) && !pal3_renderer_init(&other,1u),18);
        pal3_movie_bind_framebuffer(owner.pixels,480u*272u);
        pal3_renderer_shutdown(&other);
        CHECK(!pal3_movie_open(&movie,"avc_mid_00") && !movie.owns_pixels && movie.pixels==owner.pixels,19);
        for(n=0u;n<480u*272u;++n)before+=owner.pixels[n];
        pal3_renderer_front_movie(&owner,&movie);
        for(n=0u;n<480u*272u;++n)after+=owner.pixels[n];
        CHECK(before && before==after,20);
        pal3_movie_close(&movie);pal3_renderer_shutdown(&owner);
        CHECK(!pal3_movie_open(&movie,"avc_mid_00") && movie.owns_pixels,21);
        pal3_movie_close(&movie);CHECK(pal3_memory_current()==baseline,22);
    }
    pal3_movie_bind_framebuffer(0,0);pal3_memory_free(pixels);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current(),17);pal3_movie_probe_result=0x600du;return 0;
}
