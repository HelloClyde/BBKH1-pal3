#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/audio.c"
extern char *strstr(const char *, const char *);

typedef struct fixture_file { unsigned char data[6000]; u32 size; int bad_seek, bad_read; } fixture_file_t;
typedef struct fixture_handle { fixture_file_t *file; u32 position; } fixture_handle_t;
static fixture_file_t files[5];
static fixture_handle_t handles[16];
const char *pal3_audio_music_lookup(const char *scene,const char *subscene,int combat) {
    (void)subscene;
    if(scene[0]=='!')return combat ? "absent" : "NONE";
    return combat ? "fx" : "bg";
}
static s16 captured[PAL3_AUDIO_BLOCK_SAMPLES];
static unsigned checks, open_handles, opened, closed, write_budget, output_rate, output_stops;
static int attenuation=7;
#define CHECK(c) do {++checks; if (!(c)) {fprintf(stderr,"audio check failed line %d: %s\n",__LINE__,#c);exit(1);}} while(0)

void *bda_memset(void *p,int value,bda_size_t size) {return memset(p,value,size);}
int bda_fs_file_is_valid(int file) {return file>0 && file<16 && handles[file].file!=NULL;}
int pal3_asset_open_file(const char *path) {
    int index=-1,i;
    if (strstr(path,"\\music\\bg.p3w")) index=0;
    else if (strstr(path,"\\sfx\\fx.p3w") || strstr(path,"\\music\\fx.p3w")) index=1;
    else if (strstr(path,"\\sfx\\cb501.p3w")) index=2;
    else if (strstr(path,"\\movie\\mv.p3w")) index=3;
    else if (strstr(path,"\\sfx\\bad.p3w")) index=4;
    if (index<0) return 0;
    for(i=1;i<16;++i) if(!handles[i].file) {
        handles[i].file=&files[index];handles[i].position=0;
        ++opened;++open_handles;return i;
    }
    return 0;
}
int bda_fs_close_raw(int file) {
    CHECK(bda_fs_file_is_valid(file));handles[file].file=NULL;--open_handles;++closed;return 0;
}
int bda_fs_read_raw(int file,void *out,bda_size_t bytes) {
    fixture_handle_t *h;u32 remaining;
    if(!bda_fs_file_is_valid(file)) return -1;
    h=&handles[file];
    if(h->file->bad_read && h->position>=sizeof(pal3_audio_header_t)) return -1;
    remaining=h->file->size-h->position;if(bytes>remaining)bytes=remaining;
    memcpy(out,h->file->data+h->position,bytes);h->position+=bytes;return (int)bytes;
}
int bda_fs_seek_raw(int file,s32 offset,int whence) {
    fixture_handle_t *h;s32 target;
    if(!bda_fs_file_is_valid(file))return -1;
    h=&handles[file];
    if(h->file->bad_seek && whence==BDA_SEEK_SET)return -1;
    target=(whence==BDA_SEEK_END?(s32)h->file->size:whence==BDA_SEEK_CUR?(s32)h->position:0)+offset;
    if(target<0 || (u32)target>h->file->size)return -1;
    h->position=(u32)target;return target;
}
u32 pal3_platform_time_ms(void) {static u32 time;return ++time;}
void pal3_log_text(const char *s) {(void)s;}
void pal3_log_u32(const char *s,u32 v) {(void)s;(void)v;}
void bda_audio_open_pcm(u32 rate,u32 bits,u32 channels) {CHECK(bits==16 && channels==1);output_rate=rate;}
int bda_audio_ready(void) {return write_budget!=0;}
int bda_audio_write(const void *p,bda_size_t size) {
    CHECK(write_budget>0 && size==sizeof(captured));--write_budget;memcpy(captured,p,size);return (int)size;
}
void bda_audio_stop(void) {++output_stops;}
int bda_audio_get_attenuation(void) {return attenuation;}
void bda_audio_set_attenuation(u32 value) {attenuation=(int)value;}

