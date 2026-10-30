"""Run host regressions and bind their result to the exact production inputs."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def summarize_output(log, returncode, sources_unchanged):
    count=re.search(r'^Ran (\d+) tests?',log,re.MULTILINE)
    summary=re.search(r'^OK(?: \(skipped=(\d+)\))?$',log,re.MULTILINE)
    tests=int(count.group(1)) if count else 0
    skipped=int(summary.group(1) or 0) if summary else 0
    return dict(ok=returncode==0 and count is not None and summary is not None
                and skipped<=tests and sources_unchanged,
                tests=tests,skipped=skipped,returncode=returncode,
                sources_unchanged=sources_unchanged)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--bda',type=Path,required=True)
    ap.add_argument('--log',type=Path,default=ROOT/'build/combat-ui-ship-host.log')
    ap.add_argument('--report',type=Path,default=ROOT/'build/reports/host-combat-ui-ship.json')
    args=ap.parse_args();meta=json.loads(args.bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    inputs={**meta['sources'],**meta['headers']}
    assert all(sha(Path(name))==digest for name,digest in inputs.items())
    env=os.environ.copy();env['PATH']='C:\\msys64\\ucrt64\\bin;'+env.get('PATH','')
    args.log.parent.mkdir(parents=True,exist_ok=True)
    with args.log.open('w',encoding='utf-8') as out:
        done=subprocess.run([sys.executable,'-m','unittest','discover','-s','tests','-p','test_*.py','-v'],
                            cwd=ROOT,env=env,stdout=out,stderr=subprocess.STDOUT)
    log=args.log.read_text(encoding='utf-8')
    result=summarize_output(log,done.returncode,all(sha(Path(name))==digest for name,digest in inputs.items()))
    result.update(log_sha256=sha(args.log),bda_sha256=meta['sha256'])
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result),flush=True)
    if not result['ok']:raise SystemExit(1)


if __name__=='__main__':main()
