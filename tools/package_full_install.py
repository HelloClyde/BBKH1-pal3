"""Package a full A/B installation from an exact BDA and resource inventory.

The ZIP contains the program under A/ and complete resources under B/.
No device access, resource conversion, saves or configuration files.
"""
from pathlib import Path
import argparse,hashlib,json,sys
from package_private_runtime import archive,sha

ROOT=Path(__file__).resolve().parents[1]
DATA='应用/数据/游戏/PAL3/'

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('bda','resources','inventory','hardware-proof','output-dir'):
        p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--name')
    a=p.parse_args();bda=a.bda.resolve();resources=a.resources.resolve();out=a.output_dir.resolve()
    assert not out.is_relative_to(resources),'Output must be outside the resource tree'
    out.mkdir(parents=True,exist_ok=True)
    metadata=bda.with_suffix('.build.json')
    if not metadata.is_file():metadata=bda.parent/'H1PAL3.build.json'
    meta=json.loads(metadata.read_text(encoding='utf8'));digest=sha(bda)
    assert digest==meta['sha256'] and meta['asset_mode']=='private-retail-ui'
    assert meta['defines']==json.loads((ROOT/'build-profile.json').read_text())['defines']
    assert meta['sdk_commit']==json.loads((ROOT/'sdk.lock.json').read_text())['commit']
    for name,value in {**meta['sources'],**meta['headers']}.items():assert sha(ROOT/name)==value,name
    proof=json.loads(a.hardware_proof.read_text(encoding='utf8'))
    assert proof['complete'] and proof['bda_sha256']==digest
    sys.path.insert(0,str(ROOT/'sdk'))
    from h1_bda.validate import validate_bda
    assert validate_bda(bda)['ok']
    inventory=json.loads(a.inventory.read_text(encoding='utf8'))['files']
    expected={item['relative']:item for item in inventory}
    assert len(expected)==len(inventory)
    actual={file.relative_to(resources).as_posix() for file in resources.rglob('*') if file.is_file()}
    assert actual==set(expected),'Resource inventory must cover exactly the full source tree'
    assert {'manifest.p3m','PAL3.PAK','PAL3LOD.PAK','PAL3VIS.PAK','PAL3UI.PAK'}<=actual
    entries=[(bda,'A/应用/程序/仙剑3.bda')];total=0
    for name in sorted(actual):
        file=resources/name
        allowed=name in ('manifest.p3m','PAL3.PAK','PAL3LOD.PAK','PAL3VIS.PAK','PAL3UI.PAK') or (
            name.startswith('audio/') and file.suffix=='.p3w') or (name.startswith('movie/') and file.suffix=='.p3v') or (
            name.startswith('role/') and file.suffix=='.p3a')
        assert allowed and '..' not in Path(name).parts,name
        item=expected[name]
        assert file.stat().st_size==item['size'] and sha(file)==item['sha256'],name
        entries.append((file,'B/'+DATA+name));total+=item['size']
    filename=a.name or f'BBKH1-pal3-{digest[:8]}-full-install.zip'
    assert Path(filename).name==filename and filename.endswith('.zip')
    target=out/filename;partial=out/(filename+'.part')
    assert not target.exists() and not partial.exists(),'Choose a fresh output file'
    instructions=out/'安装说明.txt'
    instructions.write_text(
        '仙剑3 H1 完整安装包\n\n'
        '适用：步步高 H1 / Y100，V1.41 固件。\n'
        '1. 退出游戏，解压本包。\n'
        '2. 将 A 文件夹内的内容复制到 H1 A 盘根目录。\n'
        '3. 将 B 文件夹内的内容复制到 H1 B 盘根目录。\n'
        '   不要把 A、B 文件夹本身复制成盘内多余的一层。\n'
        '4. 刷新设备桌面，打开「仙剑3」。\n\n'
        'A 盘程序路径：A:\\应用\\程序\\仙剑3.bda\n'
        'B 盘资源路径：B:\\应用\\数据\\游戏\\PAL3\\\n'
        f'完整资源（含 LOD）占用：{total:,} 字节，约 {total/1048576:.1f} MiB。\n'
        '资源也可整套放在 A 盘同一路径，前提是空间足够。\n'
        '程序优先使用 B 盘有清单的整套资源；切回 A 时请处理 B 盘的旧清单。\n'
        '升级时保留 A 盘根目录的 PAL3S*.DAT、PAL3P*.DAT、PAL3CFG.DAT。\n'
        '本包不含个人存档和配置。\n\n'
        '操作：W/S/A/D 移动；方向键调整镜头；触摸地面寻路；M 打开菜单；\n'
        'Enter/Z/空格确认；Esc/X 取消；机身返回键退出应用。\n'
        '源码及构建说明：https://github.com/HelloClyde/BBKH1-pal3\n'
        '游戏素材及字库权利归原权利人，源码许可证不适用于游戏素材。\n'
        f'程序 SHA256：{digest}\n',encoding='utf-8-sig')
    manifest=out/'installation-manifest.json'
    manifest.write_text(json.dumps(dict(program_sha256=digest,program_bytes=bda.stat().st_size,
        sdk_commit=meta['sdk_commit'],build_metadata_sha256=sha(metadata),
        hardware_bda_verified=True,hardware_proof_sha256=sha(a.hardware_proof),
        resources_bytes=total,resource_files=len(actual),includes_actor_lod=True,
        includes_user_saves=False,resource_inventory_sha256=sha(a.inventory),
        files=[dict(path=name,size=file.stat().st_size,sha256=sha(file)) for file,name in entries]),
        ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    entries.extend([(instructions,'安装说明.txt'),(manifest,'installation-manifest.json')])
    for name in ('LICENSE','NOTICE.md','THIRD_PARTY.md'):entries.append((ROOT/name,'文档/'+name))
    sums=out/'FILES-SHA256SUMS.txt'
    sums.write_text(''.join(sha(file)+'  '+name+'\n' for file,name in entries),encoding='utf8')
    entries.append((sums,'FILES-SHA256SUMS.txt'))
    print(json.dumps(dict(phase='packing',resource_files=len(actual),resource_bytes=total,program_sha256=digest)),flush=True)
    result=archive(partial,entries)
    partial.rename(target);result['name']=target.name
    assert sha(bda)==digest
    (out/(filename+'.package.json')).write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    (out/(filename+'.sha256')).write_text(result['sha256']+'  '+filename+'\n',encoding='utf8')
    print(json.dumps(dict(ok=True,path=str(target),bytes=result['bytes'],sha256=result['sha256'],members=len(entries)),ensure_ascii=False),flush=True)

if __name__=='__main__':main()
