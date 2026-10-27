"""Read-only inventory of a private runtime manifest and its bundle payloads."""
import argparse,collections,hashlib,json,mmap,struct,sys,zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_asset_bundle import BUNDLE_HEADER,BUNDLE_RECORD,bundle_path_hash
from pal3_pack import HEADER,SECTION,SectionType
from pal3_storage import decode_storage_blob

def digest(data):return hashlib.sha256(data).hexdigest()

def bundle(path,names):
    groups=collections.Counter();sections=collections.Counter();magic=collections.Counter();repeated=collections.Counter()
    full_seen={};section_seen={};semantic_seen={};full_duplicates=[];semantic_duplicates=[]
    duplicate_section_bytes=0;duplicate_semantic_bytes=0;details=[];count=0;wrapped=0
    with path.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as mm:
        _,version,count,index_offset,data_offset,file_size=BUNDLE_HEADER.unpack_from(mm)
        assert version==1 and file_size==len(mm)
        for i in range(count):
            key,offset,size=BUNDLE_RECORD.unpack_from(mm,index_offset+i*BUNDLE_RECORD.size)
            name=names.get(key,f'unknown/{key:08x}');groups[name.split('/')[0]]+=size
            raw=mm[offset:offset+size];h=digest(raw)
            if (size,h) in full_seen:full_duplicates.append(dict(path=name,original=full_seen[size,h],bytes=size))
            else:full_seen[size,h]=name
            compressed=raw[:4]==b'P3Z1';wrapped+=compressed
            data=decode_storage_blob(raw);m=data[:4].decode('ascii',errors='replace');magic[m]+=size
            if data[:3] not in (b'P3S',b'P3A',b'P3C',b'P3F',b'P3I',b'P3B'):continue
            header=HEADER.unpack_from(data);n,table=header[4:6];parts=[]
            for j in range(n):
                kind,flags,at,length,num,stride=SECTION.unpack_from(data,table+j*SECTION.size)
                try:label=SectionType(kind).name
                except ValueError:label=f'{kind:08x}'
                content=data[at:at+length];sections[label]+=length
                sh=digest(content);section_key=(kind,flags,num,stride,length,sh)
                if length and section_key in section_seen:duplicate_section_bytes+=length;repeated[label]+=length
                else:section_seen[section_key]=name
                parts.append((kind,flags,num,stride,length,sh))
            semantic=(m,header[3],tuple(parts))
            if semantic in semantic_seen:
                original=semantic_seen[semantic];duplicate_semantic_bytes+=size
                semantic_duplicates.append(dict(path=name,original=original,bytes=size))
            else:semantic_seen[semantic]=name
            details.append(dict(path=name,bytes=size,wrapped=compressed,decoded_bytes=len(data)))
    return dict(bytes=file_size,members=count,wrapped_members=wrapped,groups=dict(groups.most_common()),
        sections=dict(sections.most_common()),magic_bytes=dict(magic),
        exact_duplicate_bytes=sum(x['bytes'] for x in full_duplicates),exact_duplicates=full_duplicates,
        payload_identical_except_provenance_bytes=duplicate_semantic_bytes,semantic_duplicates=semantic_duplicates,
        repeated_section_bytes=duplicate_section_bytes,repeated_sections=dict(repeated.most_common()),top_members=sorted(details,key=lambda x:-x['bytes'])[:20])

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--resources',type=Path,required=True)
    p.add_argument('--lod',type=Path,required=True);p.add_argument('--runtime-manifest',type=Path,required=True)
    p.add_argument('--output',type=Path,default=ROOT/'build/resource-size-audit.json');a=p.parse_args()
    manifest=json.loads(a.runtime_manifest.read_text(encoding='utf-8'))
    assets=manifest['assets'];base=next(x for x in assets if x['name'].endswith('-resources.zip'))
    group=collections.Counter();ext=collections.Counter();audio_formats=collections.Counter()
    file_duplicates=[];file_seen={}
    for name,item in base['members'].items():
        relative=name.split('/PAL3/',1)[1];group[relative.split('/')[0] if '/' in relative else relative]+=item['size'];ext[Path(relative).suffix]+=item['size']
        k=(item['size'],item['sha256'])
        if k in file_seen:file_duplicates.append(dict(path=relative,original=file_seen[k],bytes=item['size']))
        else:file_seen[k]=relative
        if relative.startswith('audio/'):
            with (a.resources/relative).open('rb') as stream:header=stream.read(32)
            magic,version,head,rate,bits,channels,samples,crc,flags,reserved=struct.unpack('<4sHHIHH4I',header)
            audio_formats[f'{rate}Hz/{bits}bit/{channels}ch/v{version}']+=1
    names={}
    for line in (a.resources/'PAL3.PAK.LST').read_text(encoding='utf-8').splitlines():
        name=line.split('\t')[0];names[bundle_path_hash(name)]=name
    result=dict(base_bytes=manifest['resources_bytes'],lod_bytes=manifest['optional_lod_bytes'],
        download_zip_bytes=sum(x['bytes'] for x in assets if x['name'].endswith(('-resources.zip','-actor-lod.zip'))),
        base_groups=dict(group.most_common()),file_extension_bytes=dict(ext),audio_formats=dict(audio_formats),
        file_duplicate_bytes=sum(x['bytes'] for x in file_duplicates),file_duplicates=file_duplicates,
        main_bundle=bundle(a.resources/'PAL3.PAK',names),lod_bundle=bundle(a.lod,{}),
        repeated_sections_are_estimates_not_removable_without_format_work=True)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    summary={k:v for k,v in result.items() if k not in ('main_bundle','lod_bundle','file_duplicates')}
    for key in ('main_bundle','lod_bundle'):
        summary[key]={k:v for k,v in result[key].items() if k not in ('semantic_duplicates','exact_duplicates','top_members')}
    print(json.dumps(summary,ensure_ascii=False),flush=True)

if __name__=='__main__':main()
