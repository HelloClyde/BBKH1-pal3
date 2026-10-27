#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/combo_camera.c"

static unsigned checks;
static pal3_pack_section_t section;
static pal3_asset_bundle_t assets;
static unsigned char storage[2048];
static unsigned char *data = storage + 7; /* Exercise unaligned LE reads. */
static pal3_combo_camera_pose_t pose, sentinel;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *pack, u32 type)
{ (void)pack; return section.type == type ? &section : NULL; }
static void put16(unsigned char *p, unsigned value)
{ p[0]=(unsigned char)value; p[1]=(unsigned char)(value>>8); }
static void put32(unsigned char *p, u32 value)
{ unsigned i; for(i=0;i<4;++i)p[i]=(unsigned char)(value>>(8*i)); }
static void valid_fixture(void)
{
    unsigned i;
    memset(storage,0,sizeof(storage)); memset(&assets,0,sizeof(assets));
    memcpy(data,"P3CM",4); put32(data+4,1); put32(data+8,7);
    put32(data+12,14); put32(data+16,30);
    for(i=0;i<7;++i) {
        unsigned char *entry=data+20+i*16, *frame=data+132+i*64;
        put32(entry,i<6?501:502); put32(entry+4,i<6?i:0);
        put32(entry+8,i*2); put32(entry+12,2);
        put32(frame,0x80000000u+i); put32(frame+4,0x7fffffffu-i); put32(frame+8,0xffff0000u);
        put16(frame+12,32767); put16(frame+20,32767); put16(frame+28,32767); put16(frame+30,1);
        memcpy(frame+32,frame,32); put32(frame+32,1000u+i);
    }
    assets.combat.pack.data=storage; assets.combat.pack.size=7+580;
    section.type=PAL3_COMBO_CAMERA_SECTION; section.offset=7; section.size=580;
    section.count=580; section.stride=1;
    memset(&sentinel,0x5a,sizeof(sentinel)); pose=sentinel;
}
static int sample(u16 combo, u8 variant, u32 age)
{ return pal3_combo_camera_sample(&assets,combo,variant,age,&pose); }
static int bad_unchanged(void)
{ pose=sentinel; return sample(501,0,0)==-1 && !memcmp(&pose,&sentinel,sizeof(pose)); }

static int test_real_file(const char *path)
{
    FILE *file=fopen(path,"rb"); long length; u8 *bytes; u32 index_count,i,j;
    CHECK(file!=NULL); CHECK(fseek(file,0,SEEK_END)==0); length=ftell(file);
    CHECK(length>=20 && length<64000000); rewind(file);
    bytes=malloc((size_t)length); CHECK(bytes!=NULL);
    CHECK(fread(bytes,1,(size_t)length,file)==(size_t)length); fclose(file);
    assets.combat.pack.data=bytes; assets.combat.pack.size=(u32)length;
    section.offset=0; section.size=section.count=(u32)length; section.stride=1;
    section.type=PAL3_COMBO_CAMERA_SECTION;
    index_count=pal3_camera_u32(bytes+8);
    CHECK(index_count>0 && index_count<1000);
    for(i=0;i<index_count;++i) {
        const u8 *entry=bytes+20+i*16;
        u32 combo=pal3_camera_u32(entry),variant=pal3_camera_u32(entry+4);
        u32 first=pal3_camera_u32(entry+8),count=pal3_camera_u32(entry+12);
        CHECK(count>0 && count<100000);
        for(j=0;j<count;++j) {
            const u8 *frame=bytes+20+index_count*16+(first+j)*32;
            int result=sample((u16)combo,(u8)variant,j);
            CHECK(result==((pal3_camera_u16(frame+30)&1)?1:0));
            if(result==1) {
                CHECK(pose.eye_x_q16==pal3_camera_s32(frame));
                CHECK(pose.eye_y_q16==pal3_camera_s32(frame+4));
                CHECK(pose.eye_z_q16==pal3_camera_s32(frame+8));
                CHECK(pose.right_x_q15==pal3_camera_s16(frame+12));
                CHECK(pose.right_y_q15==pal3_camera_s16(frame+14));
                CHECK(pose.right_z_q15==pal3_camera_s16(frame+16));
                CHECK(pose.up_x_q15==pal3_camera_s16(frame+18));
                CHECK(pose.up_y_q15==pal3_camera_s16(frame+20));
                CHECK(pose.up_z_q15==pal3_camera_s16(frame+22));
                CHECK(pose.forward_x_q15==pal3_camera_s16(frame+24));
                CHECK(pose.forward_y_q15==pal3_camera_s16(frame+26));
                CHECK(pose.forward_z_q15==pal3_camera_s16(frame+28));
            }
        }
        CHECK(sample((u16)combo,(u8)variant,0xffffffffu)>=0);
    }
    free(bytes); return 0;
}

