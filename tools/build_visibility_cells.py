"""Bake conservative BVH visibility over camera volumes, not sampled images.

Only interval-proven true/false results replace runtime frustum tests. Other
views retain the exact existing renderer. Geometry and draw order are untouched.
"""
from pathlib import Path
import argparse,hashlib,json,math,struct,sys,zlib
import numpy as np
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import decode_storage_blob,encode_storage_blob

def trunc_div(a,b):
    a=np.asarray(a,dtype=np.int64);return np.where(a<0,-((-a)//b),a//b)

def hierarchy(sectors):
    centers=trunc_div(sectors[:,:3]+sectors[:,3:6],2)
    extents=(sectors[:,3:6]-sectors[:,:3]+1)//2
    low=centers-extents;high=centers+extents
    ids=[i for i,s in enumerate(sectors) if s[8]==65535]
    nodes=[];slots=[];selected=[]
    def rec(ids,first,depth):
        index=len(nodes);nodes.append(None);slots.append(255)
        lo=low[ids].min(axis=0);hi=high[ids].max(axis=0)
        left=right=0
        if depth<7:
            slots[index]=len(selected);selected.append(index)
        if len(ids)>8:
            axis=int(np.argmax(hi-lo));ids=sorted(ids,key=lambda i:(int(centers[i,axis]),i))
            half=len(ids)//2;left=rec(ids[:half],first,depth+1);right=rec(ids[half:],first+half,depth+1)
        nodes[index]=[*(int(v) for v in lo),*(int(v) for v in hi),first,len(ids),left,right]
        return index
    rec(ids,0,0)
    raw=b''.join(struct.pack('<6i4H',*n) for n in nodes)
    return nodes,bytes(slots),selected,zlib.crc32(raw)&0xffffffff

def bake(name,data,output,step=512):
    p=parse_pack(data);sec=p.section(0x20006)
    sectors=np.array(list(struct.iter_unpack('<6hIIHH',sec.data)),dtype=np.int64)
    nodes,slots,selected,node_crc=hierarchy(sectors)
    info=struct.unpack('<6I2i',p.section(0x20001).data);width,height,*_=info;focal,cy=info[-2:];cx=width//2
    xyz=np.array([nodes[i][:6] for i in selected],dtype=np.int64)
    center=trunc_div(xyz[:,:3]+xyz[:,3:],2);extent=(xyz[:,3:]-xyz[:,:3]+1)//2
    bounds_lo=center-extent;bounds_hi=center+extent
    origin_x=math.floor((int(sectors[:,0].min())-1024)/step)*step
    origin_z=math.floor((int(sectors[:,2].min())-1024)/step)*step
    nx=math.ceil((int(sectors[:,3].max())+1025-origin_x)/step)
    nz=math.ceil((int(sectors[:,5].max())+1025-origin_z)/step)
    y_origin,y_step,ny=128,256,2
    templates=[]
    for view in range(32):
        yaw=2*math.pi*view/32;pitch=math.radians(-24)
        sy,co,sp,cp=math.sin(yaw),math.cos(yaw),math.sin(pitch),math.cos(pitch)
        nominal=np.rint(np.array([co,0,sy,-sy*sp,cp,co*sp,sy*cp,sp,-co*cp])*32767).astype(np.int64)
        templates.append(np.r_[nominal,np.maximum(nominal-4096,-32768),np.minimum(nominal+4096,32767)])
    templates=np.array(templates,dtype=np.int64)
    stride=(len(selected)+3)//4;rows=nx*nz*ny*32
    masks=np.zeros((rows,stride),dtype=np.uint8);statistics=np.zeros(3,dtype=np.int64)
    for iy in range(ny):
      for iz in range(nz):
       for ix in range(nx):
        eye_lo=np.array([origin_x+ix*step,y_origin+iy*y_step,origin_z+iz*step])
        eye_hi=eye_lo+np.array([step-1,y_step-1,step-1])
        dlo=bounds_lo-eye_hi;dhi=bounds_hi-eye_lo
        for view,t in enumerate(templates):
            blo=t[9:18].reshape(3,3);bhi=t[18:27].reshape(3,3)
            products=np.stack([dlo[:,None,:]*blo,dlo[:,None,:]*bhi,dhi[:,None,:]*blo,dhi[:,None,:]*bhi])
            low=products.min(axis=0).sum(axis=2)//32768-4
            high=-((-products.max(axis=0).sum(axis=2))//32768)+4
            safe=(np.maximum(abs(dlo),abs(dhi))[:,None,:]*np.maximum(abs(blo),abs(bhi))).sum(axis=2).max(axis=1)<=2147483647
            outside=(high[:,2]<=30)|(low[:,2]>=1900)|(-high[:,0]>high[:,2]*cx//focal)|\
                (low[:,0]>high[:,2]*(width-cx)//focal)|(low[:,1]>high[:,2]*cy//focal)|\
                (-high[:,1]>high[:,2]*(height-cy)//focal)
            inside=(low[:,2]>30)&(high[:,2]<1900)&(-low[:,0]<=low[:,2]*cx//focal)&\
                (high[:,0]<=low[:,2]*(width-cx)//focal)&(high[:,1]<=low[:,2]*cy//focal)&\
                (-low[:,1]<=low[:,2]*(height-cy)//focal)
            state=np.where(safe & outside,0,np.where(safe & inside,2,1)).astype(np.uint8)
            statistics+=np.bincount(state,minlength=3)
            row=(((iy*nz+iz)*nx+ix)*32+view)
            for shift in range(4):masks[row,:len(state[shift::4])]|=state[shift::4]<<(shift*2)
    source_crc=struct.unpack_from('<I',data,24)[0]
    meta=struct.pack('<24I',1,source_crc,len(sectors),len(nodes),sum(s[8]==65535 for s in sectors),32,
        origin_x&0xffffffff,origin_z&0xffffffff,step,nx,nz,y_origin,y_step,ny,
        focal,cx,cy,width,height,stride,len(selected),node_crc,rows,0)
    sections=[SectionPayload(0x20030,meta,1,96),SectionPayload(0x20031,templates.astype('<i4').tobytes(),32,108),
        SectionPayload(0x20032,slots,len(slots),1),SectionPayload(0x20033,masks.tobytes(),len(masks)*stride,1)]
    encoded=encode_storage_blob(build_pack(b'P3I\0',sections,p.source_sha256));output.mkdir(parents=True,exist_ok=True)
    filename=f'{source_crc:08x}.p3i';(output/filename).write_bytes(encoded)
    return dict(scene=name,file='visibility/'+filename,stored_bytes=len(encoded),decoded_bytes=len(build_pack(b'P3I\0',sections,p.source_sha256)),
        nodes=len(nodes),baked_nodes=len(selected),grid=[nx,ny,nz],view_count=32,states=statistics.tolist(),source_crc=f'{source_crc:08x}',
        sha256=hashlib.sha256(encoded).hexdigest(),node_crc=f'{node_crc:08x}')

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--resources',type=Path,required=True)
    ap.add_argument('--output',type=Path,required=True);ap.add_argument('--scene',action='append',required=True);a=ap.parse_args()
    raw=(a.resources/'PAL3.PAK').read_bytes();index={h:(o,n) for h,o,n in parse_asset_bundle(raw)};records=[]
    for scene in a.scene:
        offset,size=index[bundle_path_hash('scene/'+scene+'.p3s')]
        record=bake(scene,decode_storage_blob(raw[offset:offset+size]),a.output/'visibility');records.append(record);print(json.dumps(record),flush=True)
    (a.output.parent/'visibility-build.json').write_text(json.dumps(dict(records=records),indent=2)+'\n')
if __name__=='__main__':main()
