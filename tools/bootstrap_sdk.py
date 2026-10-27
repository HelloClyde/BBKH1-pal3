"""Fetch the fixed SDK for a source ZIP without changing existing checkouts."""
import json,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def run(args):return subprocess.check_output(args,cwd=ROOT,text=True).strip()
def main():
    lock=json.loads((ROOT/'sdk.lock.json').read_text());sdk=ROOT/'sdk'
    if not (sdk/'.git').exists():
        if sdk.exists() and any(sdk.iterdir()):raise RuntimeError('Refusing to overwrite nonempty sdk/')
        subprocess.run(['git','clone','--no-checkout',lock['url'],str(sdk)],check=True)
        subprocess.run(['git','-C',str(sdk),'checkout','--detach',lock['commit']],check=True)
    if run(['git','-C',str(sdk),'rev-parse','HEAD'])!=lock['commit']:raise RuntimeError('Existing SDK is not the locked revision; no reset performed')
    if run(['git','-C',str(sdk),'status','--porcelain']):raise RuntimeError('SDK has local changes')
    print('SDK verified at '+lock['commit'])
if __name__=='__main__':main()
