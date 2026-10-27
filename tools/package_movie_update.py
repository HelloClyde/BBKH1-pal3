"""Build a video-only upgrade from an already validated full release."""
from pathlib import Path
import argparse,hashlib,json,zipfile
ROOT=Path(__file__).resolve().parents[1]
DATA='应用/数据/游戏/PAL3/'

def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--full-package',type=Path,required=True)
    p.add_argument('--bda',type=Path,default=ROOT/'build/movie480-ship-release/H1PAL3.bda')
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--output',type=Path,default=ROOT/'dist/仙剑3-H1-480x272-H264视频更新包.zip')
    args=p.parse_args();full=json.loads(args.full_package.with_suffix('.json').read_text(encoding='utf8'))
    metadata=json.loads(args.bda.with_suffix('.build.json').read_text(encoding='utf8'))
    assert sha(args.full_package)==full['archive_sha256'] and sha(args.bda)==metadata['sha256']==full['bda_sha256']
    for source,digest in {**metadata['sources'],**metadata['headers']}.items():assert sha(Path(source))==digest,source
    entries={record['path']:record for record in full['files']}
    assert entries[DATA+'PAL3.PAK']['sha256']=='85c0fd592c457e5c834b12a13496996ba440bc91802e1735f526e01cd56bc51d'
    selected=[('应用/程序/仙剑3.bda',args.bda),(DATA+'manifest.p3m',args.resources/'manifest.p3m')]
    selected += [(DATA+'movie/'+movie.name,movie) for movie in sorted((args.resources/'movie').glob('*.p3v'))]
    assert len(selected)==54
    for name,source in selected:
        assert source.stat().st_size==entries[name]['size'] and sha(source)==entries[name]['sha256'],name
    report=dict(bda_sha256=metadata['sha256'],full_archive_sha256=full['archive_sha256'],
        required_base_pak_sha256=entries[DATA+'PAL3.PAK']['sha256'],movie_count=52,
        dimensions=[480,272],codec='H.264 Baseline',includes_save_files=False,hardware_verified=False,
        files=[entries[name] for name,_ in selected])
    explanation=('仙剑3 · H1 480×272 H.264 视频更新包\n\n'
        '适用于已安装“原版战斗界面完整包”或“战斗视角修正版完整包”的 H1/Y100。\n'
        '把本包“应用”目录合并复制到设备根目录，同时替换游戏程序、manifest 和全部 52 个视频。\n'
        '旧程序不能播放新版视频。PAL3.PAK 和音频文件没有变化，可以保留。\n'
        '保留自己的存档、配置和缩略图；本包不含这些用户文件。\n'
        '若未安装上述资源，请使用 480x272-H264 完整包。\n\n'
        '视频文件从约 543 MB 降为 248 MB，保持 15 FPS 和原有音轨。\n'
        '已通过原生 MIPS 模拟器回归，物理 H1 的实时播放速度尚未验证。\n')
    args.output.parent.mkdir(parents=True,exist_ok=True);temporary=args.output.with_suffix('.zip.partial')
    with zipfile.ZipFile(temporary,'w',zipfile.ZIP_DEFLATED,compresslevel=3) as z:
        for name,source in selected:z.write(source,name)
        z.writestr('更新说明.txt',explanation)
        for path,name in [('LICENSE','LICENSE'),('NOTICE.md','NOTICE.md'),
            ('reference/LICENSE','reference/LICENSE-Apache-2.0'),('reference/NOTICE','reference/P197-NOTICE'),
            ('reference/tinyh264/LICENSE','reference/tinyh264/LICENSE'),('reference/tinyh264/ORIGIN.json','reference/tinyh264/ORIGIN.json'),
            ('docs/NATIVE_H264_MOVIES.md','docs/NATIVE_H264_MOVIES.md'),
            ('build/reports/movies480-resource-verification.json','verification/movies480-resources.json'),
            ('build/movie480-ship-codec/verification.json','verification/movies480-native.json')]:z.write(ROOT/path,name)
        z.writestr('package-manifest.json',json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    with zipfile.ZipFile(temporary) as z:
        assert z.testzip() is None
        for name,_ in selected:
            with z.open(name) as f:assert hashlib.file_digest(f,'sha256').hexdigest()==entries[name]['sha256'],name
        assert not any(Path(n).suffix.lower() in ('.dat','.cfg','.exe','.dll') for n in z.namelist())
    temporary.replace(args.output);report.update(archive_sha256=sha(args.output),archive_bytes=args.output.stat().st_size)
    args.output.with_suffix('.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k!='files'},ensure_ascii=False),flush=True)

if __name__=='__main__':main()
