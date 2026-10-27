"""Derive the physical H1 sampler's stack locations from the exact build ELF."""
import argparse,hashlib,json,re
from pathlib import Path
from elftools.elf.elffile import ELFFile
from elftools.dwarf.callframe import FDE
from elftools.dwarf.descriptions import describe_DWARF_expr

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('build',type=Path);args=ap.parse_args()
    folder=args.build.resolve();meta=json.loads((folder/'H1PAL3.build.json').read_text(encoding='utf-8'))
    if hashlib.sha256((folder/'H1PAL3.bda').read_bytes()).hexdigest()!=meta['sha256']:
        raise ValueError('BDA does not match build metadata')
    result={}
    with (folder/'H1PAL3.elf').open('rb') as stream:
        elf=ELFFile(stream);dwarf=elf.get_dwarf_info()
        for cu in dwarf.iter_CUs():
            for die in cu.iter_DIEs():
                name=die.attributes.get('DW_AT_name')
                if (die.tag!='DW_TAG_subprogram' or not name or name.value not in (b'bda_main',b'pal3_run_game')
                        or 'DW_AT_low_pc' not in die.attributes):continue
                scope=name.value.decode();wanted={b'platform'} if scope=='bda_main' else {b'game',b'vm',b'renderer',b'metrics',b'perf_window'}
                result[scope]={}
                for child in die.iter_children():
                    n=child.attributes.get('DW_AT_name');loc=child.attributes.get('DW_AT_location')
                    if n and n.value in wanted:
                        if not loc or loc.form!='DW_FORM_exprloc':raise ValueError('Unsupported variable location')
                        value=describe_DWARF_expr(loc.value,dwarf.structs)
                        if not re.fullmatch(r'\(DW_OP_fbreg: -?\d+\)',value):raise ValueError(value)
                        result[scope][n.value.decode()]=value
                if len(result[scope])!=len(wanted):raise ValueError('Missing sampler location')
        address=meta['symbols']['bda_main']
        for entry in dwarf.CFI_entries():
            if isinstance(entry,FDE) and entry['initial_location']==address:
                result['bda_main_cfa_offsets']=sorted({row['cfa'].offset for row in entry.get_decoded().table})
    if set(result)!={'bda_main','pal3_run_game','bda_main_cfa_offsets'}:raise ValueError('Missing stack layout')
    result['bda_sha256']=meta['sha256'];path=folder/'profile-layout.json'
    path.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result,indent=2))
if __name__=='__main__':main()
