/* Runs the actual cross-compiled platform through modeled H1 services. */
#include "bda_sdk.h"
#include "h1_platform.h"
volatile unsigned h1pal3_probe_result;
#define CHECK(test,code) do { if(!(test)) {h1pal3_probe_result=(code);return (code);} } while(0)
int bda_main(void) {
    unsigned i;u16 *pixels=bda_alloc(480*272*2);bda_gui_input_packet_t packet;
    bda_gui_raw_event_t event;u16 x=0,y=0;s16 samples[512];char bytes[4]={0};int file;
    CHECK(pixels,1);CHECK(h1pal3_video_open(),2);
    for(i=0;i<480*272;++i)pixels[i]=(u16)i;
    CHECK(!h1pal3_present_rgb565(pixels,480,272,480),3);
    CHECK(!h1pal3_present_rgb565(pixels,480,272,480),4);
    CHECK(h1pal3_stats.presents_skipped==1,5);
    pixels[20*480+100]^=0xffff;
    CHECK(!h1pal3_present_rgb565(pixels,480,272,480),6);
    CHECK(!bda_gui_input_packet(&packet) && packet.bytes[3] && packet.bytes[5],7);
    CHECK(bda_gui_raw_event_fetch(&event)==9 && event.value==BDA_KEY_RIGHT,8);
    CHECK(bda_gui_raw_event_fetch(&event)==10 && event.value==BDA_KEY_RIGHT,9);
    CHECK(bda_gui_raw_event_fetch(&event)==BDA_INPUT_EVENT_TOUCH_DOWN,10);
    CHECK(bda_gui_raw_event_fetch(&event)==BDA_INPUT_EVENT_TOUCH_MOVE,11);
    CHECK(bda_gui_raw_event_fetch(&event)==BDA_INPUT_EVENT_TOUCH_UP,12);
    bda_gui_touch_position(&x,&y);CHECK(x==240 && y==136,13);
    file=bda_fs_fopen_raw("A:\\PAL3\\probe.bin","rb");CHECK(file,14);
    CHECK(bda_fs_read_raw(file,bytes,4)==4 && bytes[0]=='P' && bytes[3]=='3',15);
    CHECK(bda_fs_seek_raw(file,-2,BDA_SEEK_END)==2,16);
    CHECK(bda_fs_read_raw(file,bytes,4)==2 && bytes[0]=='L' && bytes[1]=='3',17);
    CHECK(bda_fs_close_raw(file)==0,18);
    file=bda_fs_fopen_raw("A:\\PAL3\\probe-save.bin","wb");CHECK(file,19);
    CHECK(bda_fs_write_raw(file,"SAVE",4)==4,20);
    /* Leave this handle and the pixel allocation open to verify runtime ownership cleanup. */
    for(i=0;i<512;++i)samples[i]=14243;
    bda_audio_open_pcm(11025,16,1);
    for(i=0;i<5;++i) {CHECK(bda_audio_ready(),21);CHECK(bda_audio_write(samples,sizeof(samples))==sizeof(samples),22);}
    CHECK(!bda_audio_ready(),23);
    for(i=0;i<100;++i)bda_gui_millisecond_count();
    CHECK(bda_audio_ready(),24);CHECK(!h1pal3_stats.audio_underruns,25);
    h1pal3_probe_result=0x600d;return 0;
}
