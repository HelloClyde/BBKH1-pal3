"""Extract retail in-game UI, descriptions and model previews for native H1.

The title release is retained intact. Only new ui/game images are appended.
Menu previews are rasterized from retail POL geometry and its original DDS,
not substituted drawings. The source executable is never packaged.
"""
from __future__ import annotations
import argparse
import hashlib
import io
import json
import math
import shutil
import struct
import sys
from pathlib import Path
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from extract_title_resources import RetailLibrary,fit,pack_image,b
from pal3_storage import encode_storage_blob
from pal3_gdb import read_combat_database
from pal3_formats import read_pol
import numpy as np


def render_model(archive, item):
    model=item.model_id.lower(); icon=item.icon_id.lower()
    candidates=[f'{prefix}/{model}/{model}.pol' for prefix in ('item','weapon')]
    pol_path=next((p for p in candidates if p in archive.entries),None)
    if not pol_path:return None,None
    meshes=read_pol(archive.read(pol_path))
    used=[pol_path]
    def texture_for(material):
        if not material.texture_names:return None
        name=material.texture_names[-1].replace('\\','/').split('/')[-1].lower()
        variant=f'{pol_path.rsplit("/",1)[0]}/{model}{icon}.dds'
        default=pol_path.rsplit('/',1)[0]+'/'+name
        texture_path=variant if variant in archive.entries else default
        if texture_path not in archive.entries:
            texture_path=str(Path(texture_path).with_suffix('.dds')).replace('\\','/')
        if texture_path not in archive.entries:return None
        used.append(texture_path)
        return np.array(Image.open(io.BytesIO(archive.read(texture_path))).convert('RGBA'))
    output=raster_meshes(meshes,texture_for)
    return output,sorted(set(used)) if output is not None else None


def raster_meshes(meshes,texture_for):
    points=np.array([v[:3] for mesh in meshes for v in mesh.vertices],dtype=float)
    if not len(points):return None
    # Fixed oblique view; retain shape, material UVs, per-item texture variant.
    yaw,pitch=math.radians(28),math.radians(12)
    rot=np.array([[math.cos(yaw),0,math.sin(yaw)],
        [-math.sin(yaw)*math.sin(pitch),math.cos(pitch),math.cos(yaw)*math.sin(pitch)],
        [-math.sin(yaw)*math.cos(pitch),-math.sin(pitch),math.cos(yaw)*math.cos(pitch)]])
    points=points@rot.T
    low=points.min(axis=0);high=points.max(axis=0)
    scale=82/max(float(high[0]-low[0]),float(high[1]-low[1]),0.01)
    center=(low+high)/2
    projected=(points-center)*scale;projected[:,0]+=48;projected[:,1]=48-projected[:,1]
    output=np.zeros((96,96,4),dtype=np.uint8);depth=np.full((96,96),-np.inf)
    base=0
    for mesh in meshes:
        verts=projected[base:base+len(mesh.vertices)];base+=len(mesh.vertices)
        for material in mesh.materials:
            tex=texture_for(material)
            if tex is None:continue
            for ids in material.triangles:
                uv=np.array([[mesh.vertices[i][3],mesh.vertices[i][4]] for i in ids])
                triangle=verts[list(ids)]
                x0,y0=max(0,int(np.floor(triangle[:,:2].min(axis=0))[0])),max(0,int(np.floor(triangle[:,:2].min(axis=0))[1]))
                x1,y1=min(95,int(np.ceil(triangle[:,:2].max(axis=0))[0])),min(95,int(np.ceil(triangle[:,:2].max(axis=0))[1]))
                if x1<x0 or y1<y0:continue
                ax,ay=triangle[0,:2];bx,by=triangle[1,:2];cx,cy=triangle[2,:2]
                den=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
                if abs(den)<1e-7:continue
                yy,xx=np.mgrid[y0:y1+1,x0:x1+1];xx=xx+.5;yy=yy+.5
                wa=((by-cy)*(xx-cx)+(cx-bx)*(yy-cy))/den
                wb=((cy-ay)*(xx-cx)+(ax-cx)*(yy-cy))/den;wc=1-wa-wb
                zz=wa*triangle[0,2]+wb*triangle[1,2]+wc*triangle[2,2]
                tx=wa*uv[0,0]+wb*uv[1,0]+wc*uv[2,0]
                ty=wa*uv[0,1]+wb*uv[1,1]+wc*uv[2,1]
                color=tex[np.clip((ty*tex.shape[0]).astype(int),0,tex.shape[0]-1),
                          np.clip((tx*tex.shape[1]).astype(int),0,tex.shape[1]-1)]
                region=depth[y0:y1+1,x0:x1+1]
                mask=(wa>=-1e-6)&(wb>=-1e-6)&(wc>=-1e-6)&(zz>region)&(color[:,:,3]>16)
                region[mask]=zz[mask];output[y0:y1+1,x0:x1+1][mask]=color[mask]
    if not output[:,:,3].any():return None
    return Image.fromarray(output)


