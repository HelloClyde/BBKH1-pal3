#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t u32;
static u32 input[4],opens,reads,closes;
static int available=1,bytes=16;
int pal3_asset_open_file(const char *path){
    if(strcmp(path,"A:\\PAL3\\RSMODE.P3T"))abort();
    ++opens;return available?1:-1;
}
int bda_fs_file_is_valid(int file){return file==1;}
int bda_fs_read_raw(int file,void *out,u32 n){if(file!=1 || n!=16)abort();++reads;memcpy(out,input,bytes);return bytes;}
int bda_fs_close_raw(int file){if(file!=1)abort();++closes;return 0;}
#include "../include/pal3_raw_runtime_test.inc"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"mode file line %d\n",__LINE__);return 1;}}while(0)
int main(void){
    for(u32 trial=0;trial<9u;++trial){
        u32 mode=trial<3u?trial:1u;
        input[0]=0x5033524du;input[1]=1u;input[2]=mode;input[3]=input[0]^input[1]^input[2];
        available=1;bytes=16;
        if(trial==3)input[0]^=1u;
        if(trial==4)input[1]=2u;
        if(trial==5){input[2]=3u;input[3]=input[0]^input[1]^input[2];}
        if(trial==6)input[3]^=1u;
        if(trial==7)bytes=15;
        if(trial==8)available=0;
        pal3_raw_runtime_mode=pal3_raw_runtime_initialized=0;opens=reads=closes=0;
        for(u32 n=0;n<20u;++n)if(!pal3_raw_runtime_initialized)pal3_raw_runtime_load();
        CHECK(pal3_raw_runtime_mode==(trial<3u?trial:0u));
        CHECK(opens==1u && reads==(u32)available && closes==(u32)available);
    }
    puts("runtime mode file: 9 cases passed; invalid/missing files use control; one read per process");return 0;
}
