#include <stdio.h>
#include <string.h>
#include "../src/sce_vm.c"
static pal3_sce_vm_t vm;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
int main(void)
{
    static const s32 input[]={0,10200,11100,11101,11200,120300,120301,120302,150900};
    static const s32 output[]={0,10200,11100,11200,11200,120300,120302,120302,150900};
    unsigned i;
    pal3_vm_rest_story_complete(0);
    pal3_vm_rest_story_complete(&vm);CHECK(vm.global_count==0);
    CHECK(pal3_vm_store_global(&vm,-32767,73)==0);
    CHECK(pal3_vm_store_global(&vm,-32768,0)==0);
    for(i=0;i<sizeof(input)/sizeof(input[0]);++i) {
        CHECK(pal3_vm_store_global(&vm,-32768,input[i])==0);
        pal3_vm_rest_story_complete(&vm);
        CHECK(pal3_vm_get_global(&vm,-32768)==output[i]);
        CHECK(pal3_vm_get_global(&vm,-32767)==73 && vm.global_count==2);
        pal3_vm_rest_story_complete(&vm);
        CHECK(pal3_vm_get_global(&vm,-32768)==output[i]);
    }
    printf("rest story checks=%u\n",checks);return 0;
}
