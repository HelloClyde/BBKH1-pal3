"""Build optional PAL3LOD.PAK from the licensed, unmodified actor packs.

Two conservative far LODs: 64/32px textures, animated endpoint edge collapses.
Every collapse has a maximum displacement bound over EVERY animation frame;
topology, material seams, open boundaries and triangle orientation are guarded.
No external mesh/numeric packages are needed. Originals and manifest stay intact.
"""
from __future__ import annotations
import argparse, concurrent.futures, hashlib, heapq, json, math, struct, sys, time
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/legacy_assets'), str(ROOT / 'tools')]
from pal3_pack import parse_pack, build_pack, SectionPayload, SectionType as S
from pal3_storage import decode_storage_blob, encode_storage_blob
from pack_asset_bundle import build_asset_bundle
from actor_uv import canonicalize
from PIL import Image

LOD_SECTION = 0x30006
LOD_META = struct.Struct('<10I6i32s')
TRI = struct.Struct('<HiiHiiHiiH')

def cross(a, b, c):
    x,y,z = (b[i]-a[i] for i in range(3))
    u,v,w = (c[i]-a[i] for i in range(3))
    return y*w-z*v,z*u-x*w,x*v-y*u

def simplify(frames, source, fraction=.60, error_fraction=.04):
    """Endpoint positions retain exact original animation; one map for all frames."""
    n = len(frames[0]); faces = [list(t[::3][:3]) for t in source]
    # TRI's final material is at index 9, outside the three corners.
    uv = [set() for _ in range(n)]; adjacent = [set() for _ in range(n)]
    edges = {}
    for i,t in enumerate(source):
        for c in range(3):
            uv[t[c*3]].add((t[9], t[c*3+1], t[c*3+2]))
            adjacent[t[c*3]].add(i)
        for a,b in zip(faces[i],faces[i][1:]+faces[i][:1]):
            e=tuple(sorted((a,b))); edges[e]=edges.get(e,0)+1
    locked={i for i,s in enumerate(uv) if len({t[0] for t in s})!=1}
    for (a,b),count in edges.items():
        if count == 1: locked.update((a,b))
    materials=[next(iter(s))[0] if s else -1 for s in uv]
    corner_uv=[[list(t[c*3+1:c*3+3]) for c in range(3)] for t in source]
    bounds=[min(v[k] for f in frames for v in f) for k in range(3)] + [max(v[k] for f in frames for v in f) for k in range(3)]
    span=max(bounds[k+3]-bounds[k] for k in range(3))
    limit=span*error_fraction; limit2=limit*limit
    members=[{i} for i in range(n)]; live=[True]*n; versions=[0]*n
    live_faces=[True]*len(faces); mapping=list(range(n)); heap=[]; maximum=0.; count=len(faces)
    def neighbors(v):
        return {x for i in adjacent[v] if live_faces[i] for x in faces[i] if x!=v}
    def cost(a,b):
        if a in locked or b in locked or not live[a] or not live[b] or materials[a]!=materials[b]:return None
        worst=0
        for f in frames:
            p=f[b]
            for m in members[a]:
                q=f[m]; d=sum((p[k]-q[k])**2 for k in range(3)); worst=max(worst,d)
                if worst>limit2:return None
        return worst
    def push(a,b):
        c=cost(a,b)
        if c is not None:heapq.heappush(heap,(c,a,b,versions[a],versions[b]))
    for a,b in edges:push(a,b);push(b,a)
    target=max(4,math.ceil(count*fraction))
    while heap and count>target:
        c,a,b,va,vb=heapq.heappop(heap)
        if not live[a] or not live[b] or va!=versions[a] or vb!=versions[b]:continue
        edge=adjacent[a]&adjacent[b]
        if len(edge)!=2:continue
        opposite={v for i in edge for v in faces[i] if v not in (a,b)}
        if neighbors(a)&neighbors(b)!=opposite:continue
        affected=adjacent[a]-edge; valid=True
        # Keep all UV charts at the survivor. Snap only within four source
        # texels (two at 64px); unrelated islands cannot be sewn together.
        replacements={}
        survivor_uv={tuple(corner_uv[i][j]) for i in adjacent[b] for j,v in enumerate(faces[i]) if v==b}
        for i in affected:
            for j,v in enumerate(faces[i]):
                if v!=a:continue
                old=corner_uv[i][j]
                best=min(survivor_uv,key=lambda q:sum((q[k]-old[k])**2 for k in range(2)))
                if sum((best[k]-old[k])**2 for k in range(2))>(4*32)**2:valid=False;break
                replacements[i,j]=best
            if not valid:break
        if not valid:continue
        for i in affected:
            old=faces[i]; new=[b if v==a else v for v in old]
            # Compare against the original face, not accumulated approximation.
            original=[source[i][j*3] for j in range(3)]
            for f in frames:
                before=cross(*(f[v] for v in original)); after=cross(*(f[v] for v in new))
                d=sum(before[k]*after[k] for k in range(3))
                aa=sum(x*x for x in after); bb=sum(x*x for x in before)
                if bb and (d<=0 or aa*100<bb):valid=False;break
            if not valid:break
        if not valid:continue
        touched=neighbors(a)|neighbors(b)|{b}
        for i in edge:
            live_faces[i]=False;count-=1
            for v in faces[i]:adjacent[v].discard(i)
        for i in list(affected):
            for j,v in enumerate(faces[i]):
                if v==a:corner_uv[i][j]=replacements[i,j]
            faces[i]=[b if v==a else v for v in faces[i]];adjacent[b].add(i)
        adjacent[a].clear();live[a]=False;members[b].update(members[a]);members[a].clear()
        for m in members[b]:mapping[m]=b
        maximum=max(maximum,math.sqrt(c))
        for v in touched:versions[v]+=1
        for v in touched:
            for w in neighbors(v):push(v,w);push(w,v)
    used=sorted({v for i,t in enumerate(faces) if live_faces[i] for v in t})
    remap={v:i for i,v in enumerate(used)}; out=[]
    for i,t in enumerate(source):
        if not live_faces[i]:continue
        row=[]
        for c,v in enumerate(faces[i]):
            u,vv=corner_uv[i][c]
            row.extend((remap[v],u,vv))
        row.append(t[9]);out.append(row)
    # Independent final all-frame displacement audit, also covers chained merges.
    actual=max((math.dist(f[i],f[mapping[i]]) for f in frames for i in range(n)),default=0.)
    if actual>limit+1e-8:raise ValueError('animation displacement bound exceeded')
    return used,out,bounds,actual,limit

