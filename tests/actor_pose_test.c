#include <stdio.h>
#include <stdlib.h>
#include "pal3_actor_pose.h"
static unsigned checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"actor orientation %d: %s\n",__LINE__,#c);exit(1);}}while(0)
int main(void)
{
    const s16 valid[][2]={{0,32767},{32767,0},{23170,23170},{-18795,26842}};
    for(unsigned i=0;i<4;++i){s32 x,z;pal3_actor_unit_facing(valid[i][0],valid[i][1],&x,&z);CHECK(x==valid[i][0]&&z==valid[i][1]);}
    for(int z=-32767;z<=32767;z+=1023)for(int x=-32767;x<=32767;x+=1023) {
        s32 a,b;pal3_actor_unit_facing((s16)x,(s16)z,&a,&b);
        long long squared=(long long)a*a+(long long)b*b;
        CHECK(squared>1065000000LL && squared<1082500000LL);
        CHECK((long long)a*z-(long long)b*x>=-65536 && (long long)a*z-(long long)b*x<=65536);
    }
    s32 x,z;pal3_actor_unit_facing(0,0,&x,&z);CHECK(x==0 && z==32767);
    pal3_actor_unit_facing(8192,0,&x,&z);CHECK(x==32767 && z==0);
    pal3_actor_unit_facing(32767,32767,&x,&z);CHECK(x>=23169 && x<=23171 && z==x);
    printf("actor orientation PASS: %u checks; unit data preserved, path magnitudes cannot flatten or widen the mesh\n",checks);
    return 0;
}
