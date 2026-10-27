"""Full game/normal renderer LOD fixture. Source assets remain read-only."""
import argparse,json,runpy,sys,os
from pathlib import Path
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
os.environ['PAL3_MXU_MODEL']='native'
import scenarios_mips as scenarios
ap=argparse.ArgumentParser(add_help=False)
ap.add_argument('--lod-bundle',type=Path,required=True)
args,remaining=ap.parse_known_args()
bundle=args.lod_bundle.resolve()
original=scenarios.ScenarioMachine.fopen
def fopen(self,path,mode,*rest):
    name=self.string(path);access=self.string(mode)
    if name.lower().endswith('\\pal3lod.pak') and 'r' in access and bundle.is_file():
        handle=self.next_handle;self.next_handle+=1
        self.handles[handle]=(name.lower(),access,bundle.open('rb'))
        self.opened_paths.append(name);return handle
    return original(self,path,mode,*rest)
scenarios.ScenarioMachine.fopen=fopen
sys.argv=[sys.argv[0],*remaining]
runpy.run_path(str(HERE/'perf_scene_mips.py'),run_name='__main__')
