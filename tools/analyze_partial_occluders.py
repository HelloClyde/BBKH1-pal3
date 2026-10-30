"""Analyze captured exact half planes; no H1 access, no FPS claims."""
from pathlib import Path
import argparse,hashlib,json,struct
import numpy as np

def eligible_count(width,difference,step):
    step=np.broadcast_to(step,width.shape)
    safe=np.where(step==0,1,np.abs(step))
    first=np.maximum(0,-np.floor_divide(difference-65536,safe))
    through=np.maximum(0,np.floor_divide(difference-65536,safe)+1)
    return np.where(step>0,np.maximum(0,width-first),np.where(step<0,np.minimum(width,through),np.where(difference>=65536,width,0)))

def analyze(rows,opaque,partial_depth=False,all_candidates=False):
    n=len(rows);p=np.asarray(rows,dtype=np.int64);ys=np.arange(272,dtype=np.int64)[None,:]
    lo=np.clip((p[:,2,None]+p[:,4,None]*(ys-p[:,0,None]))>>16,0,480)
    hi=np.clip((p[:,3,None]+p[:,5,None]*(ys-p[:,0,None]))>>16,0,480)
    active=(ys>=p[:,21,None])&(ys<=p[:,22,None])
    lo=np.where(active,lo,480);hi=np.where(active,hi,0)
    total=int(np.maximum(hi-lo,0).sum())
    area=(p[:,20]-p[:,19]+1)*(p[:,22]-p[:,21]+1)
    available=[i for i in range(n) if p[i,17] in opaque and area[i]>=512]
    variants={
        'area':area,
        'far_depth':area*32768//(p[:,24]+32),
        'far_depth_squared':area*32768//(p[:,24]+32)//(p[:,24]+32),
        'mid_depth':area*32768//((p[:,23]+p[:,24])//2+32),
        'near_depth':area*32768//(p[:,23]+32),
    }
    rankings={name:sorted(available,key=lambda i:(-int(score[i]),i)) for name,score in variants.items()}
    pool=available if all_candidates else sorted(set(i for ranks in rankings.values() for i in ranks[:64]))
    boxes={};saved={};coverage_scores={};midpoint_scores={}
    def signed(v):return np.where(v<0x80000000,v,v-0x100000000)
    for f in pool:
        x0=np.maximum(p[:,19],p[f,19]);x1=np.minimum(p[:,20],p[f,20])
        y0=np.maximum(p[:,21],p[f,21]);y1=np.minimum(p[:,22],p[f,22])
        a=np.maximum(0,x1-x0+1)*np.maximum(0,y1-y0+1)
        mask=(a>=512)&(p[f,23]<p[:,24]);mask[f]=False
        fz=signed((p[f,7]+p[f,10]*x0+p[f,13]*(y0-p[f,6]))&0xffffffff)
        bz=signed((p[:,7]+p[:,10]*x0+p[:,13]*(y0-p[:,6]))&0xffffffff)
        dx=(p[:,10]-p[f,10])*(x1-x0);dy=(p[:,13]-p[f,13])*(y1-y0)
        if partial_depth:mask&=bz-fz+np.maximum(dx,0)+np.maximum(dy,0)>=65536
        else:mask&=(p[f,24]<p[:,23])|(bz-fz+np.minimum(dx,0)+np.minimum(dy,0)>=65536)
        boxes[f]=np.where(mask,a,0)
        # Three actual integer span widths cheaply rank overlap coverage.
        # This is a selection heuristic only; the unchanged plane proof is
        # what permits clipping. Strict > retains original order on ties.
        index=np.arange(n);estimate=np.zeros(n,dtype=np.int64)
        for row,weight in ((y0,1),((y0+y1)//2,2),(y1,1)):
            estimate+=weight*np.maximum(0,np.minimum(hi[index,row],hi[f,row])-np.maximum(lo[index,row],lo[f,row]))
        coverage_scores[f]=np.where(mask,estimate*np.maximum(0,y1-y0+1),0)
        mid=(y0+y1)//2
        width=np.maximum(0,np.minimum(hi[index,mid],hi[f,mid])-np.maximum(lo[index,mid],lo[f,mid]))
        midpoint_scores[f]=np.where(mask,width*np.maximum(0,y1-y0+1),0)
        counts=np.zeros(n,dtype=np.int64);ids=np.where(mask)[0]
        if len(ids):
            left=np.maximum(lo[ids],lo[f]);width=np.maximum(0,np.minimum(hi[ids],hi[f])-left)
            if partial_depth:
                fr=signed((p[f,7]+p[f,10]*left+p[f,13]*(ys-p[f,6]))&0xffffffff)
                br=signed((p[ids,7,None]+p[ids,10,None]*left+p[ids,13,None]*(ys-p[ids,6,None]))&0xffffffff)
                width=eligible_count(width,br-fr,(p[ids,10,None]-p[f,10]))
            counts[ids]=width.sum(axis=1)
        saved[f]=counts
    def evaluate(selection,scores):
        largest=np.zeros(n,dtype=np.int64);counts=np.zeros(n,dtype=np.int64)
        for f in selection:
            replace=scores[f]>largest;largest=np.maximum(largest,scores[f]);counts=np.where(replace,saved[f],counts)
        return int(counts.sum()),int(np.count_nonzero(largest)),largest,counts
    result={}
    for name,ranks in rankings.items():
        for count in (8,16,32):
            selection=ranks[:count];amount,cuts,_,_=evaluate(selection,boxes)
            result[f'{name}-{count}']=dict(removed_fragments=amount,cut_halves=cuts,candidates=selection)
            amount,cuts,_,_=evaluate(selection,coverage_scores)
            result[f'{name}-{count}-coverage3']=dict(removed_fragments=amount,cut_halves=cuts,candidates=selection)
            amount,cuts,_,_=evaluate(selection,midpoint_scores)
            result[f'{name}-{count}-coverage1']=dict(removed_fragments=amount,cut_halves=cuts,candidates=selection)
    selected=[];largest=np.zeros(n,dtype=np.int64);counts=np.zeros(n,dtype=np.int64)
    for _ in range(min(8,len(pool))):
        best=None;best_gain=0
        for f in pool:
            if f in selected:continue
            gain=int(np.where(boxes[f]>largest,saved[f]-counts,0).sum())
            if gain>best_gain:best=f;best_gain=gain
        if best is None:break
        selected.append(best);replace=boxes[best]>largest;counts=np.where(replace,saved[best],counts);largest=np.maximum(largest,boxes[best])
    result['offline_greedy_potential']=dict(removed_fragments=int(counts.sum()),candidates=selected,
        note='Per-frame expensive selection heuristic, not an upper bound; not implemented in game or hardware timing')
    best=np.maximum.reduce(list(saved.values())) if saved else np.zeros(n,dtype=np.int64)
    result['best_single_front_in_pool']=dict(removed_fragments=int(best.sum()),
        note='Exact best independent front per back within analyzed pool and current proof/area threshold; not a frame-rate prediction')
    return dict(halves=n,fragments=total,opaque_candidates=len(available),analyzed_pool=len(pool),variants=result)

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('capture',type=Path);ap.add_argument('--output',type=Path,required=True)
    ap.add_argument('--partial-depth',action='store_true',help='Offline potential of clipping the occluder by the exact depth half-plane; not current game behavior')
    ap.add_argument('--all-candidates',action='store_true',help='Analyze every eligible opaque front instead of only the ranking pool')
    a=ap.parse_args()
    if a.partial_depth:
        rng=np.random.default_rng(1748);w=rng.integers(0,481,2000);d=rng.integers(-0x7fffffff,0x7fffffff,2000);step=rng.integers(-1000000,1000000,2000);step[:5]=0
        actual=eligible_count(w,d,step)
        assert all(int(actual[i])==sum(int(d[i])+int(step[i])*x>=65536 for x in range(int(w[i]))) for i in range(len(w)))
    manifest=json.loads((a.capture/'halves.json').read_text());proof=json.loads((a.capture/'verification.json').read_text())
    assert proof['ok'] and proof['sha256']==manifest['bda_sha256']
    assert manifest['record_format']=='<16i3I6H' and struct.calcsize(manifest['record_format'])==88
    output=dict(bda_sha256=manifest['bda_sha256'],hardware_verified=False,partial_depth_hypothesis=a.partial_depth,all_candidates=a.all_candidates,batches=[],frames={})
    for batch in manifest['batches']:
        raw=(a.capture/batch['file']).read_bytes();assert hashlib.sha256(raw).hexdigest()==batch['sha256'] and len(raw)==batch['count']*88
        r=analyze(list(struct.iter_unpack(manifest['record_format'],raw)),set(manifest['opaque_functions']),a.partial_depth,a.all_candidates)
        r.update(frame=batch['frame'],source=batch['file']);output['batches'].append(r)
        frame=output['frames'].setdefault(str(batch['frame']),dict(fragments=0,variants={}))
        frame['fragments']+=r['fragments']
        for name,row in r['variants'].items():frame['variants'][name]=frame['variants'].get(name,0)+row['removed_fragments']
        print('analyzed',batch['file'],r['halves'],flush=True)
    a.output.write_text(json.dumps(output,indent=2)+'\n');print(json.dumps(output['frames'],indent=2))
if __name__=='__main__':main()
