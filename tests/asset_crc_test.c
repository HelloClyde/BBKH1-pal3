#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/asset.c"
#define CHECK(c) do{if(!(c)){fprintf(stderr,"CRC line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 reference(const u8 *data,u32 count)
{
    u32 crc=0xffffffffu;
    for(u32 i=0;i<count;++i){crc^=data[i];
        for(u32 bit=0;bit<8u;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));}
    return ~crc;
}
int main(void)
{
    u8 data[65544];u32 seed=0x13579bdfu,checks=0u;
    CHECK(pal3_crc32(0,0)==0u);
    CHECK(pal3_crc32((const u8 *)"123456789",9)==0xcbf43926u);
    for(u32 i=0;i<sizeof(data);++i){seed=seed*1664525u+1013904223u;data[i]=(u8)(seed>>24);}
    for(u32 offset=0;offset<8u;++offset){
        for(u32 size=0;size<=2048u;++size){
            CHECK(pal3_crc32(data+offset,size)==reference(data+offset,size));++checks;}
        for(u32 size=4096u;size<=65536u;size*=2u){
            CHECK(pal3_crc32(data+offset,size)==reference(data+offset,size));++checks;}
    }
    u32 original=pal3_crc32(data,65536u);
    for(u32 i=0;i<65536u;i+=257u){data[i]^=1u;CHECK(pal3_crc32(data,65536u)!=original);data[i]^=1u;++checks;}
    printf("asset CRC compatibility and corruption checks passed: %u\n",checks);
    return 0;
}
