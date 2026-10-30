/* Analytic subtraction of one proven nearer opaque half from another.
 * Keep original submission order, raw Q16 edges and the complete original
 * UV/Z planes. The only removed fragments are covered by an opaque front.
 * Repeated partial cuts form strict decreasing-Z chains at each pixel. */
#ifndef PAL3_PARTIAL_CANDIDATES
#define PAL3_PARTIAL_CANDIDATES 8u
#endif
#ifndef PAL3_PARTIAL_MIN_AREA
#define PAL3_PARTIAL_MIN_AREA 512u
#endif
/* comparisons / plane proofs / cut halves / emitted halves / overlap bbox */
volatile u32 pal3_partial_stats[5];

static s32 pal3_partial_edge(s32 base,s32 step,s32 y,s32 origin)
{return (s32)((u32)base+(u32)step*((u32)y-(u32)origin));}

#if defined(PAL3_PARTIAL_COVERAGE_SCORE) && PAL3_PARTIAL_COVERAGE_SCORE
static u32 pal3_partial_overlap_width(const pal3_commute_half_t *b,const pal3_commute_half_t *f,s32 y)
{
    s32 bl=pal3_partial_edge(b->left,b->left_step,y,b->start)>>16;
    s32 br=pal3_partial_edge(b->right,b->right_step,y,b->start)>>16;
    s32 fl=pal3_partial_edge(f->left,f->left_step,y,f->start)>>16;
    s32 fr=pal3_partial_edge(f->right,f->right_step,y,f->start)>>16;
    s32 left=bl>fl?bl:fl,right=br<fr?br:fr;
    if(left<0)left=0;if(right>pal3_view_width)right=pal3_view_width;
    return right>left?(u32)(right-left):0u;
}

/* This score only chooses among occluders; the full original depth proof
 * below remains mandatory. It never estimates visibility or pixel depth. */
static u32 pal3_partial_coverage_score(const pal3_commute_half_t *b,const pal3_commute_half_t *f,s32 y0,s32 y1)
{
    return (pal3_partial_overlap_width(b,f,y0)+2u*pal3_partial_overlap_width(b,f,(y0+y1)/2)+
        pal3_partial_overlap_width(b,f,y1))*(u32)(y1-y0+1);
}
#endif

static int pal3_partial_nearer(const pal3_commute_half_t *front,const pal3_commute_half_t *back,
    s32 x0,s32 x1,s32 y0,s32 y1)
{
    if(front->z1<back->z0)return 1;
    s32 fz=(s32)((u32)front->base[0]+(u32)front->dx[0]*(u32)x0+(u32)front->dy[0]*((u32)y0-(u32)front->origin_y));
    s32 bz=(s32)((u32)back->base[0]+(u32)back->dx[0]*(u32)x0+(u32)back->dy[0]*((u32)y0-(u32)back->origin_y));
    long long d=(long long)bz-fz;
    long long x=((long long)back->dx[0]-front->dx[0])*(x1-x0);
    long long y=((long long)back->dy[0]-front->dy[0])*(y1-y0);
    return d+(x<0?x:0)+(y<0?y:0)>=65536;
}

static void pal3_partial_emit(const pal3_commute_half_t *b,s32 first,s32 end,
    s32 left,s32 right,s32 ls,s32 rs)
{
    if(first>=end)return;
    /* Affine edge order never becomes positive if both endpoints are not.
     * Use S64 for the comparison; the existing bounds prove each edge S32. */
    long long width=(long long)right-left;
    if(width<=0 && width+((long long)rs-ls)*(end-first-1)<=0)return;
    u32 partial_shader_start=P3_PP_TIME();
    b->draw(pal3_commute_owner,first,end,left,right,ls,rs,b->base,b->dx,b->dy,b->origin_y,b->texture,b->size);
    P3_PP_SHADER(partial_shader_start);
    ++pal3_partial_stats[3];
}

static void pal3_partial_original(const pal3_commute_half_t *b,s32 first,s32 end)
{
    pal3_partial_emit(b,first,end,pal3_partial_edge(b->left,b->left_step,first,b->start),
        pal3_partial_edge(b->right,b->right_step,first,b->start),b->left_step,b->right_step);
}

static void pal3_partial_insert(s32 cuts[8],u32 *count,s32 value,s32 first,s32 end)
{
    if(value<=first || value>=end)return;
    u32 pos=0u;while(pos<*count && cuts[pos]<value)++pos;
    if(pos<*count && cuts[pos]==value)return;
    for(u32 i=*count;i>pos;--i)cuts[i]=cuts[i-1u];
    cuts[pos]=value;++*count;
}

/* A crossing is at real row k=-difference/step. Insert both integer rows
 * adjacent to C's truncation-toward-zero quotient. For an interior crossing
 * k is nonnegative, so these are floor(k),floor(k)+1. Negative/outside roots
 * only add harmless cuts. Equality rows are isolated without changing edge
 * rounding. Three comparisons need at most 2+3*2=8 cut positions. */
static void pal3_partial_cross(s32 cuts[8],u32 *count,s32 first,s32 end,
    s32 av,s32 astep,s32 bv,s32 bstep)
{
    long long d=(long long)av-bv,step=(long long)astep-bstep;
    if(!step)return;
    long long last=d+step*(end-first-1);
    if((d<0 && last<0) || (d>0 && last>0))return;
    long long k=-d/step;
    for(u32 i=0;i<2u;++i){long long at=(long long)first+k+i;
        if(at>first && at<end)pal3_partial_insert(cuts,count,(s32)at,first,end);}
}

