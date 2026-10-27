"""Portable host checks plus an explicitly synthetic complete-engine build."""
import argparse,hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def run(cmd,env=None):
    p=subprocess.run([str(v) for v in cmd],cwd=ROOT,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace')
    if p.returncode:raise RuntimeError(p.stdout+p.stderr)
    return p.stdout+p.stderr
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--cc',type=Path);ap.add_argument('--toolchain',type=Path);a=ap.parse_args()
    env=os.environ.copy()
    if a.cc:env['PATH']=str(a.cc.resolve().parent)+os.pathsep+env['PATH']
    if not shutil.which('gcc',path=env['PATH']):raise RuntimeError('Host GCC is required, not skipped in CI')
    result=run([sys.executable,'-m','unittest','discover','-s','tests','-p','test_save_*.py','-v'],env)
    cmd=[sys.executable,'tools/build.py','--ci-fixtures','--no-dist','--output-dir','build/ci-probe']
    if a.toolchain:cmd+=['--toolchain',a.toolchain.resolve()]
    run(cmd);run([sys.executable,'tools/audit_source.py'])
    b=ROOT/'build/ci-probe/H1PAL3.bda';m=json.loads(b.with_suffix('.build.json').read_text())
    assert m['asset_mode']=='synthetic-compile-only'
    report=dict(ok=True,host_save_tests=4,host_output=result,compile_probe_sha256=hashlib.sha256(b.read_bytes()).hexdigest(),
       compile_probe_only=True,hardware_test=False,retail_game_data_used=False,sdk_commit=m['sdk_commit'])
    (ROOT/'build/ci-verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k!='host_output'}))
if __name__=='__main__':main()