static void resource(unsigned index,u32 samples,u8 code) {
    pal3_audio_header_t header;
    memset(&files[index],0,sizeof(files[index]));memset(&header,0,sizeof(header));
    header.magic=PAL3_MAGIC_AUDIO;header.format_version=PAL3_AUDIO_VERSION;
    header.header_size=sizeof(header);header.sample_rate=11025;header.bits_per_sample=4;
    header.channels=1;header.sample_count=samples;
    files[index].size=sizeof(header)+(samples+1)/2;
    CHECK(files[index].size<=sizeof(files[index].data));
    memcpy(files[index].data,&header,sizeof(header));
    memset(files[index].data+sizeof(header),code,(samples+1)/2);
}
static void pump_one(pal3_audio_t *audio) {write_budget=1;memset(captured,0x55,sizeof(captured));pal3_audio_pump(audio);}
static void finish(pal3_audio_t *audio) {pal3_audio_shutdown(audio);CHECK(open_handles==0);CHECK(opened==closed);CHECK(attenuation==7);}

int main(void) {
    pal3_audio_t audio;unsigned i,blocks;
    resource(0,2048,0x11);resource(1,512,0x11);resource(2,1536,0x11);resource(3,512,0x11);
    pal3_audio_init(&audio);CHECK(pal3_audio_play_combo(&audio,"cb501")==0);
    CHECK(audio.combo.active && !audio.sfx.active && open_handles==1);
#ifdef H1PAL3_NATIVE
    CHECK(output_rate==11025);
#else
    CHECK(output_rate==22050);
#endif
    pump_one(&audio);
#ifdef H1PAL3_NATIVE
    for(i=0;i<512;++i)CHECK(captured[i]==(s16)(i+1));
    CHECK(audio.combo.sample_position==512);
#else
    for(i=0;i<512;++i)CHECK(captured[i]==(s16)(i/2+1));
    CHECK(audio.combo.sample_position==256);
#endif
    CHECK(pal3_audio_play_sfx(&audio,"fx",1)==0);pump_one(&audio);
    CHECK(audio.combo.active && audio.sfx.active && open_handles==2);
#ifdef H1PAL3_NATIVE
    for(i=0;i<512;++i)CHECK(captured[i]==(s16)(514+2*i));
    pump_one(&audio);CHECK(audio.combo.active && !audio.sfx.active && open_handles==1);
    for(i=0;i<512;++i)CHECK(captured[i]==(s16)(1025+i));
    pump_one(&audio);CHECK(!audio.combo.active && open_handles==0);
#endif
    finish(&audio);

    /* Source duration is one second; only final output-block padding is allowed. */
    resource(2,11025,0x00);pal3_audio_init(&audio);CHECK(pal3_audio_play_combo(&audio,"cb501")==0);
    for(i=0;i<100 && audio.combo.active;++i)pump_one(&audio);
    blocks=audio.blocks_written;
#ifdef H1PAL3_NATIVE
    CHECK(blocks==22);
#else
    CHECK(blocks==44);
#endif
    CHECK(open_handles==0);finish(&audio);

    /* Three-way summation clamps once, preserving an opposing-sign voice. */
    resource(0,2048,0x77);resource(1,2048,0x77);resource(2,2048,0xff);
    pal3_audio_init(&audio);CHECK(pal3_audio_play_music(&audio,"bg",1)==0);
    CHECK(pal3_audio_play_sfx(&audio,"fx",1)==0);CHECK(pal3_audio_play_combo(&audio,"cb501")==0);
    pump_one(&audio);for(i=100;i<512;++i)CHECK(captured[i]==32766);
    pal3_audio_stop_combo(&audio);CHECK(audio.music.active && audio.sfx.active && !audio.combo.active);
    pump_one(&audio);for(i=0;i<512;++i)CHECK(captured[i]==32767);
    CHECK(pal3_audio_play_combo(&audio,"cb501")==0);CHECK(open_handles==3);
    CHECK(pal3_audio_play_combo(&audio,"cb501")==0);CHECK(open_handles==3);
    CHECK(pal3_audio_play_combo(&audio,"missing")==-2);CHECK(open_handles==2 && !audio.combo.active);
    resource(4,32,0);files[4].data[0]=0;
    CHECK(pal3_audio_play_combo(&audio,"bad")==-3);CHECK(open_handles==2);
    resource(4,32,0);files[4].bad_seek=1;
    CHECK(pal3_audio_play_combo(&audio,"bad")==-4);CHECK(open_handles==2);
    resource(4,32,0);files[4].bad_read=1;
    CHECK(pal3_audio_play_combo(&audio,"bad")==0);pump_one(&audio);
    CHECK(!audio.combo.active && open_handles==2);finish(&audio);

    /* Movie retains its exclusive priority and discards stale combo tails. */
    resource(0,2048,0x11);resource(1,2048,0x11);resource(2,2048,0x11);
    pal3_audio_init(&audio);CHECK(pal3_audio_play_music(&audio,"bg",1)==0);
    CHECK(pal3_audio_play_sfx(&audio,"fx",1)==0);CHECK(pal3_audio_play_combo(&audio,"cb501")==0);
    CHECK(pal3_audio_play_movie(&audio,"mv")==0);pump_one(&audio);
    CHECK(audio.combo.sample_position==0 && audio.music.sample_position==0 && audio.sfx.sample_position==0);
    CHECK(captured[0]==1 && open_handles==3 && !audio.combo.active);
    pal3_audio_stop_combo(&audio);CHECK(audio.movie.active && audio.music.active && audio.sfx.active && open_handles==3);
    pal3_audio_stop_movie(&audio);CHECK(open_handles==2);finish(&audio);
    pal3_audio_stop_combo(NULL);CHECK(pal3_audio_play_combo(NULL,"cb501")==-1);
    CHECK(output_stops==4);
    {
        s16 reference[512];
        /* Music/effect sliders scale independent decoded streams. Muting
         * continues their clocks; changing volume never restarts a track. */
        pal3_audio_init(&audio);CHECK(!pal3_audio_play_music(&audio,"bg",1));
        pump_one(&audio);memcpy(reference,captured,sizeof(reference));finish(&audio);
        pal3_audio_init(&audio);pal3_audio_set_volumes(&audio,0,100);
        CHECK(!pal3_audio_play_music(&audio,"bg",1) && !pal3_audio_play_sfx(&audio,"fx",1));
        pump_one(&audio);for(i=0;i<512;++i)CHECK(captured[i]==reference[i]);
        CHECK(audio.music.sample_position>0);finish(&audio);
        pal3_audio_init(&audio);pal3_audio_set_volumes(&audio,100,50);
        CHECK(!pal3_audio_play_combo(&audio,"cb501"));pump_one(&audio);
        for(i=0;i<512;++i)CHECK(captured[i]==reference[i]/2);
        pal3_audio_set_volumes(&audio,0,0);pump_one(&audio);
        for(i=0;i<512;++i)CHECK(captured[i]==0);
        finish(&audio);
        /* A movie stays exclusive but follows the music slider too, so
         * the requested 10% default cannot jump to full scale in a video. */
        resource(3,2048,0x11);
        pal3_audio_init(&audio);CHECK(!pal3_audio_play_movie(&audio,"mv"));
        pump_one(&audio);memcpy(reference,captured,sizeof(reference));finish(&audio);
        pal3_audio_init(&audio);pal3_audio_set_volumes(&audio,10,100);
        CHECK(!pal3_audio_play_movie(&audio,"mv"));pump_one(&audio);
        for(i=0;i<512;++i)CHECK(captured[i]==(s16)((s32)reference[i]*10/100));
        u32 position=audio.movie.sample_position;
        pal3_audio_set_volumes(&audio,0,100);pump_one(&audio);
        for(i=0;i<512;++i)CHECK(captured[i]==0);
        CHECK(audio.movie.sample_position>position);finish(&audio);
    }
    {
        u32 position;int field;
        pal3_audio_init(&audio);CHECK(!pal3_audio_play_scene_music(&audio,"M00","room"));
        pump_one(&audio);position=audio.music.sample_position;field=audio.music.file;
        for(unsigned battle=0;battle<50u;++battle) {
            CHECK(!pal3_audio_begin_combat_music(&audio,"M00","room"));
            CHECK(audio.field_music.file==field && audio.field_music.sample_position==position && open_handles==2u);
            CHECK(pal3_audio_begin_combat_music(&audio,"M00","room")==-1);
            pump_one(&audio);CHECK(audio.field_music.sample_position==position);
            pal3_audio_end_combat_music(&audio);pal3_audio_end_combat_music(&audio);
            CHECK(audio.music.file==field && audio.music.sample_position==position && open_handles==1u);
        }
        CHECK(pal3_audio_begin_combat_music(&audio,"!","room")==-2);
        CHECK(audio.music.file==field && audio.music.sample_position==position && open_handles==1u);
        CHECK(!pal3_audio_begin_combat_music(&audio,"M00","room"));
        CHECK(!pal3_audio_play_combo(&audio,"cb501") && audio.field_music.file==field);
        CHECK(open_handles==3u);finish(&audio);
    }
    printf("audio combo checks=%u handles=%u\n",checks,open_handles);return 0;
}