def resize_texture(data,count,w,h,new):
    result=bytearray()
    for tile in range(count):
        pixels=struct.unpack_from(f'<{w*h}H',data,tile*w*h*2)
        rgba=bytearray()
        for p in pixels:
            r=p>>11;g=(p>>5)&63;b=p&31
            rgba.extend(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2),0 if p==0xf81f else 255))
        image=Image.frombytes('RGBA',(w,h),bytes(rgba)).resize((new,new),Image.Resampling.LANCZOS)
        for r,g,b,a in image.getdata():
            p=((r>>3)<<11)|((g>>2)<<5)|(b>>3)
            if p==0xf81f:p=0xf81e
            result.extend(struct.pack('<H',0xf81f if a<128 else p))
    return bytes(result)

def convert(job):
    path,out,revision,level=job; stored=path.read_bytes();raw=decode_storage_blob(stored)
    digest=hashlib.sha256(raw).hexdigest();receipt=out.with_suffix('.json')
    if out.exists() and receipt.exists():
        cached=json.loads(receipt.read_text())
        if cached.get('base_sha256')==digest and cached.get('revision')==revision:return cached
    p=parse_pack(canonicalize(raw));nf,nv,nt,w,h,ntex=struct.unpack('<6I',p.section(S.ACTOR_INFO).data)
    points=list(struct.iter_unpack('<3h',p.section(S.ACTOR_FRAMES).data))
    frames=[points[i*nv:(i+1)*nv] for i in range(nf)]
    source=list(TRI.iter_unpack(p.section(S.ACTOR_TRIANGLES).data))
    used,tri,bounds,error,limit=simplify(frames,source,error_fraction=.018 if level==1 else .04)
    new=min(w,h,64 if level==1 else 32)
    if w!=h:raise ValueError(f'non-square texture: {path}')
    texture=p.section(S.ACTOR_TEXTURE)
    tex=bytes(texture.data) if new==w else resize_texture(texture.data,ntex,w,h,new)
    for t in tri:
        for c in range(3):
            for k in (c*3+1,c*3+2):t[k]=t[k]*new//w
    fv=b''.join(struct.pack('<3h',*f[v]) for f in frames for v in used)
    meta=LOD_META.pack(1,level,len(raw),nv,nf,nt,w,h,ntex,math.ceil(error*65536),*bounds,bytes.fromhex(digest))
    changes={S.ACTOR_INFO:SectionPayload(S.ACTOR_INFO,struct.pack('<6I',nf,len(used),len(tri),new,new,ntex),1,24),
             S.ACTOR_FRAMES:SectionPayload(S.ACTOR_FRAMES,fv,nf*len(used),6),
             S.ACTOR_TRIANGLES:SectionPayload(S.ACTOR_TRIANGLES,b''.join(TRI.pack(*t) for t in tri),len(tri),32),
             S.ACTOR_TEXTURE:SectionPayload(S.ACTOR_TEXTURE,tex,ntex,new*new*2)}
    sections=[changes.get(s.type,SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)) for s in p.sections]
    result=build_pack(p.magic,sections+[SectionPayload(LOD_SECTION,meta,1,len(meta))],p.source_sha256,flags=p.flags)
    parse_pack(result);encoded=encode_storage_blob(result)
    out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(encoded)
    report=dict(path=path.name,level=level,revision=revision,base_sha256=digest,sha256=hashlib.sha256(result).hexdigest(),
                frames=nf,vertices=[nv,len(used)],triangles=[nt,len(tri)],texture=[w,new],texture_count=ntex,
                raw_bytes=[len(raw),len(result)],stored_bytes=[len(stored),len(encoded)],max_displacement=error,error_limit=limit)
    receipt.write_text(json.dumps(report,indent=2)+'\n');return report

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    ap.add_argument('--output',type=Path,default=ROOT/'build/resources-actor-lod/PAL3')
    ap.add_argument('--limit',type=int,default=0);ap.add_argument('--jobs',type=int,default=4)
    args=ap.parse_args();src=args.source.resolve();out=args.output.resolve();start=time.monotonic()
    if src==out or src in out.parents or not out.is_relative_to(ROOT/'build'):raise ValueError('Use a separate build directory')
    paths=sorted((src/'role').glob('*.p3a'))
    if args.limit:paths=paths[:args.limit]
    revision=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    jobs=[(p,out/f'lod{level}/role'/p.name,revision,level) for p in paths for level in (1,2)];records=[]
    with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for r in pool.map(convert,jobs):
            records.append(r)
            if len(records)%100==0:print(json.dumps(dict(done=len(records),total=len(jobs),seconds=round(time.monotonic()-start,1))),flush=True)
    bundle,members=build_asset_bundle(out)
    (out/'PAL3LOD.PAK').write_bytes(bundle)
    report=dict(records=records,count=len(records),bundle_bytes=len(bundle),bundle_sha256=hashlib.sha256(bundle).hexdigest(),
                source_manifest_sha256=hashlib.sha256((src/'manifest.p3m').read_bytes()).hexdigest(),revision=revision,
                vertices=[sum(r['vertices'][k] for r in records) for k in range(2)],
                triangles=[sum(r['triangles'][k] for r in records) for k in range(2)],
                raw_bytes=[sum(r['raw_bytes'][k] for r in records) for k in range(2)],seconds=time.monotonic()-start)
    (out.parent/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k!='records'}),flush=True)

if __name__=='__main__':main()
