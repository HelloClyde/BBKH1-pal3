"""Prepare explicit runtime assets for an owner-authorized private Release.

Never reads a save directory or includes build logs. Keep this output separate
from dist/, which remains the independently audited source-only CI output.
"""
import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
DATA='应用/数据/游戏/PAL3/'

def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def load(path):return json.loads(path.read_text(encoding='utf-8'))

def archive(path,entries):
    expected={name:dict(size=p.stat().st_size,sha256=sha(p)) for p,name in entries}
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for p,name in entries:
            info=zipfile.ZipInfo(name,date_time=(2026,10,27,0,0,0))
            info.compress_type=zipfile.ZIP_DEFLATED;info.external_attr=0o100644<<16
            with p.open('rb') as src,z.open(info,'w',force_zip64=True) as dst:shutil.copyfileobj(src,dst)
    with zipfile.ZipFile(path) as z:
        assert set(z.namelist())==set(expected) and len(z.namelist())==len(expected)
        for name,entry in expected.items():
            with z.open(name) as stream:assert hashlib.file_digest(stream,'sha256').hexdigest()==entry['sha256'],name
            assert z.getinfo(name).file_size==entry['size'],name
    return dict(name=path.name,bytes=path.stat().st_size,sha256=sha(path),members=expected)

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('bda','resources','resource-manifest','lod','hardware-proof','drive-proof'):
        ap.add_argument('--'+name,type=Path,required=True)
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/private-release')
    a=ap.parse_args();out=a.output_dir.resolve()
    if not out.is_relative_to((ROOT/'build').resolve()):raise ValueError('Private output must stay under ignored build/')
    out.mkdir(parents=True,exist_ok=True);version=(ROOT/'VERSION').read_text().strip()
    hw,drives=load(a.hardware_proof),load(a.drive_proof);bda_sha=sha(a.bda)
    assert hw['ok'] and hw['bda_sha256']==bda_sha and hw['native_first_save'] and hw['native_cold_title_load']
    assert drives['ok'] and drives['bda_sha256']==bda_sha
    assert {'a-only','b-only','both-prefer-b','partial-b-no-mixing'} <= {c['label'] for c in drives['cases'] if c['ok']}
    entries=[];resource_root=a.resources.resolve()
    for entry in load(a.resource_manifest)['files']:
        if not entry['path'].startswith(DATA):continue
        relative=entry['path'][len(DATA):];p=(resource_root/relative).resolve()
        assert p.is_relative_to(resource_root) and '..' not in Path(relative).parts
        assert p.is_file() and p.stat().st_size==entry['size'] and sha(p)==entry['sha256'],relative
        assert p.suffix.lower() in ('.p3m','.pak','.p3w','.p3v'),relative
        entries.append((p,entry['path']))
    assert len(entries)==247 and sum(p.stat().st_size for p,_ in entries)==932174840
    assert sha(a.lod)=='7dc4880c842a3b88b8fd9cbe3e28247421b876611626aa901b33972bcf13a024'
    assets=[]
    for kind,members in [('program',[(a.bda,'应用/程序/仙剑3.bda')]),('resources',entries),('actor-lod',[(a.lod,DATA+'PAL3LOD.PAK')])]:
        path=out/f'BBKH1-pal3-v{version}-{kind}.zip';item=archive(path,members);assets.append(item)
        print(json.dumps(dict(prepared=path.name,bytes=item['bytes'])),flush=True)
    shutil.copyfile(a.bda,out/'H1PAL3.bda')
    assets.append(dict(name='H1PAL3.bda',bytes=a.bda.stat().st_size,sha256=bda_sha))
    install='''# A / B 盘安装

程序包 program.zip 解压到 H1 的 A 盘根目录，得到 A:\\应用\\程序\\仙剑3.bda，刷新桌面后运行。也可将 H1PAL3.bda 重命名为仙剑3.bda后复制到此处。

主资源 resources.zip 整包解压到 A 或 B 盘根目录，得到该盘的 应用\\数据\\游戏\\PAL3\\manifest.p3m、PAL3.PAK、audio/ 和 movie/。不要把程序包和数据包解压进多一层目录。数据包约 889 MiB，先确认剩余空间；A 盘空间不足时使用 B 盘。

可选 actor-lod.zip 含约 83 MiB 的 PAL3LOD.PAK，也解压到所选资源盘根目录；没有它时程序仍能运行。A、B 都有 manifest 时优先选 B，并从同一盘读取整套资源。请勿拆开分放两盘，或在 B 盘留下只有 manifest 的残包；不会自动拼接 A 盘数据。

存档 PAL3S000.DAT…PAL3S019.DAT、缩略图 PAL3P*.DAT 和配置 PAL3CFG.DAT 仍在 A 盘根目录。压缩包不含个人存档或配置，升级时保留自己的文件。

W/S/A/D 移动，方向键转镜头，触摸地面寻路，M 打开菜单，Enter/Z/空格确认，Esc/X 返回，机身返回键退出。音乐、音效新配置默认 10%。首次存档及重启后读取问题已修复；旧的缺失主记录档不能恢复原进度。

这些附件仅随用户授权的私有仓库存放。商业游戏素材不适用源码 GPL 许可证，也不能因更改仓库可见性而自动公开。源码 CI 的透明素材探针不是此处的可玩 BDA。尚未自然全流程通关，原生 480×272 移动约 7.68–8.18 FPS，15 FPS 目标未完成。
'''
    (out/'INSTALL-A-B.md').write_text(install,encoding='utf-8')
    assets.append(dict(name='INSTALL-A-B.md',bytes=(out/'INSTALL-A-B.md').stat().st_size,sha256=sha(out/'INSTALL-A-B.md')))
    meta=dict(version=version,private_repository_only=True,bda_sha256=bda_sha,includes_user_saves=False,
        includes_firmware=False,resources_bytes=932174840,optional_lod_bytes=a.lod.stat().st_size,
        resource_drive_priority=['B','A'],resource_path=DATA,assets=assets,
        validation=dict(native_save_and_title_load=True,ab_filesystem_model_cases=[c['label'] for c in drives['cases']],
                        hardware_ab_matrix=False,full_playthrough=False))
    (out/'runtime-manifest.json').write_text(json.dumps(meta,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    names=[x['name'] for x in assets]+['runtime-manifest.json']
    (out/'RUNTIME-SHA256SUMS.txt').write_text(''.join(sha(out/name)+'  '+name+'\n' for name in names),encoding='utf-8')
    print(json.dumps(dict(ok=True,assets=names+['RUNTIME-SHA256SUMS.txt'],bda_sha256=bda_sha)),flush=True)

if __name__=='__main__':main()
