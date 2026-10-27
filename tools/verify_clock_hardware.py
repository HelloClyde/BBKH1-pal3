"""Verify retained normal-game clock snapshots against physical H1 captures."""
import argparse,hashlib,json,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def cpu_mhz(cpccr,cppcr):
    div=(1,2,3,4,6,8,12,16,24,32)[cpccr&15]
    return 12*((cppcr>>23)+2)/(((cppcr>>18)&31)+2)/(1<<((cppcr>>16)&3))/div
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--build',type=Path,required=True);ap.add_argument('--captures',type=Path,required=True)
    a=ap.parse_args();meta=json.loads((a.build/'H1PAL3.build.json').read_text())
    assert hashlib.sha256((a.build/'H1PAL3.bda').read_bytes()).hexdigest()==meta['sha256']
    events=[json.loads(s) for s in (a.captures/'session.jsonl').read_text(encoding='utf-8').splitlines()]
    rows=[]
    for route in ('q01','m01','q09'):
        snapshots=[]
        for phase,state in (('active',1),('exit',2)):
            name=f'{route}-{phase}-clock.bin'
            raw=(a.captures/name).read_bytes();v=struct.unpack('<52I',raw)
            event=next(e for e in reversed(events) if e['op']=='memory' and e['request'].get('name')==name)
            assert event['request']['address']==meta['symbols']['h1_clock_stats'] and event['result']['bytes']==208
            assert v[:4]==(0x48434c4b,408,state,0),v[:4]
            assert cpu_mhz(v[30],v[31])==408
            if phase=='exit':
                for n in range(11):
                    mask=~0x400 if n==1 else ~0x80 if n==9 else ~0
                    assert v[8+n]&mask==v[41+n]&mask,(route,n)
                assert cpu_mhz(v[41],v[42])==336
            snapshots.append(dict(phase=phase,state=state,raw_sha256=hashlib.sha256(raw).hexdigest()))
        rows.append(dict(route=route,running_mhz=408,restored_mhz=336,error=0,
                         saved_registers_restored=True,snapshots=snapshots))
    cleanup=next(e['result'] for e in reversed(events) if e['op']=='file_stat' and e['request'].get('path','').endswith('AUTOTEST.P3T'))
    assert cleanup['exists']==0
    end=next(e for e in reversed(events) if e['op']=='quit')
    assert end['desktop']['state_name']=='done' and end['desktop']['return_code']==0 and end['desktop']['menu_idle']==1
    assert end['status']['keys_low']==end['status']['keys_high']==end['status']['exec_state']==0
    result=dict(ok=True,bda_sha256=meta['sha256'],routes=rows,test_fixture_removed=True,
        debug_remains_running=end['status']['state']==1,scope='three bounded physical full-game runs; not long-term stability')
    (a.captures/'clock-verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result))
if __name__=='__main__':main()