int main(int argc,char **argv)
{
    unsigned i; unsigned char *frame;
    valid_fixture();
    for(i=0;i<6;++i) {
        CHECK(sample(501,(u8)i,0)==1);
        CHECK(pose.eye_x_q16==(-2147483647-1)+(s32)i);
        CHECK(pose.eye_y_q16==2147483647-(s32)i && pose.eye_z_q16==-65536);
        CHECK(pose.right_x_q15==32767 && pose.up_y_q15==32767 && pose.forward_z_q15==32767);
        CHECK(sample(501,(u8)i,1)==1 && pose.eye_x_q16==(s32)(1000+i));
        CHECK(sample(501,(u8)i,0xffffffffu)==1 && pose.eye_x_q16==(s32)(1000+i));
    }
    CHECK(sample(502,0,0)==1); pose=sentinel;
    CHECK(sample(500,0,0)==0 && !memcmp(&pose,&sentinel,sizeof(pose)));
    CHECK(sample(502,5,0)==0); CHECK(sample(501,6,0)==-1); CHECK(sample(0,0,0)==-1);
    CHECK(pal3_combo_camera_sample(NULL,501,0,0,&pose)==-1);
    CHECK(pal3_combo_camera_sample(&assets,501,0,0,NULL)==-1);
    section.type=0; CHECK(sample(501,0,0)==0); valid_fixture();
    assets.combat.pack.data=NULL; CHECK(bad_unchanged()); valid_fixture();
    section.stride=32; CHECK(bad_unchanged()); valid_fixture();
    --section.count; CHECK(bad_unchanged()); valid_fixture();
    section.offset=0xffffffffu; CHECK(bad_unchanged()); valid_fixture();
    section.size=section.count=0xffffffffu; CHECK(bad_unchanged()); valid_fixture();
    for(i=0;i<580;++i) { section.size=section.count=i; CHECK(bad_unchanged()); }
    valid_fixture(); --assets.combat.pack.size; CHECK(bad_unchanged()); valid_fixture();
    ++section.size; ++section.count; ++assets.combat.pack.size; CHECK(bad_unchanged());
    for(i=0;i<4;++i) { valid_fixture(); data[i]='?'; CHECK(bad_unchanged()); }
    valid_fixture(); put32(data+4,2); CHECK(bad_unchanged());
    valid_fixture(); put32(data+16,60); CHECK(bad_unchanged());
    valid_fixture(); put32(data+8,0); CHECK(bad_unchanged());
    valid_fixture(); put32(data+8,0xffffffffu); CHECK(bad_unchanged());
    valid_fixture(); put32(data+12,0xffffffffu); CHECK(bad_unchanged());
    valid_fixture(); put32(data+20,0); CHECK(bad_unchanged());
    valid_fixture(); put32(data+20,65536); CHECK(bad_unchanged());
    valid_fixture(); put32(data+24,6); CHECK(bad_unchanged());
    valid_fixture(); put32(data+28,1); CHECK(bad_unchanged());
    valid_fixture(); put32(data+32,0); CHECK(bad_unchanged());
    valid_fixture(); put32(data+32,0xffffffffu); CHECK(bad_unchanged());
    valid_fixture(); put32(data+20+16+4,0); CHECK(bad_unchanged()); /* duplicate */
    valid_fixture(); put32(data+20+16,500); CHECK(bad_unchanged()); /* unsorted */
    valid_fixture(); put32(data+20+16+8,1); CHECK(bad_unchanged()); /* overlap */
    valid_fixture(); put32(data+20+16+8,3); CHECK(bad_unchanged()); /* hole */
    valid_fixture(); put32(data+20+6*16+12,1); CHECK(bad_unchanged()); /* unreferenced tail */
    valid_fixture(); frame=data+132; put16(frame+30,2); CHECK(bad_unchanged());
    valid_fixture(); frame=data+132; put16(frame+30,0); pose=sentinel;
    CHECK(sample(501,0,0)==0 && !memcmp(&pose,&sentinel,sizeof(pose)));
    valid_fixture(); frame=data+132; put16(frame+12,0); CHECK(bad_unchanged());
    valid_fixture(); frame=data+132; put16(frame+12,16384); CHECK(bad_unchanged());
    valid_fixture(); frame=data+132; put16(frame+18,32767); put16(frame+20,0); CHECK(bad_unchanged());
    valid_fixture(); frame=data+132; for(i=0;i<9;++i) put16(frame+12+i*2,32768); CHECK(bad_unchanged());
    valid_fixture(); frame=data+132; put16(frame+12,32768); CHECK(sample(501,0,0)==1 && pose.right_x_q15==-32768);
    /* A non-axis-aligned, correctly normalized basis survives quantization. */
    put16(frame+12,23170); put16(frame+14,23170); put16(frame+18,(u16)-23170); put16(frame+20,23170);
    CHECK(sample(501,0,0)==1);
    if(argc>1) CHECK(test_real_file(argv[1])==0);
    printf("combo camera checks=%u\n",checks); return 0;
}
