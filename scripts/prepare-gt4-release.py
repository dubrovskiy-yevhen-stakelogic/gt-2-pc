"""Build the complete GT4 expansion from owned GT4 and GT2 disc images.

Build the bundled native tools first. Model conversion uses the pinned .NET
model-tool source; --offline requires an already built tool. The output is a new
directory, and no installed game, disc image or save is modified.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor
import time
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

from authored_cockpit_pack import attach as attach_cockpits
from gt4_iso import inventory, read_at
from gt4_mesh import convert
from gt4_sources import for_toc, names as disc_names
from import_gt4_models import extract, build_tool, TOOL_COMMIT

ROOT = Path(__file__).resolve().parents[1]


def read(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def relocate_evidence(output, previous):
    """Keep the retained raw-input provenance usable after publishing a run."""
    prefixes = (str(previous), previous.as_posix())
    def relocated(value):
        if isinstance(value, dict):
            return {k: relocated(v) for k, v in value.items()}
        if isinstance(value, list):
            return [relocated(v) for v in value]
        if isinstance(value, str):
            for prefix in prefixes:
                if value == prefix or value.startswith((prefix+'/', prefix+'\\')):
                    return str(output)+value[len(prefix):]
        return value
    for relative in ('alignment.json', 'alignment/report.json', 'paints/report.json',
                     'native/report.json', 'modelsets/gt4/provenance.json'):
        path = output/relative
        write(path, relocated(read(path)))


def finalize_evidence(output, previous):
    relocate_evidence(output, previous)
    # Wheel audit hashes bind the alignment JSON, including its source paths.
    # Re-run its generator after relocation rather than editing those hashes.
    wheels = ['--specdb',output/'specdb-json','--alignment',output/'native/report.json',
              '--output',output/'native/native-v16/wheels.json']
    if (output/'showroom.json').is_file():
        wheels += ['--showroom',output/'showroom.json']
    script('build_gt4_wheels.py', wheels, output/'logs/wheels-published.log')
    shutil.copyfile(output/'native/native-v16/wheels.json',output/'modelsets/gt4/native-v16/wheels.json')


def command(args, log, *, capture=False, quiet=False):
    log.parent.mkdir(parents=True, exist_ok=True)
    start = time.monotonic()
    if not quiet:
        print('Running:', ' '.join(map(str, args[:3])), flush=True)
    with log.open('w', encoding='utf-8') as output:
        result = subprocess.run(list(map(str, args)), cwd=ROOT, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
        output.write(result.stdout)
    if not quiet:
        print(f'{log.stem}: {time.monotonic()-start:.1f}s', flush=True)
    if result.returncode:
        raise RuntimeError(f'Command failed ({result.returncode}); see {log}')
    return result.stdout if capture else None


def script(name, args, log):
    return command([sys.executable, ROOT/'scripts'/name, *args], log)


def native_tool(build, name):
    for parent in [build, build/'Release']:
        candidate = parent/(name + ('.exe' if os.name == 'nt' else ''))
        if candidate.is_file():
            return candidate
    raise ValueError(f'Missing {name}; build the gt4-import-tools CMake target in {build}')


def model_command(tool):
    return ['dotnet', tool] if tool.suffix.lower() == '.dll' else [tool]


def export_music(read_bgm, output):
    # MADS v2 group 2 is the racing playlist. Other groups include short event cues.
    table = read_bgm('ads.inf')
    if len(table) < 44 or table[:4] != b'MADS' or struct.unpack_from('<I', table, 4)[0] != 2:
        raise ValueError('Invalid GT4 music catalogue')
    offset, count = struct.unpack_from('<II', table, 0x14 + 2 * 8)
    if count != 65 or offset + count * 24 > len(table):
        raise ValueError('Unexpected GT4 USA racing playlist')
    output.mkdir(parents=True)
    for i in range(count):
        start = struct.unpack_from('<I', table, offset + i * 24 + 4)[0]
        end = table.find(bytes(1), start)
        if not start or end <= start:
            raise ValueError('Invalid GT4 song reference')
        name = table[start:end].decode('ascii').lower()
        if not name.endswith('.ads') or '/' in name or chr(92) in name or ':' in name:
            raise ValueError('Invalid GT4 song filename')
        data = read_bgm(name)
        if len(data) < 40:
            raise ValueError('Truncated GT4 song '+name)
        magic, size, fmt, rate, channels, block, body, length = struct.unpack_from('<4s5I8x4sI', data)
        if ((magic, size, fmt, channels, block, body) != (b'SShd', 24, 16, 2, 1024, b'SSbd')
                or rate not in (44100, 48000) or length != len(data)-40 or not length or length % 2048):
            raise ValueError('Invalid GT4 music stream '+name)
        (output/f'{i}.ads').write_bytes(data)
    print(f'GT4 music: {count} racing tracks', flush=True)


EXHAUST_FOLDERS = tuple(f'{kind}{i}' for kind in ('normal', 'turbo') for i in range(4))
SOUND_PREFIXES = tuple(f'sound/{folder}/' for folder in ('engine', *EXHAUST_FOLDERS))


def extract_gt4(iso, vol, profiles, needed_codes=None, music=None):
    with iso.open('rb') as stream:
        index = inventory(stream)
        disc = for_toc(profiles, index['toc_fingerprint_sha256'])
        if disc is None:
            raise ValueError('Unsupported GT4 source disc. Expected ' + disc_names(profiles))
        if disc.get('core', True):
            from gt4_core import unpack, build_elf, KNOWN_CORE_SHA1
            core_entry = next(e for e in index['iso_root'] if e['name'] == 'CORE.GT4')
            core = read_at(stream, core_entry['lba']*2048, core_entry['size'])
            if hashlib.sha1(core).hexdigest() != KNOWN_CORE_SHA1:
                raise ValueError('Unverified GT4 CORE image')
            decoded = unpack(core)
            vol.mkdir(parents=True, exist_ok=True)
            (vol/'CORE.GT4').write_bytes(core)
            (vol/'CORE.elf').write_bytes(build_elf(decoded['entry'], decoded['segments']))
        else:
            vol.mkdir(parents=True, exist_ok=True)
        entries = {e['path']: e for e in index['entries'] if e['kind']}
        specdb = f"specdb/{disc['specdb']}/"
        if music is not None and disc.get('core', True):
            bgm = {path.lower(): entry for path, entry in entries.items() if path.lower().startswith('bgm/us/')}
            export_music(lambda name: extract(stream, bgm['bgm/us/'+name]), music)
        prefixes = ('car/lod/', 'car/open/', 'car/menu/', specdb, *SOUND_PREFIXES)
        for path, entry in entries.items():
            if not path.startswith(prefixes):
                continue
            if needed_codes is not None and path.startswith('car/') and Path(path).name.removesuffix('.pat') not in needed_codes:
                continue
            target = (vol/path).resolve()
            if not target.is_relative_to(vol.resolve()):
                raise ValueError('Unsafe source archive path')
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(extract(stream, entry))
    source = dict(iso=iso.name, isoBytes=iso.stat().st_size, tocSha256=index['toc_fingerprint_sha256'],
                  name=disc['name'], catalogueCars=disc['catalogueCars'],
                  core=disc.get('core', True), physics=disc.get('core', True))
    return source, disc


def export_engine_audio(vol, tables, pack, manifest, added):
    def rows(table):
        return {r['id']: bytes.fromhex(r['hex']) for r in read(tables/(table+'.json'))['rows']}

    def key(row, slot):
        return int.from_bytes(row[8*slot:8*slot+4], 'little', signed=True)

    generic, parts, engines, turbines, mufflers = map(
        rows, ('GENERIC_CAR', 'DEFAULT_PARTS', 'ENGINE', 'TURBINEKIT', 'MUFFLER'))
    by_code, by_id = {}, {}
    output = pack/'audio'
    copied = set()
    for car in added:
        # DEFAULT_PARTS stores (row, table) pairs in table order starting at BRAKE.
        defaults = parts[key(generic[car['specId']], 0)]
        engine = engines[key(defaults, 11)]
        turbine = turbines.get(key(defaults, 13))
        muffler = mufflers.get(key(defaults, 19))
        number = int.from_bytes(engine[24:26], 'little')
        variant = (4 if turbine and turbine[9] else 0) + (muffler[6] if muffler else 0)
        if variant >= len(EXHAUST_FOLDERS):
            raise ValueError(f"Invalid GT4 exhaust variant {variant} for {car['code']}")
        exhaust = EXHAUST_FOLDERS[variant]
        paths = [Path(folder)/f'{number:05}' for folder in ('engine', exhaust)]
        for path in paths:
            if path in copied:
                continue
            bank = vol/'sound'/path
            if not bank.is_file():
                raise ValueError(f"Missing GT4 sound bank {path} for {car['code']}")
            data = bank.read_bytes()
            if data[:4] != b'ENGN' or len(data) > 262144:
                raise ValueError('Invalid GT4 sound bank '+str(path))
            (output/path).parent.mkdir(parents=True, exist_ok=True)
            (output/path).write_bytes(data)
            copied.add(path)
        by_id[car['id']] = by_code[car['code']] = dict(number=number, variant=variant)
    if len(by_id) != len(added):
        raise ValueError('Incomplete GT4 USA engine sound catalogue')
    for ident, entry in manifest['cars'].items():
        code = entry.get('gt4Model')
        if ident not in by_id and code in by_code:
            by_id[ident] = by_code[code]
    write(output/'index.json', by_id)
    print(f'GT4 audio: {len(by_id)} car mappings, {len(copied)} banks', flush=True)


def install_physics(vol, pack, disc):
    if not disc.get('core', True):
        print('Spec II cars will use GT2 physics. Experimental physics requires GT4 US v1.01.')
        return
    tables = """
        GENERIC_CAR BRAKE BRAKECONTROLLER SUSPENSION ASCC TCSC CHASSIS RACINGMODIFY LIGHTWEIGHT
        STEER DRIVETRAIN GEAR ENGINE NATUNE TURBINEKIT PORTPOLISH ENGINEBALANCE DISPLACEMENT
        COMPUTER INTERCOOLER MUFFLER CLUTCH FLYWHEEL PROPELLERSHAFT LSD FRONTTIRE REARTIRE NOS
        SUPERCHARGER WHEEL WING TIRESIZE TIRECOMPOUND TIREFORCEVOL COURSE RACE DEFAULT_PARTS
        DEFAULT_PARAM ENEMY_CARS CAR_NAME_american COURSE_NAME_american CAR_VARIATION_american
        VARIATIONamerican
    """.split()
    root = pack/'physics'
    source = vol/'specdb'/disc['specdb']
    target = root/'vol/specdb'/disc['specdb']
    target.mkdir(parents=True)
    for name in [t+'.dbt' for t in tables] + ['GENERIC_CAR.idi', 'FRONTTIRE.idi', 'REARTIRE.idi']:
        shutil.copyfile(source/name, target/name)
    shutil.copyfile(vol/'CORE.GT4', root/'CORE.GT4')
    write(root/'COMPONENTS.json', dict(format='gt4-native-source-data', version=3, components=['physics']))


def convert_group(group):
    # Profiles that share a CAR4 source also share its writable OBJ dump.
    results = []
    for parent, job, vol, tool, pack in group:
        profile, code = job['profile'], job['code']
        raw = vol/'car'/job['directory']/code
        if not raw.is_file():
            raise ValueError('Missing CAR4 source: '+str(raw))
        dump = raw.with_name(code+'_dump')
        if not (dump/'texture_addressing.json').is_file():
            command([*model_command(tool), 'dump', '-i', raw], pack.parent/'logs'/f'obj-{parent}.log', quiet=True)
        if not (dump/'texture_addressing.json').is_file():
            raise ValueError('Model tool lacks TEX0/CLAMP metadata; rebuild the pinned adapter')
        stats = {}
        for part, file, seated in [('exterior', 'body.gltf', False), ('cockpit', 'cockpit.gltf', True)]:
            include = (profile.get('cockpitIncludeShapes', profile.get('includeShapes', []) if profile.get('nativeInterior') else [])
                       if seated else profile.get('includeShapes', []))
            stats[part] = convert(dump, pack/parent/file, cockpit=seated, include_shapes=include,
                cockpit_skip_textures=[f'0.{i}.png' for i in profile.get('cockpitSkipTextures', [])],
                opaque_textures=[f'0.{i}.png' for i in profile.get('opaqueTextures', [])],
                mirror_textures=[f'0.{i}.png' for i in profile.get('mirrorTextures', [])])
        if 3*sum(s['triangles'] for s in stats.values()) > 65536:
            raise ValueError('Model exceeds runtime vertex budget: '+parent)
        write(pack/parent/'conversion.json', stats)
        results.append(dict(mesh=parent+'/body.gltf', dump=str(dump), sourceSha256=sha(raw)))
    return results


def build_models(pack, vol, profiles, added, policies, tool, selected=None, source=None, workers=1):
    """Reproduce replacement profiles, then add each named GT4 catalogue record."""
    rows = profiles['cars']
    manifest = dict(format='gt2-model-set', version=1, id='gt4',
                    source=dict(source or {}, replacementCars=len(rows), catalogueCars=len(added)), cars={})
    jobs = {}
    by_code = {}
    for car, profile in rows.items():
        entry = dict(name=profile['name'], gt4Model=profile['code'], mesh=car+'/body.gltf',
                     cockpitMesh=car+'/cockpit.gltf', nativeInterior=profile.get('nativeInterior', False))
        for field in ('referenceName', 'matchType', 'matchNote', 'eye', 'mirror', 'speedometer'):
            if field in profile:
                entry[field] = profile[field]
        manifest['cars'][car] = entry
        jobs[car] = dict(profile=profile, directory=profile['directory'], code=profile['code'])
        by_code[profile['code']] = entry
    new_codes = {}
    for car in added:
        car_id, code = car['id'], car['code']
        policy = policies.get(car_id, {})
        if code in by_code and not policy.get('directory'):
            entry = dict(by_code[code])
        elif code in new_codes and not policy.get('directory'):
            entry = dict(new_codes[code])
        else:
            parent = policy.get('parent', car_id)
            entry = dict(gt4Model=code, mesh=parent+'/body.gltf', cockpitMesh=parent+'/cockpit.gltf', nativeInterior=False)
            jobs[parent] = dict(profile={}, directory=policy.get('directory', 'lod'), code=code)
            new_codes[code] = entry
        entry.update(name=car['name'], required=True)
        entry.update({k: v for k, v in policy.items() if k not in ('directory', 'parent')})
        manifest['cars'][car_id] = entry
    if len(manifest['cars']) != len(rows) + len(added):
        raise ValueError(f"Expected {len(rows)} replacement mappings and {len(added)} added cars")
    if selected:
        unknown = set(selected)-set(manifest['cars'])
        if unknown:
            raise ValueError('Unknown model IDs: '+', '.join(sorted(unknown)))
        manifest['cars'] = {k: v for k, v in manifest['cars'].items() if k in selected}
    active = {Path(e['mesh']).parent.as_posix() for e in manifest['cars'].values()}
    groups = {}
    for parent in sorted(active):
        job = jobs[parent]
        key = vol/'car'/job['directory']/job['code']
        groups.setdefault(key, []).append((parent, job, vol, tool, pack))
    provenance = []
    count = min(workers, max(1,len(groups)))
    print(f'Converting {len(active)} models from {len(groups)} sources with {count} workers', flush=True)
    with ProcessPoolExecutor(max_workers=count) as pool:
        for batch in pool.map(convert_group, groups.values()):
            provenance.extend(batch)
            print(f'Converted {len(provenance)}/{len(active)}: {batch[-1]["mesh"]}', flush=True)
    provenance.sort(key=lambda row: row['mesh'])
    reviewed = read(ROOT/'db/gt4-native-interiors.json')['cars'] if manifest['source'].get('core', True) else {}
    manifest['source']['authoredInteriorMappings'] = sum(
        bool(entry.get('nativeInterior')) or entry.get('gt4Model') in reviewed
        for entry in manifest['cars'].values())
    write(pack/'manifest.json', manifest)
    write(pack/'provenance.json', dict(format='gt4-source-conversion', models=provenance,
                                     profilesSha256=sha(ROOT/'scripts/gt4_profiles.json')))
    return manifest


def extract_gt2(tool, disc, directory, catalog, logs):
    catalog.mkdir(parents=True)
    command([tool, 'export-cars', disc, catalog, '--no-mesh'], logs/'gt2-catalog.log')
    listing = command([tool, 'ls', disc], logs/'gt2-volume.log', capture=True)
    paths = [row.split(None, 1)[1].strip() for row in listing.splitlines() if len(row.split(None, 1)) == 2]
    # Original GT2 names can contain legacy single-byte punctuation. Only the
    # ASCII car ID is needed here; the expansion builder applies the same decode.
    donors = [json.loads(p.read_text(encoding='utf-8-sig', errors='replace'))['carId'] for p in catalog.glob('*.json')]
    wanted = {f'carobj/{car}.{ext}' for car in donors for ext in ('cdo', 'cdp')}
    chosen = []
    for path in paths:
        plain = path.removesuffix('.gz')
        if (plain in wanted or path.startswith('.carinfo') or path in ('.carcolor', '.cclatain') or
            plain in [f'carparam/{locale}_{kind}.dat' for locale in ('usa','eng') for kind in ('unistrdb','gtmode_data')]):
            chosen.append(path)
    members = logs/'gt2-extract-list.txt'
    members.write_text(''.join(path+'\n' for path in chosen), encoding='utf-8')
    usage = subprocess.run([str(tool)], capture_output=True)
    if b'extract-list' in usage.stdout + usage.stderr:
        command([tool, 'extract-list', disc, members, directory], logs/'gt2-extract-batch.log')
        return
    print('Legacy gt2tool: extracting individual files', flush=True)
    for number, path in enumerate(chosen):
        output = directory/path
        output.parent.mkdir(parents=True, exist_ok=True)
        command([tool, 'extract', disc, path, output], logs/f'gt2-extract-{number}.log', quiet=True)


def publish(stage, output, ready):
    # A scanner or open handle can prevent Windows from renaming a complete tree.
    for delay in (0, .25, .5, 1, 2, 4):
        if delay:
            time.sleep(delay)
        try:
            stage.rename(output)
        except PermissionError:
            if output.exists() or not stage.is_dir():
                raise
            print('Directory still locked:', stage, flush=True)
        else:
            finalize_evidence(output, stage)
            break
    else:
        if os.name != 'nt':
            raise PermissionError(f'Cannot publish {stage}')
        output = stage
        print('Packaging directly from the validated staging directory.', flush=True)
    write(output/'READY.json', ready)
    print('GT4 expansion prepared:', output, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, required=True)
    parser.add_argument('--with-tracks', action='store_true')
    parser.add_argument('--simulation', type=Path, required=True, help='Owned GT2 USA Simulation disc or prepared directory')
    parser.add_argument('--arcade', type=Path, help='Optional owned GT2 USA Arcade disc or prepared directory')
    parser.add_argument('--output', type=Path, required=True, help='New directory under this checkout work/')
    parser.add_argument('--build', '--tools', type=Path, default=ROOT/'build')
    parser.add_argument('--model-tool', type=Path, help='Source-built pinned GTPS2ModelTool DLL or executable')
    parser.add_argument('--tool-cache', type=Path, default=ROOT/'work/gt4-tools')
    parser.add_argument('--catalog-tool', type=Path, help='Source-built gt4catalog.dll; otherwise build the bundled project')
    parser.add_argument('--pdtools-root', type=Path, help='Pinned PDTools source checkout when building gt4catalog')
    parser.add_argument('--offline', action='store_true', help='Require prebuilt model and catalogue tools; never fetch sources')
    parser.add_argument('--models', nargs='+', help='Diagnostic subset only; does not create activation-ready overlays')
    parser.add_argument('--workers', type=int, default=4)
    args = parser.parse_args()
    for field in ('iso','simulation','arcade','output','build','model_tool','tool_cache','catalog_tool','pdtools_root'):
        value = getattr(args, field)
        if value is not None:
            setattr(args, field, value.resolve())
    if args.output.exists() or args.output.with_name(args.output.name+'.preparing').exists():
        parser.error('Output or its .preparing directory already exists; choose a new directory')
    if not args.output.is_relative_to((ROOT/'work').resolve()):
        parser.error('Generated owned data must be written under this checkout work/')
    if args.workers < 1 or args.workers > 16:
        parser.error('Workers must be between 1 and 16')
    names = ('gt2tool','gt4assettool','gt4nativemetadata','gt4materialmetadata','gt4specdbexport','gt4showroomexport')
    tools = {name: native_tool(args.build, name) for name in names}
    model_tool = args.model_tool
    if model_tool is None:
        if args.offline:
            model_tool = args.tool_cache/'bin/GTPS2ModelTool.dll'
        else:
            model_tool = build_tool(args.tool_cache)
    if not model_tool.is_file():
        parser.error('Source-built model tool not found; pass --model-tool')
    if args.offline and (args.catalog_tool is None or not args.catalog_tool.is_file()):
        parser.error('--offline requires --catalog-tool pointing to a prebuilt gt4catalog.dll')
    stage = args.output.with_name(args.output.name+'.preparing')
    stage.mkdir(parents=True)
    # Prepared discs can already have an expansion. Export only their original
    # tables, so a second preparation never appends the expansion to itself.
    os.environ['GT2_CAR_EXPANSION'] = str(stage/'disabled-expansion')
    logs = stage/'logs'
    catalog_tool = args.catalog_tool
    if catalog_tool is None:
        pdtools = args.pdtools_root
        if pdtools is None:
            candidates = list((args.tool_cache/('GTPS2ModelTool-'+TOOL_COMMIT)).glob('*/PDTools'))
            if len(candidates) == 1:
                pdtools = candidates[0]
        if pdtools is None or not (pdtools/'PDTools.SpecDB/PDTools.SpecDB.csproj').is_file():
            raise ValueError('Pass --pdtools-root with the pinned PDTools source tree')
        target = stage/'tools/catalog'
        command(['dotnet','build',ROOT/'tools/gt4catalog/gt4catalog.csproj','-c','Release','-o',target,
                 '-p:PDToolsRoot='+str(pdtools),'-p:NuGetAudit=false'], logs/'build-catalog.log')
        catalog_tool = target/'gt4catalog.dll'
    profiles = read(ROOT/'scripts/gt4_profiles.json')
    start = time.monotonic()
    source, source_disc = extract_gt4(args.iso, stage/'vol', profiles,
                                      music=None if args.models else stage/'music')
    print(f'GT4 disc extraction: {time.monotonic()-start:.1f}s', flush=True)
    specdb = stage/'vol/specdb'/source_disc['specdb']
    command([*model_command(catalog_tool),specdb,stage/'catalog.json','american','--physics'], logs/'catalog.log')
    added_catalog = read(stage/'catalog.json')
    if len(added_catalog) != source_disc['catalogueCars']:
        raise ValueError(f"Expected {source_disc['catalogueCars']} named GT4 catalogue records")
    for mode, disc in [('simulation',args.simulation),('arcade',args.arcade)]:
        if disc is None:
            continue
        extract_gt2(tools['gt2tool'],disc,stage/'gt2-assets'/mode,stage/'gt2-catalog'/mode,logs/mode)
        script('build_gt4_expansion.py', ['--assets',stage/'gt2-assets'/mode,'--catalog',stage/'catalog.json',
            '--physics',stage/'catalog.physics.json','--gt2-catalog',stage/'gt2-catalog'/mode,
            '--maker-names',ROOT/'db/gt4-maker-map.json','--output',stage/'expansions'/mode],logs/f'expansion-{mode}.log')
    added = read(stage/'expansions/simulation/assets/carparam/gt4_expansion.json')['cars']
    pack = stage/'modelsets/gt4'
    start = time.monotonic()
    manifest = build_models(pack,stage/'vol',profiles,added,read(ROOT/'db/gt4-expansion-models.json')['cars'],
                            model_tool,args.models,source,args.workers)
    print(f'Model conversion: {time.monotonic()-start:.1f}s', flush=True)
    script('build_gt4_materials.py',['--pack',pack,'--output',stage/'alignment','--tool',tools['gt4materialmetadata'],
                                  '--workers',args.workers],logs/'alignment.log')
    alignment = read(stage/'alignment/report.json')
    for row in alignment:
        row['source'] = row['native']
        row['rawSha256'] = sha(Path(row['source']))
    write(stage/'alignment.json',alignment)
    script('build_gt4_paints.py',['--pack',pack,'--output',stage/'paints','--vol',stage/'vol',
                                '--tool',tools['gt4assettool'],'--workers',args.workers],logs/'paints.log')
    native_args=['--pack',pack,'--paints',stage/'paints','--output',stage/'native',
        '--tool',tools['gt4nativemetadata'],'--alignment',stage/'alignment.json','--vol',stage/'vol',
        '--workers',args.workers]
    catalogs=[stage/'gt2-catalog'/mode for mode in ('simulation','arcade') if (stage/'gt2-catalog'/mode).is_dir()]
    if catalogs:native_args+=['--gt2-catalog',*catalogs]
    if not source_disc.get('core', True):
        native_args.append('--skip-reviewed-cabins')
    script('build_gt4_native.py',native_args,logs/'native.log')
    command([tools['gt4specdbexport'],specdb,stage/'specdb-json'],logs/'specdb-json.log')
    if source_disc.get('core', True):
        if not args.models:
            (stage/'music').rename(pack/'music')
        export_engine_audio(stage/'vol', stage/'specdb-json', pack, manifest, added)
    wheels = ['--specdb',stage/'specdb-json','--alignment',stage/'native/report.json',
              '--output',stage/'native/native-v16/wheels.json']
    if source_disc.get('core', True):
        script('build_gt4_showroom.py',['--tool',tools['gt4showroomexport'],'--core',stage/'vol/CORE.elf',
            '--specdb',specdb,'--specdb-json',stage/'specdb-json','--alignment',stage/'native/report.json',
            '--output',stage/'showroom.json'],logs/'showroom.log')
        wheels += ['--showroom',stage/'showroom.json']
    script('build_gt4_wheels.py',wheels,logs/'wheels.log')
    shutil.copytree(stage/'native/native-v16',pack/'native-v16')
    attach_cockpits(pack)
    install_physics(stage/'vol', pack, source_disc)
    if args.with_tracks and not args.models and source_disc.get('core', True):
        print('Exporting GT4 circuits and AI...', flush=True)
        native = stage/'course-data'
        script('import_gt4_tracks.py', ['--iso', args.iso, '--all', '--output', pack/'gt4-tracks',
               '--native-output', native, '--workers', min(args.workers, 8)], logs/'tracks.log')
        for folder in ('surfaces', 'environments', 'vol/crs'):
            (native/folder).rename(pack/'physics'/folder)
        write(pack/'physics/COMPONENTS.json', dict(format='gt4-native-source-data', version=3, components=['physics','ai']))
    interiors = read(pack/'native-v16/interiors.json')['cars']
    authored = sum(bool({**entry,**interiors.get(car,{})}.get('nativeInterior')) for car,entry in manifest['cars'].items())
    if (not args.models and (len(manifest['cars']) != len(profiles['cars']) + len(added) or
                             authored != manifest['source']['authoredInteriorMappings'])):
        raise ValueError('Final GT4 model/interior catalogue count differs')
    # A diagnostic subset must never activate a catalogue whose required meshes
    # are absent. Keep its data for inspection, but remove activation markers.
    if args.models:
        for marker in (stage/'expansions').glob('*/catalogue.version'):
            marker.unlink()
    ready = dict(version='0.9.0',source=source,complete=not bool(args.models),
        modelMappings=len(manifest['cars']),authoredInteriorMappings=authored,
        expansionCars=len(added) if not args.models else 0,discs=['simulation']+(['arcade'] if args.arcade else []))
    publish(stage, args.output, ready)


if __name__ == '__main__':
    try:
        main()
    except (ValueError,OSError,RuntimeError,subprocess.SubprocessError) as error:
        print('Preparation failed:',error,file=sys.stderr)
        sys.exit(1)
