#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/asset.c"
#define AROOT "A:\\" "\xd3\xa6\xd3\xc3" "\\" "\xca\xfd\xbe\xdd" "\\" "\xd3\xce\xcf\xb7" "\\PAL3\\"
#define BROOT "B:\\" "\xd3\xa6\xd3\xc3" "\\" "\xca\xfd\xbe\xdd" "\\" "\xd3\xce\xcf\xb7" "\\PAL3\\"
static const char *available[8];
static unsigned checks,opens,closes,a_reads,b_reads,probe_a,probe_b;
static char first_path[128];
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"resource path line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static int equal(const char *a,const char *b){while(*a && *a==*b){++a;++b;}return *a==*b;}
int bda_fs_file_is_valid(int f){return f && f!=-1;}
int bda_fs_close_raw(int f){CHECK(f>=10);++closes;return 0;}
void pal3_log_u32(const char *label,u32 value)
{CHECK(value<=2u);if(label[9]=='B')probe_b=value;else probe_a=value;}
int bda_fs_fopen_raw(const char *path,const char *mode)
{
    CHECK(equal(mode,"rb"));++opens;
    if(path[0]=='A')++a_reads;else if(path[0]=='B')++b_reads;else CHECK(0);
    if(opens==1u){unsigned i=0;do{first_path[i]=path[i];}while(path[i++] && i<128u);}
    for(unsigned i=0;i<8u && available[i];++i)if(equal(path,available[i]))return (int)i+10;
    return 0;
}
static void reset(void)
{
    for(unsigned i=0;i<8u;++i)available[i]=0;
    opens=closes=a_reads=b_reads=0;probe_a=probe_b=99u;g_resource_drive=0;
}
int main(void)
{
    reset();available[0]=BROOT "manifest.p3m";
    CHECK(pal3_asset_open_file("A:\\PAL3\\manifest.p3m")==10);
    CHECK(g_resource_drive=='B' && probe_b==1u && !a_reads && opens==2u && closes==1u);
    reset();available[0]=BROOT "MANIFEST.P3M";available[1]=BROOT "PAL3.PAK";
    available[2]=BROOT "AUDIO\\MOVIE\\PAL3OP.P3W";available[3]=AROOT "manifest.p3m";
    CHECK(pal3_asset_open_file("A:\\PAL3\\manifest.p3m")==10);
    CHECK(g_resource_drive=='B' && probe_b==2u && !a_reads && opens==4u && closes==1u);
    CHECK(equal(first_path,BROOT "manifest.p3m"));
    CHECK(pal3_asset_open_file("A:\\PAL3\\audio\\movie\\pal3op.p3w")==12);
    CHECK(!a_reads);unsigned before=opens;
    CHECK(pal3_asset_open_file("A:\\PAL3\\PAL3.PAK")==11 && opens==before+1u);
    CHECK(!pal3_asset_open_file("A:\\PAL3\\missing.p3i") && !a_reads);
    reset();available[0]=AROOT "manifest.p3m";
    CHECK(pal3_asset_open_file("A:\\PAL3\\manifest.p3m")==10);
    CHECK(g_resource_drive=='A' && probe_b==0u && probe_a==1u && b_reads==2u && a_reads==1u);
    reset();CHECK(!pal3_asset_open_file("A:\\PAL3\\manifest.p3m"));
    CHECK(probe_b==0u && probe_a==0u && a_reads==2u && b_reads==2u);
    before=opens;CHECK(pal3_resource_open_on_drive("A:\\OTHER\\manifest.p3m",'B')==-1 && opens==before);
    CHECK(pal3_resource_open_on_drive("A:\\PAL3\\manifest.p3m",'C')==-1 && opens==before);
    printf("resource path checks=%u; canonical/uppercase, GBK, A/B pinning, read-only and missing cases passed\n",checks);
    return 0;
}
