#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
#include "../src/ui_text.c"
static u16 pixels[PAL3_FRAME_PIXELS];
#define CHECK(c) do{if(!(c)){fprintf(stderr,"UI text line %d: %s\n",__LINE__,#c);return 1;}}while(0)
int main(void)
{
    pal3_renderer_t r={0};r.pixels=pixels;
    const char *s="景天A";
    CHECK(pal3_ui_text_next(&s)==0x666fu && pal3_ui_text_next(&s)==0x5929u);
    CHECK(pal3_ui_text_next(&s)=='A' && !*s);
    CHECK(pal3_ui_text_width("景天 12345",0u)==50);
    CHECK(pal3_ui_text_width("景天 12345",1u)==48);
    /* Verify alpha coverage against independently computed RGB565 values,
     * including zero coverage over a nonzero destination and a half cell. */
    const pal3_font_info_disk_t info={2,2,2,1,2,PAL3_FONT_ALPHA4};
    const pal3_font_glyph_disk_t glyphs[]={{'A',0},{0x666f,2}};
    const u8 bitmap[]={0xf0,0x80,0xf0,0x0f};
    const pal3_font_asset_t font={.info=&info,.glyphs=glyphs,.bitmaps=bitmap,.glyph_count=2,.bitmap_size=4};
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)pixels[i]=0x001fu;
    pal3_renderer_front_text(&r,&font,"A",10,10,0xf800u);
    CHECK(pixels[10*480+10]==0xf800u && pixels[10*480+11]==0x001fu);
    CHECK(pixels[11*480+10]==0x880eu && pixels[11*480+11]==0x001fu);
    pal3_renderer_front_text(&r,&font,"A景",20,20,0xffffu);
    CHECK(pixels[20*480+20]==0xffffu && pixels[20*480+21]==0xffffu);
    CHECK(pixels[21*480+22]==0xffffu); /* CJK begins after the one-pixel ASCII advance. */
    /* Legacy one-bit fonts retain their exact foreground and transparency. */
    const pal3_font_info_disk_t old_info={1,2,2,1,2,0};
    const pal3_font_glyph_disk_t old_glyph={0x666f,0};
    const u8 old_bits[]={0x80,0x40};
    const pal3_font_asset_t old_font={.info=&old_info,.glyphs=&old_glyph,.bitmaps=old_bits,.glyph_count=1,.bitmap_size=2};
    pal3_renderer_front_text(&r,&old_font,"景",30,30,0x07e0u);
    CHECK(pixels[30*480+30]==0x07e0u && pixels[30*480+31]==0x001fu);
    CHECK(pixels[31*480+31]==0x07e0u && pixels[31*480+30]==0x001fu);
    /* Long original names fit a 35-pixel list cell as complete UTF-8 glyphs
     * plus the retail dots, without touching the adjacent quantity column. */
    memset(pixels,0,sizeof(pixels));
    pal3_ui_text_fit(&r,"景天雪见ABCDE",100,50,35,0xffffu,0u);
    u32 changed=0;
    for(u32 y=0;y<272;++y)for(u32 x=0;x<480;++x)if(pixels[y*480+x]){
        CHECK(x>=100 && x<135 && y>=50 && y<60);++changed;
    }
    CHECK(changed>25u);
    /* Every shipped Latin/digit glyph is physically contained in its advance. */
    for(u32 small=0;small<2u;++small){
        const pal3_font_asset_t *f=pal3_ui_text_font((u8)small);
        CHECK(f->glyph_count==3392u);
        for(u32 cp=32u;cp<127u;++cp){
            const u8 *bits=pal3_font_glyph_bitmap(f,cp);CHECK(bits!=0);
            for(u32 y=0;y<f->info->glyph_height;++y)for(u32 x=5u;x<f->info->glyph_width;++x){
                u8 pair=bits[y*f->info->row_bytes+x/2u];
                CHECK(!(x&1u ? pair&15u:pair>>4));
            }
        }
    }
    puts("retail menu glyphs, alpha, half cells, legacy text and UTF-8 bounds passed");return 0;
}
