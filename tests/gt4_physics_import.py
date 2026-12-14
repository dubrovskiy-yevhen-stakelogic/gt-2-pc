"""Check GT4 physics extraction and bundle validation against an owned US v1.01 ISO."""
import argparse
from pathlib import Path
import runpy
import sys
from tempfile import TemporaryDirectory

scripts = Path(__file__).resolve().parents[1]/'scripts'
sys.path.insert(0, str(scripts))
prepare = runpy.run_path(str(scripts/'prepare-gt4-release.py'))
bundle = runpy.run_path(str(scripts/'package-quest-gt4.py'))


def check(files, source, valid=True):
    try:
        bundle['validate_physics'](set(files), files.__getitem__, source)
    except ValueError:
        if valid:
            raise
    else:
        if not valid:
            raise AssertionError('Invalid physics bundle accepted')


def main(iso):
    profiles = prepare['read'](scripts/'gt4_profiles.json')
    with TemporaryDirectory() as temp:
        root = Path(temp)
        pack = root/'modelsets/gt4'
        vol = root/'vol'
        prepare['install_physics'](vol, pack, {'core': False})
        assert not pack.exists()
        check({}, {})
        source, disc = prepare['extract_gt4'](iso, vol, profiles, needed_codes=set())
        prepare['install_physics'](vol, pack, disc)
        files = {p.relative_to(root).as_posix(): p.read_bytes()
                 for p in (pack/'physics').rglob('*') if p.is_file()}
        assert len(files) == 48 and all(map(bundle['allowed'], files))
        check(files, source)
        check({}, source, False)
        check(files, dict(source, core=False), False)
        for path in files:
            check({k: v for k, v in files.items() if k != path}, source, False)
        for path in ('CORE.GT4', 'vol/specdb/GT4_US2560/ENGINE.dbt'):
            check({**files, bundle['PHYSICS']+path: b'bad'}, source, False)
        print('GT4 physics import checks passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('iso', type=Path)
    main(parser.parse_args().iso)
