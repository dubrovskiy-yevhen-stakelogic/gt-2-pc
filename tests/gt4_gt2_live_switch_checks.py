import argparse
import os,subprocess
from pathlib import Path
parser=argparse.ArgumentParser()
parser.add_argument('exe',type=Path)
parser.add_argument('disc',type=Path)
parser.add_argument('native_data',type=Path)
parser.add_argument('output',type=Path)
parser.add_argument('--car',default='z0909')
parser.add_argument('--track',default='seattle')
args=parser.parse_args()
out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
exe=args.exe.resolve()
if (out/'must-not-exist.gmr').exists():
    raise RuntimeError('Use a fresh output directory')
# The overlay consumes the same scripted field counter as the race.
script='100:f10,104:down,108:down,112:down,116:down,120:down,124:down,128:enter,132:down,136:down,142:enter,150:f10,250:f10,254:down,258:down,262:down,266:down,270:down,274:down,278:enter,282:down,286:down,292:enter,300:f10,350:f10,354:down,358:down,362:down,366:down,370:down,374:down,378:enter,382:down,386:down,392:enter,400:f10'
script+=',420:f10,424:down,428:down,432:down,436:down,440:down,444:down,448:enter,452:down,456:down,462:left,466:left,474:f10'
cmd=[str(exe),str(args.disc.resolve()),'--track',args.track,'--car',args.car,'--cars','6','--drive','--no-countdown','--camera','2','--no-sound','--no-music','--window','1280x720','--fast','--shot','550',str(out/'finish.png'),'--script',script,'--shot-at','140',str(out/'before.png'),'--shot-at','146',str(out/'gt2.png'),'--shot-at','296',str(out/'gt4.png'),'--replay-out',str(out/'must-not-exist.gmr')]
env=dict(os.environ,GT2_WINDOW='hidden',GT2_NO_FOCUS='1',GT2_EXPERIMENTAL_PHYSICS='hybrid',GT2_GT4_NATIVE_DATA=str(args.native_data.resolve()))
with (out/'run.log').open('w') as f:
 p=subprocess.run(cmd,env=env,stdout=f,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0,timeout=180)
print('exit',p.returncode)
log=(out/'run.log').read_text(errors='replace')
print('\n'.join(x for x in log.splitlines() if 'live switch' in x or 'overlay:' in x or 'error' in x.lower()))
assert p.returncode==0,log[-2000:]
assert log.count('live switch to GT2; player GT2')==2
assert 'live switch to GT4; player GT4' in log
assert 'live switch to Hybrid; player GT4' in log
assert not (out/'must-not-exist.gmr').exists()

print('Hybrid / GT2 / GT4 / Hybrid / GT2 switching and replay exclusion passed')
