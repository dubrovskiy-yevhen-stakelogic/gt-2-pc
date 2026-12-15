"""Exercise production physics routing with and without legacy replay output."""
import argparse
import os
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('exe', type=Path)
parser.add_argument('disc', type=Path)
parser.add_argument('native_data', type=Path, nargs='?', help='Omit to test an installed car pack')
parser.add_argument('output', type=Path)
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
telemetry = []
for mode, record in [('default', True), ('hybrid', False), ('hybrid', True), ('gt4', False), ('gt2', True)]:
    name = f'{mode}-record-{int(record)}'
    replay = args.output / f'{name}.gmr'
    if replay.exists():
        raise RuntimeError(f'Use a fresh output directory: {replay}')
    command = [str(args.exe.resolve()), str(args.disc.resolve()), '--track', 'seattle',
               '--car', 'z0909', '--cars', '16', '--drive', '--no-countdown',
               '--camera', '2', '--shot', '60', str((args.output / f'{name}.png').resolve()),
               '--no-sound', '--no-music', '--window', '1280x720', '--fast']
    if record:
        command += ['--replay-out', str(replay.resolve())]
    env = dict(os.environ, GT2_WINDOW='hidden', GT2_NO_FOCUS='1',
               GT2_EXPERIMENTAL_PHYSICS=mode)
    if args.native_data:
        env['GT2_GT4_NATIVE_DATA'] = str(args.native_data.resolve())
    else:
        for key in ('GT2_GT4_NATIVE_DATA', 'GT2_GT4_MODEL_SET', 'GT2_CAR_EXPANSION'):
            env.pop(key, None)
        assert (args.disc.parent/'modelsets/gt4/physics/COMPONENTS.json').is_file()
    if mode == 'default':
        env.pop('GT2_EXPERIMENTAL_PHYSICS')
    with (args.output / f'{name}.log').open('w') as log:
        subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=180,
                       creationflags=subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0)
    log = (args.output / f'{name}.log').read_text(errors='replace')
    if mode in ('hybrid', 'gt4'):
        assert 'physics: slot 0 (z0909): GT4' in log, 'Production player silently fell back to GT2'
        assert not replay.exists(), 'Native physics exported a legacy GT2 replay'
        steps = [line for line in log.splitlines() if line.startswith('step ')]
        assert len(steps) >= 4, 'Missing player telemetry'
        if mode == 'hybrid':
            telemetry.append(steps)
    else:
        assert 'physics: slot ' not in log, 'Unexpected GT4 dynamics in GT2 mode'
        assert replay.is_file() and replay.stat().st_size > 0, 'GT2 recording regressed'
    print(name, 'passed', flush=True)
assert telemetry[0] == telemetry[1], 'Replay-output request changed Hybrid player motion'
print('Hybrid routing and motion survive Arcade-style replay recording request')

assert (args.output / 'default-record-1.gmr').read_bytes() == (args.output / 'gt2-record-1.gmr').read_bytes(), 'Default race differs from GT2'
