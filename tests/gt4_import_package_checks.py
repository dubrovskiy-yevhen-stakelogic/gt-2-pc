"""Exercise the release importer outside the source checkout."""
import ast
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
files = re.findall(r"^    '([^']+)'", (ROOT/'scripts/gt4-import-files.ps1').read_text(), re.M)
assert len(files) == len(set(files))
with tempfile.TemporaryDirectory(prefix='gt2-import-package-') as tmp:
    package = Path(tmp)
    for name in files:
        destination = package/name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT/name, destination)
    for path in (package/'scripts').glob('*.py'):
        tree = ast.parse(path.read_text(encoding='utf-8-sig'))
        for node in ast.walk(tree):
            modules = ([node.module] if isinstance(node, ast.ImportFrom) else
                       [a.name for a in node.names] if isinstance(node, ast.Import) else [])
            for module in modules:
                if module and (ROOT/'scripts'/f'{module}.py').is_file():
                    assert (package/'scripts'/f'{module}.py').is_file(), module
    subprocess.run([sys.executable, '-B', str(package/'scripts/prepare-gt4-release.py'), '--help'],
                   cwd=tmp, check=True, stdout=subprocess.DEVNULL)
    subprocess.run([sys.executable, '-B', '-c',
                   'from authored_cockpit_pack import assets; assert len(assets()) == 36'],
                   cwd=package/'scripts', check=True)
    sys.path.insert(0, str(package/'scripts'))
    prepare = runpy.run_path(str(package/'scripts/prepare-gt4-release.py'))
    extract = prepare['extract_gt4']
    folders = ['engine', 'normal0', 'normal1', 'normal2', 'normal3',
               'turbo0', 'turbo1', 'turbo2', 'turbo3']
    paths = [f'sound/{folder}/12345' for folder in folders]
    entries = [dict(path=path, kind=1) for path in paths + ['sound/normal4/12345']]
    extract.__globals__.update(inventory=lambda stream: dict(toc_fingerprint_sha256='test', entries=entries),
                              extract=lambda stream, entry: b'ENGN')
    iso = package/'test.iso'
    iso.touch()
    vol = package/'vol'
    extract(iso, vol, dict(discs=dict(test=dict(core=False, name='test', specdb='test', catalogueCars=0))))
    assert {p.relative_to(vol).as_posix() for p in vol.rglob('*') if p.is_file()} == set(paths)
    for name in ('gt4-maker-map.json', 'gt4-expansion-models.json', 'gt4-native-interiors.json'):
        assert (package/'db'/name).is_file()
    assert (package/'tools/gt4catalog/Program.cs').is_file()
    assert (package/'scripts/gt4_vif_positions.cs').is_file()
print('GT4 packaged importer checks passed')
