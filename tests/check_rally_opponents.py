"""Check all 27 retail Simulation rally opponents against their recorded finish times."""
import argparse
import re
import subprocess
from pathlib import Path


FINISH_MS = {
    "DO2": (78913, 86306, 84739),
    "DO3": (91668, 93947, 100066),
    "DO7": (116712, 118789, 135821),
    "DOC": (110451, 110999, 142428),
    "DON": (80646, 89329, 87663),
    "DOT": (97325, 97755, 106888),
    "DRC": (142322, 136568, 138363),
    "DRN": (75974, 89389, 87477),
    "DRT": (92877, 110817, 108575),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("disc", type=Path)
    parser.add_argument("career", type=Path, help="Test save with a current car, preferably a slow one")
    args = parser.parse_args()
    failed = []
    for prefix, times in FINISH_MS.items():
        for index, expected in enumerate(times, 1):
            event = f"{prefix}000{index}"
            run = subprocess.run(
                [args.game.resolve(), args.disc, "--career", args.career, "--event", event,
                 "--force-entry", "--headless", "300", "--no-sound", "--no-music"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=90,
            )
            if run.returncode:
                raise SystemExit(f"{event}\n{run.stdout}")
            match = re.search(r"car 1 \S+  laps 1 .*?total (\d+):(\d+)\.(\d+)  finished", run.stdout)
            actual = None
            if match:
                minutes, seconds, ms = map(int, match.groups())
                actual = (minutes * 60 + seconds) * 1000 + ms
            if actual != expected:
                failed.append(f"{event} expected {expected} ms, got {actual} ms")
    if failed:
        raise SystemExit("\n".join(failed))
    print("All 27 rally opponents matched their recorded finish times.")


if __name__ == "__main__":
    main()
