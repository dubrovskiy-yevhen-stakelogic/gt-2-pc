"""Run with gt2game, a GT2 Arcade disc and an exported GT4 physics directory."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def check(args, track, count, seconds):
    env = dict(os.environ, GT2_WINDOW="hidden", GT2_NO_FOCUS="1", GT2_COURSE_TRACE_ALL="1",
               GT2_EXPERIMENTAL_PHYSICS="gt4", GT2_GT4_NATIVE_DATA=str(args.data.resolve()))
    with tempfile.TemporaryDirectory() as tmp:
        result = subprocess.run([
            args.game, args.disc, "--race", "--track", track, "--headless", str(seconds),
            "--cars", str(count), "--car", "ldvan", "--ai-player", "--no-countdown",
            "--no-sound", "--no-music", "--settings", Path(tmp)/"settings.txt", "--card", Path(tmp)/"test.mcd"
        ], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", env=env,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=600)
    if result.returncode or "AI driver: GT4" not in result.stdout:
        raise RuntimeError(f"{track}: GT4 driver unavailable\n{result.stdout[-1200:]}")
    rows = [[] for _ in range(count)]
    for car, brake, distance, place in re.findall(
            r"trace car (\d+) .*?brake\s+(\d+).*?dist\s+([-\d.]+) m\s+P(\d+)", result.stdout):
        rows[int(car)].append((float(distance), int(brake), int(place)))
    completed = {int(car) for car in re.findall(r"P\d+ car (\d+) .*? laps [1-9]", result.stdout)}
    for slot, samples in enumerate(rows):
        if len(samples) < seconds - 1 or slot not in completed:
            raise RuntimeError(f"{track} slot {slot}: incomplete lap or trace\n{result.stdout[-1300:]}")
        if track == "speedreverse":
            if not any(a[0] - b[0] > 2000 for a,b in zip(samples[10:], samples[11:])):
                raise RuntimeError(f"{track} slot {slot}: no finish line crossing on the oval")
        elif not any(s[1] for s in samples):
            raise RuntimeError(f"{track} slot {slot}: no braking recorded")
    changed = sum(len({s[2] for s in samples[10:]}) > 1 for samples in rows)
    if count > 2 and not changed:
        raise RuntimeError(f"{track}: no changes in running order")
    print(track, count, "cars completed a lap", len(completed), "changed position", changed, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "disc", "data"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    check(args, "seattle", 16, 170)
    check(args, "tahiti_d_new", 2, 180)
    check(args, "tahiti_d_new_rev", 2, 200)
    check(args, "lagunareverse", 2, 170)
    check(args, "speedreverse", 2, 80)
