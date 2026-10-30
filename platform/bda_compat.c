#include "bda_sdk.h"
#include "h1_sdk.h"
#include "h1_platform.h"

/* All allocations/handles belong to this application and are reclaimed on exit. */
typedef union allocation {
    struct { union allocation *next, *previous; unsigned size, magic; } h;
    uint64_t alignment;
} allocation;
static allocation *allocations;
static int files[64];
static bda_frame_desc_t frame;
static int frame_valid, frame_detached;
static const char data_prefix[] = "A:\\\xD3\xA6\xD3\xC3\\\xCA\xFD\xBE\xDD\\\xD3\xCE\xCF\xB7\\PAL3\\";

void *bda_memset(void *p, int c, bda_size_t n) { return h1_memset(p, c, n); }
void *bda_memcpy(void *p, const void *q, bda_size_t n) { return h1_memcpy(p, q, n); }
void *memset(void *p, int c, size_t n) { return bda_memset(p, c, n); }
void *memcpy(void *p, const void *q, size_t n) { return bda_memcpy(p, q, n); }
void *memmove(void *p, const void *q, size_t n) {
    u8 *d = p; const u8 *s = q;
    if (d > s && (size_t)(d-s) < n) { while (n) { --n; d[n] = s[n]; } }
    else bda_memcpy(p, q, n);
    return p;
}
int memcmp(const void *p, const void *q, size_t n) {
    const u8 *a=p, *b=q;
    while (n--) { if (*a != *b) return (int)*a - (int)*b; ++a; ++b; }
    return 0;
}
size_t strlen(const char *p) { const char *e=p; while (*e) ++e; return (size_t)(e-p); }
void *bda_alloc(bda_size_t size) {
    allocation *p;
    if (!size || size > 0x7fffffffu - sizeof(*p)) return 0;
    p = h1_alloc(size + sizeof(*p));
    if (!p || (u32)p == 0xffffffffu) return 0;
    p->h.next=allocations; p->h.previous=0; p->h.size=size; p->h.magic=0x50334831u;
    if (allocations) allocations->h.previous=p;
    allocations=p;
    h1pal3_stats.allocated_bytes += size;
    if (h1pal3_stats.allocated_bytes > h1pal3_stats.peak_allocated_bytes)
        h1pal3_stats.peak_allocated_bytes=h1pal3_stats.allocated_bytes;
    return p+1;
}
void bda_free(void *pointer) {
    allocation *p;
    if (!pointer) return;
    p=(allocation *)pointer-1;
    if (p->h.magic != 0x50334831u) { h1pal3_stats.error=21; return; }
    if (p->h.previous) p->h.previous->h.next=p->h.next; else allocations=p->h.next;
    if (p->h.next) p->h.next->h.previous=p->h.previous;
    h1pal3_stats.allocated_bytes-=p->h.size; p->h.magic=0; h1_free(p);
}
int bda_fs_file_is_valid(int f) { return f && f != -1; }
int bda_fs_fopen_raw(const char *path, const char *mode) {
    char native[512]; const char *selected=path; unsigned i, n=0; int file;
    if (!path || !mode) return 0;
    /* Preserve original logical resource paths while installing under H1's data tree. */
    if ((path[0]=='A'||path[0]=='a'||path[0]=='B'||path[0]=='b') && path[1]==':' && path[2]=='\\' &&
        (path[3]=='P'||path[3]=='p') && (path[4]=='A'||path[4]=='a') &&
        (path[5]=='L'||path[5]=='l') && path[6]=='3' && (path[7]=='\\'||path[7]=='/')) {
        for (i=0; data_prefix[i] && n+1<sizeof(native); ++i) native[n++]=data_prefix[i];
        native[0]=(path[0]=='B'||path[0]=='b')?'B':'A';
        for (i=8; path[i] && n+1<sizeof(native); ++i) native[n++]=path[i];
        if (path[i]) return 0;
        native[n]=0; selected=native;
    }
    for (i=0; i<64 && files[i]; ++i) {}
    if (i==64) return 0;
    file=(int)h1_fopen(selected, mode);
    if (!bda_fs_file_is_valid(file)) return 0;
    files[i]=file; return file;
}
int bda_fs_close_raw(int file) {
    unsigned i;
    if (!bda_fs_file_is_valid(file)) return -1;
    for (i=0; i<64; ++i) if (files[i]==file) { files[i]=0; return h1_fclose((h1_file *)file); }
    return -1;
}
int bda_fs_read_raw(int f, void *p, bda_size_t n) {
    unsigned got;
    if (!bda_fs_file_is_valid(f) || n>0x7fffffffu) return -1;
    got=h1_fread(p,1,n,(h1_file *)f);
    ++h1pal3_stats.io_reads;
    if (got>n) return -1;
    h1pal3_stats.io_bytes+=got; return (int)got;
}
int bda_fs_write_raw(int f, const void *p, bda_size_t n) {
    unsigned got;
    if (!bda_fs_file_is_valid(f) || n>0x7fffffffu) return -1;
    got=h1_fwrite(p,1,n,(h1_file *)f); return got>n ? -1 : (int)got;
}
int bda_fs_seek_raw(int f, s32 off, int mode) { return h1_fseek((h1_file *)f,off,mode); }
int bda_fs_tell_raw(int f) { return h1_ftell((h1_file *)f); }
int bda_msgbox(const char *title, const char *message) {
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return -1;
#endif
    return h1_message_box(0,message,title,0);
}
bda_handle_t bda_gui_register_frame_desc(bda_frame_desc_t *descriptor) {
    if (!descriptor || frame_valid || !h1pal3_video_open()) return 0;
    frame=*descriptor; frame_valid=1; frame_detached=0; return &frame;
}
int bda_gui_frame_activate(bda_handle_t f, u32 mode) {
    (void)mode;
    if (f != &frame || !frame_valid) return 0;
    if (frame.wndproc) frame.wndproc(f,BDA_MSG_DRAW_CONTEXT_ATTACH,0,0);
    return 1;
}
int bda_gui_frame_stop(bda_handle_t f) { return f==&frame && frame_valid; }
int bda_gui_frame_release(bda_handle_t f) {
    if (f!=&frame || !frame_valid) return 0;
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return 0;
#endif
    if (!frame_detached && frame.wndproc) frame.wndproc(f,BDA_MSG_DRAW_CONTEXT_DETACH,0,0);
    frame_detached=1; return 1;
}
void bda_gui_close_frame(bda_handle_t f) {
    if (f==&frame) { bda_gui_frame_release(f); frame_valid=0; h1pal3_video_close(); }
}
int bda_gui_default_proc(bda_handle_t f,u32 m,u32 w,u32 l) { (void)f;(void)m;(void)w;(void)l; return 0; }
int bda_gui_event_pump_frame_once(bda_gui_message_t *message,bda_handle_t f) {
    (void)message; h1pal3_pump();
    if (h1pal3_is_closing()) bda_gui_frame_release(f);
    return !frame_detached;
}
int bda_gui_framebuffer_acquire(bda_gui_framebuffer_t *fb) {
    if (!fb || !frame_valid) return -1;
    bda_memset(fb,0,sizeof(*fb)); fb->width=480;fb->height=272;fb->stride_bytes=960; return 0;
}
int bda_gui_framebuffer_present_rgb565(const bda_gui_framebuffer_t *fb,const u16 *p) {
    return fb ? h1pal3_present_rgb565(p,fb->width,fb->height,fb->stride_bytes/2) : -1;
}
void bda_gui_millisecond_timer_start(void) { /* Shared native clock is started once by runtime. */ }
void bda_gui_millisecond_timer_stop(void) { /* Runtime stops it only after complete cleanup. */ }
u32 bda_gui_millisecond_count(void) { return h1pal3_milliseconds(); }
u32 bda_gui_tick_count_25ms(void) { return h1pal3_milliseconds()/25u; }
void h1pal3_compat_shutdown(void) {
    unsigned i;
    if (frame_valid) bda_gui_close_frame(&frame);
    for (i=0;i<64;++i) if (files[i]) { h1_fclose((h1_file *)files[i]);files[i]=0; }
    while (allocations) bda_free(allocations+1);
}
void h1pal3_log(const char *s) {
    int f=bda_fs_fopen_raw("A:\\PAL3\\H1PORT.LOG","ab");
    if (f) { bda_fs_write_raw(f,s,(unsigned)strlen(s));bda_fs_write_raw(f,"\n",1);bda_fs_close_raw(f); }
}
