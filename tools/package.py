"""Package a verified native BDA with the owner's converted game resources."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]

def digest(path):
    value = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(1024 * 1024), b''):
            value.update(block)
    return value.hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources', type=Path, default=ROOT / 'build/resources-combat-ui/PAL3')
    parser.add_argument('--bda', type=Path, default=ROOT / 'build/release/H1PAL3.bda')
    parser.add_argument('--output', type=Path, default=ROOT / 'dist/仙剑3-H1-原版战斗界面完整包.zip')
    parser.add_argument('--verification', type=Path, default=ROOT / 'build/combat-ui-ship-acceptance/verification.json')
    parser.add_argument('--npc-verification', type=Path, default=ROOT / 'build/combat-ui-ship-npc/verification.json')
    parser.add_argument('--combo-verification', type=Path, default=ROOT / 'build/combat-ui-ship-combo/verification.json')
    parser.add_argument('--resource-reports', type=Path, default=ROOT/'build/reports/resources-combat-ui')
    parser.add_argument('--host-report', type=Path, default=ROOT/'build/reports/host-combat-ui-ship.json')
    parser.add_argument('--host-log', type=Path, default=ROOT/'build/combat-ui-ship-host.log')
    parser.add_argument('--keyboard-verification', type=Path, default=ROOT/'build/combat-ui-ship-keyboard/verification.json')
    parser.add_argument('--touch-verification', type=Path, default=ROOT/'build/combat-ui-ship-touch/verification.json')
    parser.add_argument('--native-resource-report', type=Path, default=ROOT/'build/reports/h1-native-resources.json')
    parser.add_argument('--npc-completeness', type=Path, default=ROOT/'build/reports/npc-completeness-native480.json')
    parser.add_argument('--title-extraction',type=Path,default=ROOT/'build/reports/title-resources.json')
    parser.add_argument('--title-resources',type=Path,default=ROOT/'build/reports/title-resource-verification.json')
    parser.add_argument('--title-tests',type=Path,default=ROOT/'build/combat-ui-ship-title')
    parser.add_argument('--game-menu-extraction',type=Path,default=ROOT/'build/reports/game-menu-extraction.json')
    parser.add_argument('--game-menu-resources',type=Path,default=ROOT/'build/reports/game-menu-resource-verification.json')
    parser.add_argument('--game-menu-test',type=Path,default=ROOT/'build/combat-ui-ship-menu/verification.json')
    parser.add_argument('--live-resource-proof',type=Path,default=ROOT/'build/reports/ui3d-resource-verification.json')
    parser.add_argument('--live-extraction',type=Path,default=ROOT/'build/reports/ui3d-extraction.json')
    parser.add_argument('--texture-profile',type=Path,default=ROOT/'build/reports/texture-profile128.json')
    parser.add_argument('--cold-preview',type=Path,default=ROOT/'build/combat-ui-ship-cold/verification.json')
    parser.add_argument('--book-preview',type=Path,default=ROOT/'build/combat-ui-ship-book/verification.json')
    parser.add_argument('--battle-resources',type=Path,default=ROOT/'build/reports/combat-ui-resource-verification.json')
    parser.add_argument('--battle-extraction',type=Path,default=ROOT/'build/reports/combat-ui-extraction.json')
    parser.add_argument('--battle-test',type=Path,default=ROOT/'build/combat-ui-ship-mips/verification.json')
    parser.add_argument('--camera-test',type=Path,help='Additional native battle-framing regression report')
    parser.add_argument('--movie-resources',type=Path,help='Verified native AVC replacement of the movie layer')
    parser.add_argument('--movie-extraction',type=Path)
    parser.add_argument('--movie-test',type=Path)
    args = parser.parse_args()
    meta = json.loads(args.bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    if digest(args.bda) != meta['sha256']:
        raise ValueError('BDA differs from its build metadata')
    if not meta.get('headers'):
        raise ValueError('Rebuild with header fingerprints before packaging')
    for name, expected in {**meta['sources'], **meta['headers']}.items():
        if digest(Path(name)) != expected:
            raise ValueError(f'Source changed since build: {name}')
    verification = json.loads(args.verification.read_text(encoding='utf-8'))
    if not verification.get('ok') or verification.get('sha256') != meta['sha256']:
        raise ValueError('Release verification does not match this BDA')
    required_cases = {'newgame', 'm06-save', 'first-victory', 'field-encounter',
                      'final-battle', 'ending-return', 'cold-load-v3', 'cold-load-v4',
                      'cold-load-v5', 'idle-clock', 'complete-opening'}
    passed_cases = {case['case'] for case in verification.get('cases', []) if case.get('ok')}
    if not required_cases.issubset(passed_cases):
        raise ValueError('Required release regressions are incomplete: ' + ', '.join(sorted(required_cases-passed_cases)))
    integrity_path=args.resource_reports/'bundle-integrity.json'
    integrity = json.loads(integrity_path.read_text(encoding='utf-8'))
    if (integrity.get('status') != 'clean'
            or integrity['bundle_sha256'] != digest(args.resources / 'PAL3.PAK')
            or integrity['manifest_sha256'] != digest(args.resources / 'manifest.p3m')):
        raise ValueError('Resource audit does not match this package')
    if verification.get('resources') != {'PAL3.PAK':integrity['bundle_sha256'],
                                       'manifest.p3m':integrity['manifest_sha256']}:
        raise ValueError('Production regressions used different resources')
    for name in ('pal3-source-coverage.json','pal3-completeness.json'):
        if json.loads((args.resource_reports/name).read_text(encoding='utf-8')).get('status')!='clean':
            raise ValueError('Resource audit failed: '+name)
    host=json.loads(args.host_report.read_text(encoding='utf-8'))
    if (not host.get('ok') or host.get('log_sha256')!=digest(args.host_log)
            or host.get('bda_sha256')!=meta['sha256']):
        raise ValueError('Host test log differs from its report')
    feature_reports=[]
    for path,label in ((args.npc_verification,'npc-regressions'),
                       (args.combo_verification,'combo-regressions')):
        feature=json.loads(path.read_text(encoding='utf-8'))
        if not feature.get('ok') or feature.get('bundle_sha256')!=integrity['bundle_sha256']:
            raise ValueError(f'{label} does not match the packaged resources')
        probe=path.parent/'H1PAL3.build.json'
        inputs=json.loads(probe.read_text(encoding='utf-8'))
        for name,expected in {**inputs['sources'],**inputs['headers']}.items():
            if digest(Path(name))!=expected:
                raise ValueError(f'{label} source changed: {name}')
        feature_reports.append((path,'verification/'+label+'.json'))
    files = [(args.bda, '应用/程序/仙剑3.bda')]
    data_root = '应用/数据/游戏/PAL3/'
    for name in ('manifest.p3m', 'PAL3.PAK'):
        files.append((args.resources / name, data_root + name))
    for name, suffix in (('audio', '.p3w'), ('movie', '.p3v')):
        members = sorted((args.resources / name).rglob('*' + suffix))
        if not members:
            raise ValueError(f'No {name} resources found')
        files += [(path, data_root + path.relative_to(args.resources).as_posix()) for path in members]
    for name in ('README.md', 'LICENSE', 'NOTICE.md'):
        files.append((ROOT / name, name))
    files.append((ROOT / 'reference/LICENSE', 'reference/LICENSE-Apache-2.0'))
    files.append((ROOT / 'reference/NOTICE', 'reference/P197-NOTICE'))
    files += [(path, 'docs/' + path.name) for path in sorted((ROOT / 'docs').glob('*.md'))]
    files.append((args.verification, 'verification/mips-regressions.json'))
    files.append((integrity_path, 'verification/resource-integrity.json'))
    files+=feature_reports
    files.append((args.npc_completeness,'verification/npc-completeness.json'))
    files.append((ROOT/'build/platform-probe/verification.json','verification/native-pixel-output.json'))
    files.append((ROOT/'build/native480-texture-qa/comparison.json','verification/texture-detail-comparison.json'))
    for name in ('combo-camera-verification.json',
                 'combo-actor-verification.json','combo-audio-mix.json',
                 'audio-combo-stream-verification.json'):
        files.append((ROOT/'build/reports'/name,'verification/'+name))
    files.append((ROOT/'build/reports/original-performances/assembly.json','verification/combo-assembly.json'))
    files.append((args.host_report,'verification/host-tests.json'))
    files.append((args.host_log,'verification/host-tests.log'))
    for path,name in ((args.keyboard_verification,'keyboard'),(args.touch_verification,'touch')):
        control=json.loads(path.read_text(encoding='utf-8'))
        if not control.get('ok'):raise ValueError(f'{name} input verification failed')
        inputs=json.loads((path.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
        for source,expected in {**inputs['sources'],**inputs['headers']}.items():
            if digest(Path(source))!=expected:raise ValueError(f'{name} test source changed: {source}')
        files.append((path,'verification/'+name+'.json'))
    live=json.loads(args.live_resource_proof.read_text(encoding='utf-8'))
    battle=json.loads(args.battle_resources.read_text(encoding='utf-8'))
    art_manifest_sha256=integrity['manifest_sha256']
    if args.movie_resources:
        if not args.movie_extraction or not args.movie_test:raise ValueError('AVC packaging requires extraction and native playback reports')
        movies=json.loads(args.movie_resources.read_text(encoding='utf-8'))
        movie_extraction=json.loads(args.movie_extraction.read_text(encoding='utf-8'))
        playback=json.loads(args.movie_test.read_text(encoding='utf-8'))
        movie_inputs=json.loads((args.movie_test.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
        if (not movies.get('ok') or not movies.get('preserved_base_game_data') or
            movies.get('manifest_sha256')!=integrity['manifest_sha256'] or
            movies.get('bundle_sha256')!=integrity['bundle_sha256'] or
            movies.get('base_manifest_sha256')!=battle.get('manifest_sha256') or
            movies.get('base_bundle_sha256')!=battle.get('bundle_sha256') or
            movies.get('parent_proof_sha256')!=digest(args.battle_resources) or
            movies.get('extraction_report_sha256')!=digest(args.movie_extraction) or
            movies.get('replaced_movie_records')!=52 or movies.get('verified_frames')!=32430 or
            movies.get('preserved_audio_streams')!=193 or not movies.get('all_frames_match_ffmpeg') or
            not movie_extraction.get('ok') or movie_extraction.get('dimensions')!=[480,272] or
            movie_extraction.get('format_version')!=4 or movie_extraction.get('movie_count')!=52 or
            movie_extraction.get('manifest_sha256')!=integrity['manifest_sha256'] or
            not playback.get('ok') or not playback.get('all_case_pixels_match') or
            playback.get('real_movies_checked')!=52 or len(playback.get('cases',[]))!=63 or
            playback.get('sha256')!=movie_inputs['sha256'] or
            playback.get('manifest_sha256')!=integrity['manifest_sha256'] or
            playback.get('bundle_sha256')!=integrity['bundle_sha256'] or
            playback.get('leaked_allocations') or playback.get('leaked_handles')):
            raise ValueError('Native AVC movie replacement is not bound to this package')
        for source,expected in {**movie_inputs['sources'],**movie_inputs['headers']}.items():
            if digest(Path(source))!=expected:raise ValueError('Movie playback source changed: '+source)
        art_manifest_sha256=movies['base_manifest_sha256']
        files.extend(((args.movie_resources,'verification/movies480-resources.json'),
                      (args.movie_extraction,'verification/movies480-extraction.json'),
                      (args.movie_test,'verification/movies480-native.json'),
                      (ROOT/'reference/tinyh264/LICENSE','reference/tinyh264/LICENSE'),
                      (ROOT/'reference/tinyh264/ORIGIN.json','reference/tinyh264/ORIGIN.json')))
        files.extend((image,'verification/movies480-screenshots/'+image.name)
                     for image in sorted(args.movie_test.parent.glob('*.png')))
    if (not battle.get('ok') or not battle.get('preserved_base_game_data') or
        battle.get('manifest_sha256')!=art_manifest_sha256 or
        battle.get('bundle_sha256')!=integrity['bundle_sha256'] or
        battle.get('base_manifest_sha256')!=live.get('manifest_sha256') or
        battle.get('base_bundle_sha256')!=live.get('bundle_sha256') or
        battle.get('parent_proof_sha256')!=digest(args.live_resource_proof) or
        battle.get('extraction_report_sha256')!=digest(args.battle_extraction) or
        battle.get('layout_sha256')!=digest(ROOT/'include/pal3_combat_ui_assets.inc') or
        battle.get('retail_layout_sha256')!=digest(ROOT/'build/battle-ui-research/retail-layout.json')):
        raise ValueError('Battle UI resource append is not bound to this package')
    battle_trial=json.loads(args.battle_test.read_text(encoding='utf-8'))
    battle_inputs=json.loads((args.battle_test.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
    if (not battle_trial.get('ok') or battle_trial.get('sha256')!=battle_inputs['sha256'] or
        battle_trial.get('bundle_sha256')!=integrity['bundle_sha256'] or
        battle_trial.get('manifest_sha256')!=integrity['manifest_sha256'] or
        battle_trial.get('leaked_allocations') or battle_trial.get('leaked_handles')):
        raise ValueError('Battle UI controls/rendering regressions failed or used different resources')
    for source,expected in {**battle_inputs['sources'],**battle_inputs['headers']}.items():
        if digest(Path(source))!=expected:raise ValueError('Battle UI source changed: '+source)
    files.extend(((args.battle_resources,'verification/battle-ui-resources.json'),
                  (args.battle_extraction,'verification/battle-ui-extraction.json'),
                  (args.battle_test,'verification/battle-ui-mips.json'),
                  (ROOT/'build/battle-ui-research/retail-layout.json','verification/battle-ui-retail-layout.json')))
    files.extend((image,'verification/battle-ui-screenshots/'+image.name) for image in sorted(args.battle_test.parent.glob('*.png')))
    if args.camera_test:
        camera=json.loads(args.camera_test.read_text(encoding='utf-8'))
        camera_inputs=json.loads((args.camera_test.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
        if (not camera.get('ok') or camera.get('sha256')!=camera_inputs['sha256'] or
            camera.get('bundle_sha256')!=integrity['bundle_sha256'] or
            camera.get('manifest_sha256')!=integrity['manifest_sha256'] or
            len(camera.get('cases',[]))!=9 or len(camera.get('snapshots',[]))!=27 or
            camera.get('leaked_allocations') or camera.get('leaked_handles')):
            raise ValueError('Battle camera regressions failed or used different resources')
        for source,expected in {**camera_inputs['sources'],**camera_inputs['headers']}.items():
            if digest(Path(source))!=expected:raise ValueError('Battle camera source changed: '+source)
        files.append((args.camera_test,'verification/battle-camera-mips.json'))
        files.extend((image,'verification/battle-camera-screenshots/'+image.name)
                     for image in sorted(args.camera_test.parent.glob('*.png')))
    if (not live.get('ok') or not live.get('preserved_base_game_data') or
        live.get('manifest_sha256')!=battle['base_manifest_sha256'] or
        live.get('bundle_sha256')!=battle['base_bundle_sha256'] or
        live.get('extraction_report_sha256')!=digest(args.live_extraction) or
        live.get('texture_profile_sha256')!=digest(args.texture_profile) or
        live.get('previous_menu_verification_sha256')!=digest(args.game_menu_resources)):
        raise ValueError('Live-model and reduced-texture proof differs from this package')
    files.extend(((args.live_resource_proof,'verification/live-ui-resources.json'),
                  (args.live_extraction,'verification/live-ui-extraction.json'),
                  (args.texture_profile,'verification/texture-profile.json'),
                  (ROOT/'build/texture-comparison/comparison.json','verification/texture-comparison.json'),
                  (ROOT/'build/texture-comparison/native-comparison.png','verification/texture-comparison.png')))
    menu=json.loads(args.game_menu_resources.read_text(encoding='utf-8'))
    if (not menu.get('ok') or not menu.get('preserved_base_resources') or
        menu.get('manifest_sha256')!=live['base_manifest_sha256'] or
        menu.get('bundle_sha256')!=live['base_bundle_sha256'] or
        menu.get('extraction_report_sha256')!=digest(args.game_menu_extraction) or
        menu.get('layout_sha256')!=digest(ROOT/'include/pal3_game_ui_assets.inc') or
        menu.get('title_verification_sha256')!=digest(args.title_resources)):
        raise ValueError('Game-menu resource addition does not match this package')
    ui_test=json.loads(args.game_menu_test.read_text(encoding='utf-8'))
    ui_inputs=json.loads((args.game_menu_test.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
    if (not ui_test.get('ok') or ui_test.get('case')!='full' or ui_test.get('sha256')!=ui_inputs['sha256'] or
        ui_test.get('bundle_sha256')!=integrity['bundle_sha256'] or
        ui_test.get('manifest_sha256')!=integrity['manifest_sha256'] or
        ui_test.get('leaked_allocations') or ui_test.get('leaked_handles')):
        raise ValueError('Game-menu MIPS test failed or used different resources')
    for source,expected in {**ui_inputs['sources'],**ui_inputs['headers']}.items():
        if digest(Path(source))!=expected:raise ValueError('Game-menu test source changed: '+source)
    files.extend(((args.game_menu_extraction,'verification/game-menu-extraction.json'),
                  (args.game_menu_resources,'verification/game-menu-resources.json'),
                  (args.game_menu_test,'verification/game-menu-mips.json')))
    files.extend((image,'verification/game-menu-screenshots/'+image.name)
                 for image in sorted(args.game_menu_test.parent.glob('*.png')))
    for path,case in ((args.cold_preview,'cold'),(args.book_preview,'book')):
        probe=json.loads(path.read_text(encoding='utf-8'))
        inputs=json.loads((path.parent/'H1PAL3.build.json').read_text(encoding='utf-8'))
        if (not probe.get('ok') or probe.get('case')!=case or
            probe.get('sha256')!=ui_test['sha256'] or inputs['sha256']!=probe['sha256'] or
            probe.get('bundle_sha256')!=integrity['bundle_sha256'] or
            probe.get('manifest_sha256')!=integrity['manifest_sha256'] or
            probe.get('leaked_allocations') or probe.get('leaked_handles')):
            raise ValueError('Book/cold-preview test failed or used different resources: '+case)
        for source,expected in {**inputs['sources'],**inputs['headers']}.items():
            if digest(Path(source))!=expected:raise ValueError('Book/cold-preview source changed: '+source)
        files.append((path,'verification/live-ui-'+case+'.json'))
        files.extend((image,'verification/live-ui-'+case+'/'+image.name) for image in sorted(path.parent.glob('*.png')))
    title=json.loads(args.title_resources.read_text(encoding='utf-8'))
    if (not title.get('ok') or not title.get('preserved_base_resources') or
        title.get('manifest_sha256')!=menu['base_manifest_sha256'] or
        title.get('bundle_sha256')!=menu['base_bundle_sha256'] or
        title.get('extraction_report_sha256')!=digest(args.title_extraction) or
        title.get('layout_sha256')!=digest(ROOT/'include/pal3_title_layout.inc')):
        raise ValueError('Original-menu extraction does not match this package')
    files.extend(((args.title_extraction,'verification/original-menu-extraction.json'),
                  (args.title_resources,'verification/original-menu-resources.json')))
    for case in ('menus','newgame-touch','load-first','load-eight'):
        path=args.title_tests/case/'verification.json'
        trial=json.loads(path.read_text(encoding='utf-8'))
        if (not trial.get('ok') or trial.get('sha256')!=meta['sha256'] or
            trial.get('bundle_sha256')!=integrity['bundle_sha256'] or
            trial.get('manifest_sha256')!=integrity['manifest_sha256'] or
            trial.get('menu_music')!={'track':'PI01','non_silent_pcm_before_submenus':True}):
            raise ValueError('Original-menu MIPS test differs from this package: '+case)
        files.append((path,'verification/original-menu-'+case+'.json'))
        files.extend((image,'verification/menu-screenshots/'+case+'/'+image.name)
                     for image in sorted(path.parent.glob('*.png')))
    if args.native_resource_report:
        native=json.loads(args.native_resource_report.read_text(encoding='utf-8'))
        if not native.get('ok') or native['manifest_sha256']!=title['base_manifest_sha256']:
            raise ValueError('Native texture extraction report differs from this package')
        files.append((args.native_resource_report,'verification/native-texture-extraction.json'))
    total = sum(path.stat().st_size for path, _ in files)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(args.output.parent).free < total + 16 * 1024 * 1024:
        raise ValueError('Insufficient free space; choose another --output drive')
    report = {'bda_sha256': meta['sha256'], 'file_count': len(files),
              'uncompressed_bytes': total, 'hardware_verified': False,
              'includes_save_files': False, 'files': []}
    temporary = args.output.with_suffix('.zip.partial')
    with zipfile.ZipFile(temporary, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=3) as archive:
        for path, name in files:
            archive.write(path, name)
            report['files'].append({'path': name, 'size': path.stat().st_size, 'sha256': digest(path)})
        archive.writestr('package-manifest.json', json.dumps(report, ensure_ascii=False, indent=2))
    with zipfile.ZipFile(temporary) as archive:
        failed = archive.testzip()
        if failed:
            raise ValueError(f'ZIP checksum failure: {failed}')
    temporary.replace(args.output)
    report['archive_sha256'] = digest(args.output)
    report['archive_bytes'] = args.output.stat().st_size
    args.output.with_suffix('.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k != 'files'}, ensure_ascii=False, indent=2))

if __name__ == '__main__':
    main()