static void pal3_partial_draw(const pal3_commute_half_t *b,const pal3_commute_half_t *f)
{
    s32 first=b->y0>f->y0?b->y0:f->y0;
    s32 end=(b->y1<f->y1?b->y1:f->y1)+1;
    pal3_partial_original(b,b->y0,first);
    s32 bl=pal3_partial_edge(b->left,b->left_step,first,b->start);
    s32 br=pal3_partial_edge(b->right,b->right_step,first,b->start);
    s32 fl=pal3_partial_edge(f->left,f->left_step,first,f->start);
    s32 fr=pal3_partial_edge(f->right,f->right_step,first,f->start);
    s32 cuts[8]={first,end};u32 count=2u;
    pal3_partial_cross(cuts,&count,first,end,br,b->right_step,fl,f->left_step);
    pal3_partial_cross(cuts,&count,first,end,bl,b->left_step,fr,f->right_step);
    pal3_partial_cross(cuts,&count,first,end,fl,f->left_step,fr,f->right_step);
    for(u32 i=0;i+1u<count;++i){
        s32 start=cuts[i],stop=cuts[i+1u];
        s32 lb=pal3_partial_edge(b->left,b->left_step,start,b->start);
        s32 rb=pal3_partial_edge(b->right,b->right_step,start,b->start);
        s32 lf=pal3_partial_edge(f->left,f->left_step,start,f->start);
        s32 rf=pal3_partial_edge(f->right,f->right_step,start,f->start);
        if(lf>=rf){pal3_partial_original(b,start,stop);continue;}
        pal3_partial_emit(b,start,stop,lb,rb<lf?rb:lf,b->left_step,rb<lf?b->right_step:f->left_step);
        pal3_partial_emit(b,start,stop,lb>rf?lb:rf,rb,lb>rf?b->left_step:f->right_step,b->right_step);
    }
    pal3_partial_original(b,end,b->y1+1);
}

static void pal3_partial_flush(void)
{
    u32 partial_flush_start=P3_PP_TIME(),partial_rank_start=P3_PP_TIME();
    u16 candidates[PAL3_PARTIAL_CANDIDATES];u32 scores[PAL3_PARTIAL_CANDIDATES],count=0u;
    u32 tests=0u,proofs=0u,cut=0u,area_sum=0u;
    for(u32 i=0;i<pal3_commute_used;++i){
        const pal3_commute_half_t *p=&pal3_commute_halves[i];
        u32 area=(u32)(p->x1-p->x0+1u)*(p->y1-p->y0+1u);
        if(area<PAL3_PARTIAL_MIN_AREA || !pal3_commute_opaque(p))continue;
        u32 rank=area;
#if defined(PAL3_PARTIAL_DISTANCE_SCORE) && PAL3_PARTIAL_DISTANCE_SCORE
        /* Clipped 480x272 bbox area times 32768 fits U32. Positive bounded
         * Z was already proved before enqueue; the offset avoids zero. */
        rank=area*32768u/((u32)p->z1+32u);
#endif
        u32 at=count;if(at==PAL3_PARTIAL_CANDIDATES){if(rank<=scores[at-1u])continue;--at;}else ++count;
        while(at && scores[at-1u]<rank){scores[at]=scores[at-1u];candidates[at]=candidates[at-1u];--at;}
        scores[at]=rank;candidates[at]=(u16)i;
    }
    P3_PP_ADD(P3_PP_RANK,partial_rank_start);
    for(u32 i=0;i<pal3_commute_used;++i){
        u32 partial_select_start=P3_PP_TIME();
        const pal3_commute_half_t *b=&pal3_commute_halves[i],*best=0;u32 best_area=PAL3_PARTIAL_MIN_AREA-1u;
        u32 best_score=0u;
        for(u32 j=0;j<count;++j){
            if(candidates[j]==i)continue;
            const pal3_commute_half_t *f=&pal3_commute_halves[candidates[j]];++tests;
            if(f->z0>=b->z1 || f->x1<b->x0 || b->x1<f->x0 || f->y1<b->y0 || b->y1<f->y0)continue;
            s32 x0=b->x0>f->x0?b->x0:f->x0,x1=b->x1<f->x1?b->x1:f->x1;
            s32 y0=b->y0>f->y0?b->y0:f->y0,y1=b->y1<f->y1?b->y1:f->y1;
            u32 area=(u32)(x1-x0+1u)*(y1-y0+1u);if(area<PAL3_PARTIAL_MIN_AREA)continue;
            u32 score=area;
#if defined(PAL3_PARTIAL_COVERAGE_SCORE) && PAL3_PARTIAL_COVERAGE_SCORE
            score=pal3_partial_coverage_score(b,f,y0,y1);
#endif
            if(score<=best_score)continue;
            ++proofs;if(!pal3_partial_nearer(f,b,x0,x1,y0,y1))continue;
            best=f;best_area=area;best_score=score;
        }
        P3_PP_ADD(P3_PP_SELECT,partial_select_start);
        u32 partial_draw_start=P3_PP_TIME();P3_PP_SET_CUT(best!=0);
        if(best){pal3_partial_draw(b,best);++cut;area_sum+=best_area;P3_PP_ADD(P3_PP_CUT,partial_draw_start);}
        else {pal3_partial_original(b,b->y0,b->y1+1);P3_PP_ADD(P3_PP_ORIGINAL,partial_draw_start);}
    }
    pal3_partial_stats[0]+=tests;pal3_partial_stats[1]+=proofs;
    pal3_partial_stats[2]+=cut;pal3_partial_stats[4]+=area_sum;
    P3_PP_ADD(P3_PP_FLUSH,partial_flush_start);
}
