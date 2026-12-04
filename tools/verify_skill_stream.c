/* Host-only verification through the production decoder. Optional argv[3]
 * compares every frame/texture against an original bank using the other slot. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pal3_skill_visual.h"
typedef struct bank_file {FILE *file;u32 size,count,*rows;} bank_file_t;
static bank_file_t banks[2];
static unsigned selected;
static const char *loose_root;
static unsigned live,bytes,peak,reads;
static unsigned long long read_bytes;
void *bda_memcpy(void *d,const void *s,bda_size_t n){return memcpy(d,s,n);}
void *bda_memset(void *d,int c,bda_size_t n){return memset(d,c,n);}
void *pal3_memory_alloc(u32 n)
{
    u32 *p=malloc(n+4u);if(!p)return 0;
    *p=n;++live;bytes+=n;if(bytes>peak)peak=bytes;return p+1;
}
void pal3_memory_free(void *p){if(p){u32 *q=(u32 *)p-1;--live;bytes-=*q;free(q);}}
int pal3_combo_actor_prepare(pal3_asset_bundle_t *a,u16 combo){(void)a;(void)combo;return 0;}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{(void)p;(void)type;return 0;}
static int read_loose(const char *logical,u32 offset,void *out,u32 size,u32 *total)
{
    if(!loose_root)return 0;
    char path[2048];snprintf(path,sizeof(path),"%s/%s",loose_root,logical+8);
    for(u32 i=0;path[i];++i)if(path[i]=='\\')path[i]='/';
    FILE *file=fopen(path,"rb");if(!file)return 0;
    fseek(file,0,SEEK_END);long length=ftell(file);
    if(length<0 || offset>(u32)length || size>(u32)length-offset){fclose(file);return 0;}
    if(total)*total=(u32)length;
    ++reads;read_bytes+=size;
    int ok=fseek(file,(long)offset,SEEK_SET)==0 && fread(out,1,size,file)==size;
    fclose(file);return ok;
}
int pal3_asset_read_slice(const char *logical,u32 offset,void *out,u32 size,u32 *total)
{
    bank_file_t *b=banks+selected;
    if(memcmp(logical,"A:\\PAL3\\",8))return 0;
    u32 hash=2166136261u;
    for(u32 i=8;logical[i];++i){unsigned char c=(unsigned char)logical[i];if(c=='\\')c='/';hash=(hash^c)*16777619u;}
    u32 lo=0,hi=b->count;
    while(lo<hi){u32 mid=lo+(hi-lo)/2u;if(b->rows[mid*3u]<hash)lo=mid+1u;else hi=mid;}
    if(lo==b->count || b->rows[lo*3u]!=hash)return read_loose(logical,offset,out,size,total);
    u32 start=b->rows[lo*3u+1u],n=b->rows[lo*3u+2u];
    if(start>b->size || n>b->size-start || size>1048576u || offset>n || size>n-offset)return 0;
    if(total)*total=n;
    ++reads;read_bytes+=size;
    return fseek(b->file,(long)(start+offset),SEEK_SET)==0 && fread(out,1,size,b->file)==size;
}
static int open_bank(bank_file_t *b,const char *path)
{
    b->file=fopen(path,"rb");if(!b->file)return 0;
    fseek(b->file,0,SEEK_END);b->size=(u32)ftell(b->file);rewind(b->file);
    u32 h[6];if(fread(h,1,24,b->file)!=24 || h[0]!=PAL3_MAGIC_RESOURCE_BUNDLE ||
        h[1]!=1u || !h[2] || h[2]>4096u || h[3]!=24u || h[5]!=b->size)return 0;
    b->count=h[2];b->rows=malloc(b->count*12u);
    return b->rows && fread(b->rows,12,b->count,b->file)==b->count;
}
static int compare_textures(void)
{
    for(u32 i=0;i<256u;++i) {
        const pal3_performance_texture_t *a=pal3_skill_visual_texture(0,i),*b=pal3_skill_visual_texture(1,i);
        if(!a || !b)return a==b;
        if(memcmp(a,b,sizeof(*a)))return 0;
        u32 n=a->width*a->height;
        if(memcmp(pal3_skill_visual_pixels(0)+a->first_pixel,pal3_skill_visual_pixels(1)+b->first_pixel,n*2u) ||
           memcmp(pal3_skill_visual_alpha(0)+a->first_alpha,pal3_skill_visual_alpha(1)+b->first_alpha,n))return 0;
    }
    return 1;
}
int main(int argc,char **argv)
{
    int compare=0;
    if(argc<3)return 2;
    for(int i=3;i<argc;++i) {
        if(!memcmp(argv[i],"--loose",8u) && i+1<argc)loose_root=argv[++i];
        else if(!compare && open_bank(banks+1,argv[i]))compare=1;
        else return 2;
    }
    if(!open_bank(banks,argv[1]))return 2;
    FILE *groups=fopen(argv[2],"r");if(!groups)return 2;
    unsigned group,passed=0,frames=0;unsigned long long total_quads=0;
    while(fscanf(groups,"%u",&group)==1) {
        selected=0;
        u32 duration=pal3_skill_visual_prepare(0,group);
        if(!duration){fprintf(stderr,"group %u prepare failed\n",group);return 1;}
        if(compare){selected=1;u32 other=pal3_skill_visual_prepare(1,group);if(!other || other>duration || !compare_textures())return 1;}
        for(u32 age=0;age<duration;++age) {
            const pal3_performance_quad_t *q;u32 n;
            selected=0;
            if(pal3_skill_visual_frame(0,age,&q,&n)<0){fprintf(stderr,"group %u frame %u failed\n",group,age);return 1;}
            if(compare) {
                const pal3_performance_quad_t *other;u32 m;selected=1;
                if(pal3_skill_visual_frame(1,age,&other,&m)<0 || n!=m || (n && memcmp(q,other,n*64u)))return 1;
            }
            ++frames;total_quads+=n;
        }
        for(u32 i=0;i<3u;++i) {
            u32 age=i==0u ? duration-1u : i==1u ? duration/2u : 0u;
            const pal3_performance_quad_t *q;u32 n;selected=0;
            if(pal3_skill_visual_frame(0,age,&q,&n)<0)return 1;
            u32 before=reads;
            if(pal3_skill_visual_frame(0,age,&q,&n)<0 || reads!=before)return 1;
            if(compare) {
                const pal3_performance_quad_t *other;u32 m;selected=1;
                if(pal3_skill_visual_frame(1,age,&other,&m)<0 || n!=m || (n && memcmp(q,other,n*64u)))return 1;
            }
        }
        pal3_skill_visual_release();if(live || bytes)return 1;++passed;
    }
    fclose(groups);for(u32 i=0;i<(compare ? 2u : 1u);++i){fclose(banks[i].file);free(banks[i].rows);}
    printf("groups=%u frames=%u quads=%llu peak_resident=%u reads=%u read_bytes=%llu leaks=%u identical=%u\n",passed,frames,total_quads,peak,reads,read_bytes,live,compare);
    return passed ? 0 : 1;
}
