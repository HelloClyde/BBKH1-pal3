#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/asset.c"
#define CHECK(c) do{if(!(c)){fprintf(stderr,"UV compatibility line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
int main(void)
{
    pal3_pack_header_t header={0};pal3_pack_t pack={0};pack.header=&header;
    CHECK(!pal3_asset_model_uv_flip(0));CHECK(!pal3_asset_model_uv_flip(&pack));
    for(u32 i=0;i<PAL3_LEGACY_UV_HASH_COUNT;++i){
        memcpy(header.source_sha256,pal3_legacy_uv_hashes[i],32);header.flags=0;
        CHECK(pal3_asset_model_uv_flip(&pack));
        header.flags=PAL3_MODEL_FLAG_UV_TOP_LEFT;CHECK(!pal3_asset_model_uv_flip(&pack));
    }
    memset(header.source_sha256,255,32);header.flags=0;CHECK(!pal3_asset_model_uv_flip(&pack));
    printf("verified legacy UV hashes=%u; canonical and unknown packs stay unchanged\n",PAL3_LEGACY_UV_HASH_COUNT);return 0;
}
