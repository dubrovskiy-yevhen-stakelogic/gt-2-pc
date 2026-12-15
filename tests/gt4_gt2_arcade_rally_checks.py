"""Enter Arcade Rally through the production menus and leave through results."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

parser=argparse.ArgumentParser()
for name in ('exe','disc','native_data','saves','output'):
    parser.add_argument(name,type=Path)
a=parser.parse_args()
out=a.output.resolve()
out.mkdir(parents=True,exist_ok=False)
shutil.copytree(a.saves,out/'saves',ignore=shutil.ignore_patterns('.transfer.lock'))
script='10:enter,80:enter,150:enter,210:down,220:enter,290:enter,360:enter,430:enter,500:enter,570:enter,640:enter,650:up:130,820:esc,830:down,840:enter,920:enter,980:up,1000:enter'
cmd=[str(a.exe.resolve()),str(a.disc.resolve()),'--settings',str(out/'saves/arcade/settings.txt'),'--card',str(out/'saves/arcade/card1.mcd'),'--no-sound','--no-music','--no-movies','--window','1280x720','--fast','--script',script,'--shot-at','790',str(out/'race.png'),'--shot-at','970',str(out/'results-menu.png'),'--arcade-frames','1120','--arcade-setup-out',str(out/'race.setup')]
env=dict(os.environ,GT2_WINDOW='hidden',GT2_NO_FOCUS='1',GT2_EXPERIMENTAL_PHYSICS='hybrid',GT2_GT4_NATIVE_DATA=str(a.native_data.resolve()))
with (out/'run.log').open('w') as log:
    result=subprocess.run(cmd,env=env,stdout=log,stderr=subprocess.STDOUT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0),timeout=180)
log=(out/'run.log').read_text(errors='replace')
assert result.returncode==0,log[-3000:]
for marker in ('capture race: mode 6','arcade Rally: Tahiti Dirt','physics: slot 0 (t2cxr): GT4 / corolla_wrc_98','arcade Rally ended','SESSION RESULTS','TIME TRIAL'):
    assert marker in log,marker
assert 'arcade Rally: the replay' not in log
assert (out/'race.png').is_file() and (out/'results-menu.png').is_file()
print('PASS: Arcade Rally / Corolla entered, driven and exited through results; invalid legacy replay skipped.')
