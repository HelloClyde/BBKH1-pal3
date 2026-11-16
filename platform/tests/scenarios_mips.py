"""Explicit AUTOTEST fixtures: representative scenes, native save I/O and combat.

These scenarios establish test starting states. They are not a natural playthrough.
Production resources and the source save directory remain read-only.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import time
import sys
from gameplay_mips import Pal3Machine,ROOT,WORK,PREFIX
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0,UC_MIPS_REG_SP

CASES={
    'm06-save':{'scene':'M06','subscene':'1','global_id':-32768,'global_value':21500,'procedure_id':0},
    'q05':{'scene':'Q05','subscene':'q05','global_id':-32768,'global_value':30200,'procedure_id':0,'auto_confirm':1},
    'm25':{'scene':'M25','subscene':'3','global_id':-32768,'global_value':150100,'procedure_id':0,'auto_confirm':1},
    'final-battle':{'scene':'M25','subscene':'3','procedure_id':1004,'source_pc':1645,'source_once':1,
                    'auto_confirm':1,'combat_party_mask':1,'combat_ally_hp':1,'combat_no_game_over':1},
    'first-battle':{'scene':'M02','subscene':'1','procedure_id':1001,'global_id':-32768,
                    'global_value':11200,'auto_confirm':1,'party_mask':2},
    'first-victory':{'scene':'M02','subscene':'1','procedure_id':1001,'source_pc':1526,'source_once':1,
                    'auto_confirm':1,'combat_party_mask':31},
    'field-encounter':{'scene':'M01','subscene':'2','procedure_id':0,'auto_confirm':1,
                       'party_mask':31,'combat_party_mask':31,'player_x':369,'player_z':-475,
                       'player_nav_layer':0,'player_facing_x_q15':32767,'player_facing_z_q15':0},
    'ending-return':{'scene':'M25','subscene':'3','procedure_id':1005,'source_pc':3561,'source_once':1},
    'cold-load':None,
}

def encode(config):
    if 'player_x' in config:
        sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
        from pack_autotest import encode_autotest
        return encode_autotest(config)
    # P3T1 v3 fixture format; offsets are relative to its 8-byte disk header.
    fields={'procedure_id':(0,'I'),'global_id':(4,'h'),'global_value':(8,'i'),
            'auto_confirm':(13,'B'),'source_pc':(108,'I'),'source_once':(42,'B'),
            'combat_party_mask':(37,'B'),'combat_ally_hp':(48,'i'),'combat_no_game_over':(33,'B'),
            'combat_unbeatable':(32,'B'),'party_mask':(17,'B')}
    flags={'global_id':12,'scene':15,'source_pc':41,'combat_party_mask':36,
           'combat_ally_hp':34,'combat_no_game_over':31,'combat_unbeatable':31,'party_mask':16}
    result=bytearray(180);struct.pack_into('<IHH',result,0,0x31543350,3,180)
    for name,value in config.items():
        if name in ('scene','subscene'):
            raw=value.encode('ascii');assert 0<len(raw)<8
            off=144 if name=='scene' else 152;result[off:off+8]=raw.ljust(8,b'\0')
        else:
            offset,kind=fields[name];struct.pack_into('<'+kind,result,8+offset,value)
        if name in flags:result[8+flags[name]]=1
    return bytes(result)

class ScenarioMachine(Pal3Machine):
    def __init__(self,bda,resources,out,case,frames,save=None,clock_step=5):
        self.case=case;self.seen_markers=set();self.save_pending=False
        self.field_return_frame=None
        super().__init__(bda,resources,out,'fixture',frames,clock_step=clock_step)
        if case=='cold-load':self.files['a:\\pal3save.dat']=save.read_bytes()
        else:self.files[(PREFIX+'AUTOTEST.P3T').lower()]=encode(CASES[case])
    def tap(self,x,y,down=True,native=False):
        self.touch_pos=(x,y) if native else (59+x*362//320,y*272//240)
        self.events.append((11 if down else 8,0))
    def event(self,code,key,*args):
        self.event_polls+=1
        frame=self.stats()[2]
        if frame!=self.last_frame:
            self.last_frame=frame;log=self.log()
            if frame in (5,25,55):self.capture('scene-'+str(frame))
            for marker,label in [('COMBAT=BEGIN','battle-start'),('COMBAT=DEFEAT','battle-defeat'),('COMBAT=VICTORY','battle-victory'),
                                 ('COMBAT_END_RESULT=0','battle-return'),('SCE_VM=ERROR','script-error')]:
                if marker in log and marker not in self.seen_markers:
                    self.seen_markers.add(marker);self.capture(label)
            if self.case=='m06-save':
                # M opens Status; Left wraps to the original System tab.
                # Enter enters its controls, then Save and its confirmation.
                # Every press has a release and quiet frames between edges.
                keys={60:(9,36),63:(10,36),70:(9,40),73:(10,40),
                      78:(9,25),81:(10,25),86:(9,25),89:(10,25),
                      96:(9,25),99:(10,25),110:(9,27),113:(10,27),
                      120:(9,25),123:(10,25),130:(9,25),133:(10,25)}
                if frame in keys:self.events.append(keys[frame])
                if frame==68:self.capture('keyboard-menu-open')
                elif frame==105:self.capture('after-save')
                elif frame==142:self.capture('after-load')
            elif self.case=='cold-load':
                # Original load page, selected slot and explicit confirmation.
                if frame==80:self.tap(300,28,native=True)
                elif frame==83:self.tap(300,28,False,native=True)
                elif frame in (100,120):self.events.append((9,25))
                elif frame in (103,123):self.events.append((10,25))
                elif frame==150:self.capture('cold-loaded-scene')
            victory_complete=self.case=='first-victory' and 'COMBAT=VICTORY' in log and 'SCE_COMBAT_RESUME_RESULT=0' in log
            if self.case=='field-encounter' and 'COMBAT=VICTORY' in log and 'COMBAT_END_RESULT=0' in log:
                if self.field_return_frame is None:self.field_return_frame=frame
                victory_complete=frame>=self.field_return_frame+30
            if (frame>=self.limit or victory_complete) and not self.stop_injected:
                self.capture('before-exit');self.events.append((9,41));self.stop_injected=True
        e=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,e[0]);self.word(key,e[1]);return 0

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--case',choices=CASES,required=True)
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--bda',type=Path,default=ROOT/'build/release/H1PAL3.bda')
    ap.add_argument('--frames',type=int);ap.add_argument('--seconds',type=int)
    ap.add_argument('--save',type=Path,default=ROOT/'build/mips-scenarios/m06-save/PAL3SAVE.DAT')
    ap.add_argument('--output-dir',type=Path)
    ap.add_argument('--clock-step-ms',type=int,choices=(1,5),default=5)
    args=ap.parse_args();out=args.output_dir or ROOT/'build/mips-scenarios'/args.case;out.mkdir(parents=True,exist_ok=True)
    data=args.bda.read_bytes();metadata=args.bda.with_suffix('.build.json').read_bytes()
    assert hashlib.sha256(data).hexdigest()==json.loads(metadata)['sha256']
    bda=out/'H1PAL3.bda';bda.write_bytes(data);bda.with_suffix('.build.json').write_bytes(metadata)
    frames=args.frames or (1700 if args.case=='first-battle' else 1200 if args.case=='field-encounter' else 500 if args.case=='first-victory' else 350 if args.case=='final-battle' else 160 if args.case=='m06-save' else 200 if args.case=='cold-load' else 100)
    m=ScenarioMachine(bda,args.resources,out,args.case,frames,args.save,args.clock_step_ms);failure=None;last_progress=-10.0
    seconds=args.seconds or (600 if args.case=='first-battle' else 240)
    try:
        while not m.finished and time.monotonic()-m.started<seconds:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=20_000_000,count=100_000_000)
            elapsed=time.monotonic()-m.started
            if m.finished or elapsed-last_progress>=10:
                last_progress=elapsed
                print(json.dumps({'case':args.case,'seconds':round(elapsed,1),'frames':m.stats()[2],
                                  'pc':hex(m.uc.reg_read(UC_MIPS_REG_PC))}),flush=True)
        assert m.finished,'bounded fixture did not return'
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0,m.uc.reg_read(UC_MIPS_REG_V0)
        assert m.uc.reg_read(UC_MIPS_REG_SP)==0x83aff000
        for index,register in enumerate(m.saved_regs):assert m.uc.reg_read(register)==0x12340000+index
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        log=m.log()
        if args.case=='cold-load':
            assert 'TITLE=BYPASS_AUTOTEST' not in log,'cold load must not inject AUTOTEST'
            assert 'TITLE=CHOICE=1' in log and 'TITLE_LOAD_RESULT=0' in log,'cold title load did not complete'
            assert 'LOAD_EXTENSION=1' in log and 'LOAD_SEQUENCE=1' in log,'save extension/sequence not restored'
        else:
            assert 'TITLE=BYPASS_AUTOTEST' in log,'fixture not consumed'
            assert 'AUTOTEST_SCENE_REQUEST_RESULT=0' in log,'scene switch not requested'
        assert 'SCE_VM=ERROR' not in log and 'SCE_ERROR_' not in log,'script error'
        if args.case=='m06-save':
            assert 'MENU=OPEN' in log,'M did not open the pause menu'
            assert 'MENU_SAVE_RESULT=0' in log and 'MENU_LOAD_RESULT=0' in log,'save/load menu did not complete'
            assert not ({36,27,25}&m.physical_keys),'menu key was not released'
            save_path=(PREFIX+'PAL3SAVE.DAT').lower()
            assert save_path in m.files,'save file not written in the game data directory'
            assert 'a:\\pal3save.dat' not in m.files,'new save leaked into the legacy root'
            (out/'PAL3SAVE.DAT').write_bytes(m.files[save_path])
        if args.case=='final-battle':
            assert 'COMBAT=BEGIN' in log and 'COMBAT=DEFEAT' in log,'battle did not execute to defeat'
            assert 'COMBAT_END_RESULT=0' in log and 'SCE_COMBAT_RESUME_RESULT=0' in log,'battle resources/VM did not return'
        if args.case=='first-battle':
            assert 'COMBAT=BEGIN' in log and ('COMBAT=VICTORY' in log or 'COMBAT=DEFEAT' in log),'original first-battle route did not resolve'
        if args.case=='first-victory':
            assert 'COMBAT=VICTORY' in log,'first battle did not finish with victory'
            assert 'COMBAT_EXPERIENCE=72' in log and 'COMBAT_MONEY=60' in log,'original encounter rewards did not match'
            assert 'COMBAT_END_RESULT=0' in log and 'SCE_COMBAT_RESUME_RESULT=0' in log,'victory did not return to story'
        if args.case=='field-encounter':
            assert 'ENCOUNTER_ROLE=13' in log,'ordinary monster contact did not start the encounter'
            assert 'COMBAT=VICTORY' in log and m.field_return_frame is not None,'ordinary battle did not return to exploration'
            assert 'COMBAT_END_RESULT=0' in log and 'PERF_COMBAT=0' in log,'ordinary battle cleanup failed'
            assert log.count('ENCOUNTER_ROLE=13')==1,'defeated field monster immediately retriggered'
        if args.case=='ending-return':
            assert 'APPLICATION_MENU=RETURN' in log and 'TITLE=OPEN' in log,'ending did not return to title'
            assert 'TITLE=CHOICE=4' in log,'returned title could not exit cleanly'
    except Exception as error:failure=str(error)
    m.capture('final')
    report={'ok':failure is None,'error':failure,'case':args.case,'fixture':CASES[args.case],
            'natural_playthrough':False,'hardware_verified':False,'sha256':m.meta['sha256'],
            'source_resources_modified':False,'combat_outcome':'victory' if 'COMBAT=VICTORY' in m.log() else 'defeat' if 'COMBAT=DEFEAT' in m.log() else None,
            'event_polls':m.event_polls,'modeled_clock_step_ms':m.clock_step,
            'menu_input':'keyboard' if args.case=='m06-save' else None,
            'seconds':round(time.monotonic()-m.started,2),'stats':m.stats(),'return_code':m.uc.reg_read(UC_MIPS_REG_V0),
            'leaked_handles':len(m.handles),'leaked_allocations':len(m.allocations),'missing_paths':m.missing,
            'snapshots':m.snapshots}
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (out/'game.log').write_text(m.log(),encoding='utf-8')
    print(json.dumps({k:report[k] for k in ('ok','error','case','seconds','stats')},ensure_ascii=False),flush=True)
    for _,_,stream in m.handles.values():stream.close()
    if failure:raise SystemExit(1)
if __name__=='__main__':main()
