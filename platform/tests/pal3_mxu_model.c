/* Offline instruction model, not target code and not a performance model.
 * Unicorn still executes ordinary MIPS, memory accesses and branches. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef int (*mem_fn)(void *,uint64_t,void *,size_t);
typedef int (*reg_fn)(void *,int,void *);
typedef int (*stop_fn)(void *);
typedef struct model {
    mem_fn read,write;reg_fn get,set;stop_fn stop;
    uint32_t xr[17],saved[17],saved_status,error,opcode;
    uint64_t operations,calls;
    int reg_zero,reg_pc,reg_status;
    uint32_t allow_release2;
} model;
static uint32_t reg(model *m,void *u,int id){uint32_t v=0;m->get(u,id,&v);return v;}
static void fail(model *m,void *u,uint32_t error,uint32_t word){m->error=error;m->opcode=word;m->stop(u);}
__declspec(dllexport) void pal3_mxu_hook(void *u,uint64_t addr,uint32_t size,void *opaque)
{
    model *m=opaque;uint32_t w=0,*x=m->xr;(void)size;
    if(m->error){m->stop(u);return;}
    m->read(u,addr&0x1fffffff,&w,4);
    if(w==0x27bdffb0){memcpy(m->saved,x,sizeof(m->saved));m->saved_status=reg(m,u,m->reg_status);++m->calls;}
    if(w==0x03e00008 && (memcmp(m->saved,x,sizeof(m->saved)) || m->saved_status!=reg(m,u,m->reg_status))){fail(m,u,1,w);return;}
    if(w>>26!=28)return;
    uint32_t op=w&63,a=(w>>6)&15,b=(w>>10)&15,c=(w>>14)&15,d=(w>>18)&15;
    if(!m->allow_release2 && (op==0x06 || (op==0x27 && ((w>>18)&7)>=2) || (op==0x19 && ((w>>22)&3)))){fail(m,u,16,w);return;}
    uint32_t vb=x[b],vc=x[c],va=x[a],shift=(w>>22)&15;
    ++m->operations;
    if(reg(m,u,m->reg_status)&1){fail(m,u,2,w);return;}
    if(op==0x2e || op==0x2f){
        uint32_t n=(w>>6)&31,r=(w>>16)&31;
        if(n>16){fail(m,u,3,w);return;}
        if(op==0x2e)m->set(u,m->reg_zero+r,&x[n]);
        else if(n)x[n]=reg(m,u,m->reg_zero+r);
    }else{
        if(!(x[16]&1)){fail(m,u,4,w);return;}
        switch(op){
        case 0x10:case 0x11:{
            int32_t off=(int32_t)(w<<12)>>22;
            uint32_t p=reg(m,u,m->reg_zero+((w>>21)&31))+(uint32_t)(off*4);
            if(op==0x10)m->read(u,p&0x1fffffff,&x[a],4);
            else m->write(u,p&0x1fffffff,&x[a],4);
            break;}
        case 0x32:x[a]=((uint32_t)((int32_t)vb>>shift)<<16)|(((int32_t)vc>>shift)&65535);break;
        case 0x1c:
            if((w>>22)&15){fail(m,u,10,w);return;}
            x[a]=(((vb>>16)&255)+((vc>>16)&255))|((((vb>>24)&255)+((vc>>24)&255))<<16);
            x[d]=((vb&255)+(vc&255))|((((vb>>8)&255)+((vc>>8)&255))<<16);break;
        case 0x0e:{
            if((w>>22)&15){fail(m,u,11,w);return;}
            uint32_t v=((vb+vc)&65535)|(((((vb>>16)+(vc>>16))&65535))<<16);
            x[a]=v;x[d]=v;break;}
        case 0x07:{
            if(((w>>18)&63)!=6){fail(m,u,12,w);return;}
            int32_t values[4]={(int16_t)vc,(int16_t)(vc>>16),(int16_t)vb,(int16_t)(vb>>16)};
            x[a]=0;for(unsigned i=0;i<4;++i)x[a]|=(uint32_t)(values[i]<0?0:values[i]>255?255:values[i])<<(i*8);
            break;}
        case 0x33:x[a]=(int32_t)vb>>shift;x[d]=(int32_t)vc>>shift;break;
        case 0x18:{
            if((w>>22)&3){fail(m,u,5,w);return;}
            uint32_t pattern=(w>>24)&3;
            if(a){uint32_t v=pattern&2?vb-vc:vb+vc,carry=pattern&2?vb>vc:vb>v;
                x[a]=v;x[16]=(x[16]&~(1u<<31))|(carry<<31);}
            if(d){uint32_t v=pattern&1?vb-vc:vb+vc,carry=pattern&1?vb>vc:vb>v;
                x[d]=v;x[16]=(x[16]&~(1u<<30))|(carry<<30);}
            break;}
        case 0x34:
            x[a]=((vb<<shift)&65535)|((((vb>>16)<<shift)&65535)<<16);
            x[d]=((vc<<shift)&65535)|((((vc>>16)<<shift)&65535)<<16);break;
        case 0x35:
            x[a]=((vb&65535)>>shift)|((vb>>16>>shift)<<16);
            x[d]=((vc&65535)>>shift)|((vc>>16>>shift)<<16);break;
        case 0x36:
            x[a]=((uint32_t)((int16_t)vb>>shift)&65535u)|((uint32_t)(uint16_t)((int16_t)(vb>>16)>>shift)<<16);
            x[d]=((uint32_t)((int16_t)vc>>shift)&65535u)|((uint32_t)(uint16_t)((int16_t)(vc>>16)>>shift)<<16);break;
        case 0x06:
            if(((w>>18)&7)!=1 || ((w>>21)&31)){fail(m,u,13,w);return;}
            x[a]=((int16_t)vb<(int16_t)vc)|((uint32_t)((int16_t)(vb>>16)<(int16_t)(vc>>16))<<16);break;
        case 0x27:
            if(((w>>21)&31) || (((w>>18)&7)!=6 && ((w>>18)&7)!=7)){fail(m,u,14,w);return;}
            x[a]=((w>>18)&7)==6 ? vb|vc:vb^vc;break;
        case 0x19:{
            uint32_t sub=(w>>22)&3;if(sub!=0 && sub!=2){fail(m,u,15,w);return;}
            uint32_t pattern=(w>>24)&3,vd=x[d];
            if(!sub){x[a]=va+(pattern&2 ? vb-vc:vb+vc);x[d]=vd+(pattern&1 ? vb-vc:vb+vc);}
            else{x[a]=pattern&2 ? va-vb:va+vb;x[d]=pattern&1 ? vd-vc:vd+vc;}break;}
        case 0x0a:
            if((w>>22)&15){fail(m,u,6,w);return;}
            x[a]+=(int16_t)(vb>>16)*(int16_t)(vc>>16);
            x[d]+=(int16_t)vb*(int16_t)vc;break;
        case 0x0c:
            if((w>>22)&15){fail(m,u,7,w);return;}
            x[d]=((va+(int16_t)vb*(int16_t)vc)&65535)|
                (((va>>16)+(int16_t)(vb>>16)*(int16_t)(vc>>16))<<16);break;
        case 0x3d:
            if(((w>>24)&3)==2){
                x[a]=(vb&0xff00ff00)|((vc>>8)&255)|((vc>>8)&0xff0000);
                x[d]=(vc&0x00ff00ff)|((vb&255)<<8)|((vb&0xff0000)<<8);
            }else if(((w>>24)&3)==3){x[a]=(vb&0xffff0000)|(vc>>16);x[d]=(vb<<16)|(vc&65535);}
            else {fail(m,u,8,w);return;}break;
        default:fail(m,u,9,w);return;
        }
    }
    x[0]=0;uint32_t pc=(uint32_t)addr+4;m->set(u,m->reg_pc,&pc);
}

typedef struct instruction_counter {
    mem_fn read;uint64_t mxu_begin,mxu_end,cpu;
} instruction_counter;
/* Count actual ordinary MIPS instructions. MXU words are counted by the
 * lane model itself, so a hook-driven PC advance cannot double count them. */
__declspec(dllexport) void pal3_instruction_hook(void *u,uint64_t addr,uint32_t size,void *opaque)
{
    instruction_counter *c=opaque;uint32_t word=0;(void)size;
    if(addr<c->mxu_begin || addr>=c->mxu_end){++c->cpu;return;}
    c->read(u,addr&0x1fffffff,&word,4);
    if(word>>26!=28)++c->cpu;
}
