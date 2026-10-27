#include "pal3_ui_text.h"
#include "pal3_menu_font.inc"

const pal3_font_asset_t *pal3_ui_text_font(u8 small)
{return small ? &menu_font_9:&menu_font_10;}

u32 pal3_ui_text_next(const char **cursor)
{
    const u8 *s=(const u8 *)*cursor;u32 n,cp,i;
    if(*s<128u){if(*s)++*cursor;return *s;}
    if((*s&0xe0u)==0xc0u){n=2u;cp=*s&31u;}
    else if((*s&0xf0u)==0xe0u){n=3u;cp=*s&15u;}
    else if((*s&0xf8u)==0xf0u){n=4u;cp=*s&7u;}
    else{++*cursor;return 0xfffdu;}
    for(i=1u;i<n;++i) {
        if(!s[i] || (s[i]&0xc0u)!=0x80u){++*cursor;return 0xfffdu;}
        cp=(cp<<6)|(s[i]&63u);
    }
    *cursor+=n;return cp;
}

s32 pal3_ui_text_advance(u32 cp,u8 small)
{return cp<128u ? 5:small ? 9:10;}

s32 pal3_ui_text_width(const char *s,u8 small)
{
    s32 width=0;
    while(s && *s)width+=pal3_ui_text_advance(pal3_ui_text_next(&s),small);
    return width;
}

void pal3_ui_text_draw(pal3_renderer_t *r,const char *s,s32 x,s32 y,u16 color,u8 small)
{pal3_renderer_front_text(r,pal3_ui_text_font(small),s,x,y,color);}

void pal3_ui_text_fit(pal3_renderer_t *r,const char *s,s32 x,s32 y,s32 width,u16 color,u8 small)
{
    char out[256];u32 length=0; s32 used=0;
    if(!s || width<=0)return;
    if(pal3_ui_text_width(s,small)<=width){pal3_ui_text_draw(r,s,x,y,color,small);return;}
    /* Reserve the retail half-cell dots before copying a whole UTF-8 glyph. */
    if(width<15)return;
    while(*s) {
        const char *start=s;u32 cp=pal3_ui_text_next(&s),bytes=(u32)(s-start),i;
        s32 advance=pal3_ui_text_advance(cp,small);
        if(used+advance+15>width || length+bytes+4u>=sizeof(out))break;
        for(i=0u;i<bytes;++i)out[length++]=start[i];
        used+=advance;
    }
    out[length++]='.';out[length++]='.';out[length++]='.';out[length]='\0';
    pal3_ui_text_draw(r,out,x,y,color,small);
}