class Atlas:
    def __init__(self,lib):
        self.lib=lib;self.image=Image.new('RGBA',(512,1024));self.x=0;self.y=0;self.row=0;self.rects={};self.pending=[]
    def add(self,key,path,size):
        image=fit(self.lib.read(path),size)
        self.rects[key]=None;self.pending.append((key,image))
    def finish(self):
        for key,image in sorted(self.pending,key=lambda pair:(-pair[1].height,-pair[1].width)):
            if self.x+image.width>512:self.x=0;self.y+=self.row+2;self.row=0
            if self.y+image.height>1024:raise ValueError('UI atlas overflow: '+key)
            self.image.alpha_composite(image,(self.x,self.y))
            self.rects[key]=(self.x,self.y,*image.size)
            self.x+=image.width+2;self.row=max(self.row,image.height)
        self.image=self.image.crop((0,0,512,((self.y+self.row+15)//16)*16))


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install',type=Path,required=True)
    ap.add_argument('--source',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--output',type=Path,default=ROOT/'build/resources-menu/PAL3')
    ap.add_argument('--report',type=Path,default=ROOT/'build/reports/game-menu-extraction.json')
    ap.add_argument('--preview',type=Path,default=ROOT/'build/game-menu-artwork')
    args=ap.parse_args();install,source,output=(p.resolve() for p in (args.install,args.source,args.output))
    if source==output or source in output.parents or install==output or install in output.parents:raise ValueError('Use a separate output directory')
    output.mkdir(parents=True,exist_ok=True);args.preview.mkdir(parents=True,exist_ok=True)
    for path in source.rglob('*'):
        if path.is_file() and path.name not in ('PAL3.PAK','PAL3.PAK.LST'):
            target=output/path.relative_to(source)
            if not target.exists():target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(path,target)
    archive=b.CpkArchive(install/'basedata/basedata.cpk',b.LzoDecoder(b.locate_lzo(None)))
    lib=RetailLibrary(archive);atlas=Atlas(lib);prefix='ui/gamemainui/'
    tabs=('state','equip','magic','prop','sword','battle_array','justicebook','system')
    for name in tabs:
        for state in range(3):atlas.add(f'tab_{name}{state}',prefix+f'communal/stpctl/{name}{state}.tga',(50,23))
    for name in ('nosword','nojusticebook'):atlas.add(name,prefix+f'communal/stpctl/{name}.tga',(50,23))
    for state in range(3):atlas.add(f'exit{state}',prefix+f'communal/stpctl/exit{state}.tga',(20,26))
    for member in range(5):
        for state in range(3):atlas.add(f'head{member}{state}',prefix+f'communal/rolehead{member}{state}.tga',(30,40))
        for state in range(3):atlas.add(f'formation{member}{state}',prefix+f'lineup/head{member}{state}.tga',(27,29))
    atlas.add('nobody',prefix+'lineup/nobody.tga',(27,29))
    for group,names in (('equip',('weapon','cloth','hat','shoes','adorn')),
        ('magic',('shui','huo','feng','lei','tu','suang','skill','combo')),
        ('prop',('resume','attack','treasure','special','smelt','ancient'))):
        for name in names:
            for state in range(3):atlas.add(f'{group}_{name}{state}',prefix+f'{group}/{name}{state}.tga',(22,25))
    for name in ('sortfunc','sortuse','sortprice'):
        for state in range(3):atlas.add(name+str(state),prefix+f'communal/{name}{state}.tga',(58,12))
    for name,size in (('save',(72,20)),('load',(72,20)),('exitgame',(37,38)),('pgup',(16,18)),('pgdw',(16,18))):
        for state in range(2):atlas.add(name+str(state),prefix+f'system/{name}{state}.tga',size)
    for state in range(3):atlas.add('save_note'+str(state),prefix+f'system/note{state}.tga',(278,42))
    for name in ('yes','no'):
        for state in range(3):atlas.add(name+str(state),prefix+f'muidialog/normal/{name}{state}.tga',(54,16))
    atlas.add('dialog',prefix+'muidialog/normal/dlgbackground.tga',(250,104))
    atlas.add('list_grid',prefix+'prop/list_grid.tga',(222,23))
    atlas.add('time_money',prefix+'communal/timemoney.tga',(106,34))
    atlas.add('music_slider',prefix+'system/musicbar.tga',(8,140))
    atlas.add('sfx_slider',prefix+'system/musiceffect.tga',(8,140))
    atlas.add('slider_thumb',prefix+'communal/scroll/scrollbar0.tga',(13,14))
    for name in ('j','q','s'):atlas.add('bar_'+name,prefix+f'communal/{name}_barprogress.tga',(60,5))
    for index in range(6):
        for state in range(2):atlas.add(f'ai{index}{state}',prefix+f'lineup/lineup{index}{state}.tga',(40,14))
    atlas.add('lineup_role',prefix+'lineup/roleframe.tga',(225,50))
    atlas.add('stone',prefix+'sword/longjingshi.tga',(50,49))
    atlas.add('no_stone',prefix+'sword/unlongjingshi.tga',(50,49))
    for name in ('shui','huo','lei','feng','tu'):
        for side in ('lunar','positive'):
            for state in range(3):atlas.add(f'sword_{name}_{side}{state}',prefix+f'sword/wulingbtn/{name}_{side}{state}.tga',(20,24))
    atlas.finish()
    images={'common':atlas.image};poses=Image.new('RGBA',(300,140))
    for index in range(5):poses.alpha_composite(fit(lib.read(prefix+f'state/portrait{index}.tga'),(58,132)),(index*60,0))
    images['portraits']=poses
    def panel(canvas,name,rect):
        x,y,w,h=rect;canvas.alpha_composite(fit(lib.read(prefix+name),(w,h)),(x,y))
    backgrounds={}
    # Native widths expand the panel spacing; all portraits and button circles
    # keep their aspect ratio. Bottom controls follow the retail eight-tab bar.
    for page in tabs:
        bg=Image.new('RGBA',(480,272))
        for src,rect in (('communal/stpctl/stpbarl.tga',(0,246,154,26)),
                         ('communal/stpctl/stpbarm.tga',(154,246,307,26)),
                         ('communal/stpctl/stpbarr.tga',(461,246,19,26))):panel(bg,src,rect)
        if page=='state':
            for index in range(4):
                panel(bg,'state/shade.tga',(index*96,0,96,244))
                panel(bg,'state/nobodyframe.tga',(index*96,151,94,85))
            panel(bg,'state/frame.tga',(384,0,96,244))
        elif page in ('equip','magic','prop'):
            panel(bg,page+'/frame.tga',(0,0,120,244))
            for src,rect in (('topframel.tga',(0,0,18,54)),('topframelm.tga',(18,0,144,54)),
                ('topframem.tga',(162,0,9,54)),('topframerm.tga',(171,0,154,54)),('topframer.tga',(325,0,19,54))):
                panel(bg,'communal/equiptopframe/'+src,rect)
            panel(bg,'equip/listframe.tga' if page!='magic' else 'magic/listframe.tga',(126,58,226,181))
            panel(bg,'communal/info.tga',(356,58,124,181))
        elif page=='battle_array':
            panel(bg,'lineup/frame.tga',(0,0,86,244))
            # Original five-element formation texture and its floor markings.
            floor=lib.read('ui/gamemainui/lineup/wl.tga')
            bg.alpha_composite(fit(floor,(245,210)),(87,20))
            panel(bg,'communal/info.tga',(356,0,124,244))
        elif page=='system':
            panel(bg,'system/frame.tga',(0,0,80,244))
            panel(bg,'system/topbar.tga',(84,0,396,9))
            panel(bg,'system/bottombar.tga',(84,231,396,16))
        elif page=='sword':
            panel(bg,'sword/swordframe.tga',(0,0,130,244))
            panel(bg,'sword/wulingcontrol.tga',(132,30,54,190))
            panel(bg,'sword/swordremark.tga',(358,58,122,180))
            panel(bg,'equip/listframe.tga',(188,58,166,181))
        elif page=='justicebook':
            # Original book page textures instead of an invented blue panel.
            left=lib.read('ui/gamemainui/justicebook/cvd/e.tga')
            right=lib.read('ui/gamemainui/justicebook/cvd/d.tga')
            bg.alpha_composite(fit(left,(186,224)),(88,10))
            bg.alpha_composite(fit(right,(194,224)),(274,10))
        images['page_'+page]=bg
    gdb=archive.read('cbdata/pal3_softstar.gdb');database=read_combat_database(gdb)
    # Preserve native font coverage, adding only characters needed by the UI.
    item_records=[];thumbs={};preview_sources={};fallback=[]
    for ordinal,item in enumerate(sorted(database.items.values(),key=lambda i:i.item_id)):
        group,index=divmod(ordinal,16);key='items_'+str(group).zfill(2)
        if key not in thumbs:thumbs[key]=Image.new('RGBA',(192,192))
        cache=args.preview/'items'/f'{item.item_id}.png';cache.parent.mkdir(exist_ok=True)
        provenance=cache.with_suffix('.json')
        if cache.exists() and provenance.exists():
            icon=Image.open(cache).convert('RGBA');used=json.loads(provenance.read_text())
        else:
            icon,used=render_model(archive,item)
            if icon is None:
                category='weapon' if item.item_type==11 else 'hat' if item.item_type==8 else 'cloth' if item.item_type==7 else 'shoes' if item.item_type==9 else 'adorn' if item.item_type==10 else 'resume'
                directory='equip' if category!='resume' else 'prop'
                icon=lib.read(prefix+f'{directory}/{category}0.tga');fallback.append(item.item_id)
                used=[prefix+f'{directory}/{category}0.tga']
            icon=fit(icon,(48,48));icon.save(cache);provenance.write_text(json.dumps(used),encoding='utf-8')
        sx,sy=(index%4)*48,(index//4)*48
        thumbs[key].alpha_composite(fit(icon,(48,48)),(sx,sy))
        preview_sources[str(item.item_id)]=used
        description=item.description.replace('$','\n').strip()
        item_records.append((item.item_id,description,group,sx,sy))
    images.update(thumbs)
    from pal3_pack import parse_pack,SectionType as S
    from pal3_storage import decode_storage_blob
    from pal3_formats import PolMesh,PolMaterial
    actor_paths={}
    for actor_id,action,path,*_ in b.decode_manifest_actor_entries((source/'manifest.p3m').read_bytes()):
        actor_paths.setdefault(actor_id,[]).append((action,path))
    monsters=[];monster_sources={};monster_sheets={};missing_monsters=[]
    for actor in sorted(database.actors.values(),key=lambda a:a.actor_id):
        try:model_id=actor.actor_id if actor.actor_type==0 else b.actor_runtime_id(actor.model_id)
        except ValueError:continue
        choices=actor_paths.get(model_id,[])
        if not choices:missing_monsters.append(actor.actor_id);continue
        choices.sort(key=lambda pair:((pair[0] not in ('J01','Z1','Z01')),pair[0]))
        _,path=choices[0];raw=decode_storage_blob((source/path).read_bytes());pack=parse_pack(raw)
        info=struct.unpack('<6I',pack.section(S.ACTOR_INFO).data)
        frame=np.frombuffer(pack.section(S.ACTOR_FRAMES).data,dtype='<i2',count=info[1]*3).reshape((-1,3))
        cache=args.preview/'monsters'/f'{actor.actor_id}.png';cache.parent.mkdir(exist_ok=True)
        if cache.exists():icon=Image.open(cache).convert('RGBA')
        else:
            rgb=np.frombuffer(pack.section(S.ACTOR_TEXTURE).data,dtype='<u2').reshape((info[5],info[4],info[3]))
            textures=np.zeros((*rgb.shape,4),dtype=np.uint8)
            textures[:,:,:,0]=((rgb>>11)<<3)|((rgb>>11)>>2)
            textures[:,:,:,1]=(((rgb>>5)&63)<<2)|(((rgb>>5)&63)>>4)
            textures[:,:,:,2]=((rgb&31)<<3)|((rgb&31)>>2)
            textures[:,:,:,3]=np.where(rgb==0xf81f,0,255)
            vertices=[];groups={}
            triangle_section=pack.section(S.ACTOR_TRIANGLES)
            for i in range(triangle_section.count):
                tri=struct.unpack_from('<HiiHiiHiiH',triangle_section.data,i*32)
                face=[]
                for corner in range(3):
                    ident,u,v=tri[corner*3:corner*3+3];face.append(len(vertices))
                    vertices.append((*map(float,frame[ident]),u/8192,v/8192))
                groups.setdefault(tri[9],[]).append(tuple(face))
            materials=[PolMaterial(True,[str(index)],faces) for index,faces in groups.items()]
            icon=raster_meshes([PolMesh(vertices,materials)],lambda material:textures[int(material.texture_names[0])])
            if icon is None:missing_monsters.append(actor.actor_id);continue
            icon.save(cache)
        ordinal=len(monsters);group,index=divmod(ordinal,4);key=f'monsters_{group:02d}'
        if key not in monster_sheets:monster_sheets[key]=Image.new('RGBA',(192,192))
        sx,sy=(index%2)*96,(index//2)*96;monster_sheets[key].alpha_composite(icon,(sx,sy))
        monsters.append((actor.actor_id,group,sx,sy,actor.description))
        monster_sources[str(actor.actor_id)]=dict(path=path,model_actor_id=model_id,sha256=hashlib.sha256(raw).hexdigest())
    images.update(monster_sheets)
    digest=hashlib.sha256(lib.tli+gdb+json.dumps(lib.used,sort_keys=True).encode()).digest()
    records=[];entries=[]
    for name,image in images.items():
        relative=f'ui/game/{name}.p3i';data=pack_image(image,digest)
        b.write_atomic(output/relative,encode_storage_blob(data));image.save(args.preview/(name+'.png'))
        entries.append(b.ManifestInput(6,relative,data));records.append(dict(path=relative,dimensions=list(image.size),sha256=hashlib.sha256(data).hexdigest()))
    from pack_font import decode_font_pack,encode_font_pack
    from extract_menu_fonts import decode_tft
    from pal3_storage import decode_storage_blob
    _,_,old_glyphs,_=decode_font_pack(decode_storage_blob((source/'ui/PAL3.p3f').read_bytes()))
    texts=''.join(i.description+i.name for i in database.items.values())+''.join(s.description+s.name for s in database.skills.values())
    texts+=''.join(a.description+a.name for a in database.actors.values())
    texts+=(ROOT/'src/game_ui.c').read_text(encoding='utf-8')
    texts+='状态装备仙术道具魔剑阵型降妖谱系统精气神等级经验武防速运水火风雷土金钱时间恢复攻击仙宝剧情矿石古董全部数量价格灵力吉运当前上限装备卸下无物品未习得队员目标使用请选择返回保存读取进度空损坏确认取消离开游戏确定储存进度音乐音效音量抗锯齿双线性开启关闭手动全力谨慎普通阴阳净化同步率攻击力龙精石材料预览消耗龙精石数量不足尚未开启第页选择标签人物详情滚动修改失败成功无法使用未持有不可使用无记录已净化待净化需先取得魔剑确认净化取消净化魔剑技有效等级神耗气耗使用次数配方未满足禁止此处覆写已有进度最近'
    codepoints=sorted(set(old_glyphs)|{ord(c) for c in texts if ord(c)>=128})
    font_source=archive.read('gbdata/unicode12.tft');font_size,font_stride=decode_tft(font_source);glyphs={}
    for cp in codepoints:
        if cp>=65536:raise ValueError('Menu character is outside the retail TFT')
        original=font_source[20+cp*font_stride:20+(cp+1)*font_stride]
        raw=bytearray(24)
        for y in range(12):
            for x in range(12):
                bit=y*font_size+x
                if original[bit//8]&(1<<(bit%8)):raw[y*2+x//8]|=1<<(7-x%8)
        glyphs[cp]=bytes(raw)
    font_data=encode_font_pack(glyphs,hashlib.sha256(font_source).digest(),width=12,height=12)
    b.write_atomic(output/'ui/game/font.p3f',encode_storage_blob(font_data));entries.append(b.ManifestInput(4,'ui/game/font.p3f',font_data))
    records.append(dict(path='ui/game/font.p3f',kind=4,glyphs=len(glyphs),sha256=hashlib.sha256(font_data).hexdigest()))
    manifest=b.upsert_manifest_entries((source/'manifest.p3m').read_bytes(),entries);b.write_atomic(output/'manifest.p3m',manifest)
    layout=['/* Generated from the licensed retail UI texture library. */','enum pal3_ui_sprite_id {']
    layout+=['    UI_'+name.upper()+',' for name in atlas.rects]
    layout+=['    UI_SPRITE_COUNT','};','static const pal3_ui_sprite_t ui_sprites[] = {']
    layout+=['    {'+', '.join(map(str,rect))+'}, /* '+name+' */' for name,rect in atlas.rects.items()]
    layout+=['};','static const pal3_ui_item_t ui_items[] = {']
    for item_id,description,group,sx,sy in item_records:
        layout.append('    {'+f'{item_id}u, {group}, {sx}, {sy}, '+json.dumps(description,ensure_ascii=False)+'},')
    layout+=['};','static const pal3_ui_skill_t ui_skills[] = {']
    for skill in sorted(database.skills.values(),key=lambda s:s.skill_id):
        layout.append('    {'+str(skill.skill_id)+'u, '+json.dumps(skill.description.replace('$','\n').strip(),ensure_ascii=False)+'},')
    layout+=['};','static const pal3_ui_item_t ui_monsters[] = {']
    for ident,group,sx,sy,description in monsters:
        layout.append('    {'+f'{ident}u, {group}, {sx}, {sy}, '+json.dumps(description.replace('$','\n').strip(),ensure_ascii=False)+'},')
    layout+=['};','']
    (ROOT/'include/pal3_game_ui_assets.inc').write_text('\n'.join(layout),encoding='utf-8')
    report=dict(ok=True,resolution=[480,272],source=str(source),output=str(output),
        base_manifest_sha256=hashlib.sha256((source/'manifest.p3m').read_bytes()).hexdigest(),
        manifest_sha256=hashlib.sha256(manifest).hexdigest(),images=records,
        originals=lib.used,preview_sources=preview_sources,monster_sources=monster_sources,unavailable_monster_previews=missing_monsters,generic_category_icons=fallback,
        gdb_sha256=hashlib.sha256(gdb).hexdigest(),
        layout_sha256=hashlib.sha256((ROOT/'include/pal3_game_ui_assets.inc').read_bytes()).hexdigest(),
        note='Retail panel art, portraits, eight tabs, item descriptions and fixed-view model previews; H1 native spacing')
    args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(ok=True,images=len(images),sprites=len(atlas.rects),items=len(item_records),generic_icons=len(fallback),manifest_sha256=report['manifest_sha256'])),flush=True)


if __name__=='__main__':main()
