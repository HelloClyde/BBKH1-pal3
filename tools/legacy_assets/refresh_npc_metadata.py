"""Restore licensed Hold height/animation metadata without rebuilding geometry.

Updates loose scene packs and the latest manifest only. The caller must rebuild
PAL3.PAK after other parallel resource conversions have also completed.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from build_assets import (ENTRY_SCENE,KNOWN_RETAIL_ROLE_TEMPLATE_ALIASES,
    replace_manifest_entry_metadata)
from pack_scene import SCN_ROLE,encode_role_hold_metadata
from pal3_convert import locate_lzo
from pal3_formats import CpkArchive,LzoDecoder,read_scn
from pal3_pack import SectionPayload,SectionType,build_pack,parse_pack
from pal3_storage import decode_storage_blob,encode_storage_blob


def update_pack(raw, roles):
    pack=parse_pack(raw);section=pack.section(SectionType.SCENE_ROLES)
    assert section.stride==SCN_ROLE.size
    records=bytearray(section.data)
    for offset in range(0,len(records),SCN_ROLE.size):
        row=list(SCN_ROLE.unpack_from(records,offset))
        if row[0] not in roles:
            raise ValueError(f'packed role {row[0]} has no licensed source')
        row[-1]=encode_role_hold_metadata(roles[row[0]])
        SCN_ROLE.pack_into(records,offset,*row)
    if records==bytes(section.data):return raw
    return build_pack(pack.magic,(SectionPayload(s.type,
        bytes(records) if s.type==SectionType.SCENE_ROLES else bytes(s.data),
        count=s.count,stride=s.stride,flags=s.flags) for s in pack.sections),
        pack.source_sha256,flags=pack.flags)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install',type=Path,required=True)
    parser.add_argument('--resources',type=Path,required=True)
    parser.add_argument('--report',type=Path,required=True)
    args=parser.parse_args();decoder=LzoDecoder(locate_lzo(None))
    archives={};replacements={};changed=[];restored=0
    for path in sorted((args.resources/'scene').glob('*.p3s')):
        scene,subscene=path.stem.split('_',1)
        if scene not in archives:
            archives[scene]=CpkArchive(args.install/'scene'/f'{scene}.cpk',decoder)
        archive=archives[scene];source=read_scn(archive.read(subscene+'.scn'))
        roles={role.index:role for role in source.roles}
        alias=KNOWN_RETAIL_ROLE_TEMPLATE_ALIASES.get((scene,subscene.lower()))
        if alias:
            template,ids=alias
            roles.update({role.index:role for role in read_scn(archive.read(template+'.scn')).roles if role.index in ids})
        raw=decode_storage_blob(path.read_bytes());new=update_pack(raw,roles)
        # Keep all entries for the final manifest refresh. A previous run may
        # have written scenes but stopped before its atomic manifest update.
        name=path.relative_to(args.resources).as_posix();replacements[name]=new
        if new==raw:continue
        restored+=len(roles);stored=encode_storage_blob(new)
        temporary=path.with_suffix('.npc.tmp');temporary.write_bytes(stored);temporary.replace(path)
        changed.append(name)
    # Read after the slow scene work so a completed unrelated conversion is
    # preserved. Refuse to overwrite a manifest changed during our update.
    manifest=args.resources/'manifest.p3m';before=manifest.read_bytes();updated=before
    for name,raw in replacements.items():
        updated=replace_manifest_entry_metadata(updated,name,raw,expected_kind=ENTRY_SCENE)
    if manifest.read_bytes()!=before:raise RuntimeError('manifest changed concurrently; rerun metadata refresh')
    if updated!=before:
        temporary=manifest.with_suffix('.npc.tmp');temporary.write_bytes(encode_storage_blob(updated));temporary.replace(manifest)
    result={'scene_packs_updated':len(changed),'roles_restored':restored,
        'manifest_sha256':hashlib.sha256(manifest.read_bytes()).hexdigest(),
        'bundle_rebuild_required':True,'scene_paths':sorted(changed)}
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k!='scene_paths'}))


if __name__=='__main__':main()
