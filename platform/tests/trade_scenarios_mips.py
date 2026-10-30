"""Run original story entry points in the complete ordinary game, offline."""
from pathlib import Path
import sys,re
HERE=Path(__file__).resolve().parent;ROOT=HERE.parents[1]
sys.path[:0]=[str(HERE),str(ROOT/'tools/legacy_assets')]
from pack_autotest import encode_autotest
import scenarios_mips as scenarios
import clock_game_mips as clock
CASES={
    'pawn':dict(scene='Q01',subscene='xn01a',procedure_id=1326,money=500000),
    'smelt':dict(scene='Q13',subscene='q13a',procedure_id=1409),
    'cloth':dict(scene='Q01',subscene='xn01a',procedure_id=1015,source_pc=250,source_once=1,item_id=6309,item_count=2),
    'emote':dict(scene='M06',subscene='1',procedure_id=1201,source_pc=736,source_once=1),
}
def main():
    scenarios.CASES.update(CASES);scenarios.encode=encode_autotest
    case=sys.argv[sys.argv.index('--case')+1] if '--case' in sys.argv else ''
    if case=='smelt':
        original=clock.ClockRegisterModel.map_draw
        def map_draw(self,*args):
            if 'SCE_SMELT=START' in self.log():self.trade_hidden_world_draws=getattr(self,'trade_hidden_world_draws',0)+1
            return original(self,*args)
        clock.ClockRegisterModel.map_draw=map_draw
    sys.argv.insert(1,'--scenario');clock.main()
    m=clock.ClockMachine.instance
    if '--case' in sys.argv:
        case=sys.argv[sys.argv.index('--case')+1]
        if case=='smelt':
            assert not getattr(m,'trade_hidden_world_draws',0),'opaque smelt panel drew hidden world'
            assert m.stats()[9]<18000000,'large field clip was loaded whole'
        if case=='cloth':
            log=m.log();assert 'AUDIO_SFX_ERROR=' not in log
            assert any(int(n)>0 for n in re.findall(r'(?:^|\n)AUDIO_BLOCKS=(\d+)',log)),log[-800:]
if __name__=='__main__':main()
