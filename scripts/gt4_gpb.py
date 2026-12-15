"""GPB resource packs (gpb1 / gpb2) of GT4 UI projects -> listing, extracted entries, Tex1 -> PNG.

Format (docs/formats/ui_project.md), from CORE.GT4 US 1.01: pack loader 0x0048f320 / 0x0048f3c0 (magic test,
relocation), gpb1 relocation 0x0048f008 + lookup 0x0048f0b8 (bsearch 0x005a3008, 8-byte entries, strcmp),
gpb2 relocation 0x0048f128 + lookup 0x0048f1d8 (16-byte entries, returns data and size).

  header : char magic[4] ("gpb1"/"gpb2"); u32 base (0 on disc, load address after relocation); u32 0; u32 count
  gpb1   : count x {u32 name_off, u32 data_off}            (entry size = next data_off / end of file)
  gpb2   : count x {u32 name_off, u32 data_off, u32 size, u32 0}
  names are NUL-terminated, entries sorted by strcmp(name); padding bytes are '^' (0x5e).
  Entry data is either raw or PDI-deflated (c5 ee f7 ff, s32 -size, raw DEFLATE; test 0x0048f2e0).

Usage:
  python scripts/gt4_gpb.py list <file.gpb>
  python scripts/gt4_gpb.py dump <file.gpb|dir> [...] [--out work/exports/ui/gpb] [--root DIR] [--png]
    --png decodes every Tex1 entry with scripts/gt4_tex1.py (all CLUT variants as _vN).
Output is game data: keep it under work/.
"""
import json
import struct
import sys
import zlib
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

PDI_DEFLATE = b'\xc5\xee\xf7\xff'


class GpbError(ValueError):
    pass


def inflate_pdi(blob):
    """Returns (data, compressed?)."""
    if blob[:4] != PDI_DEFLATE:
        return bytes(blob), False
    size = -struct.unpack_from('<i', blob, 4)[0]
    d = zlib.decompressobj(-15)
    out = d.decompress(bytes(blob[8:]))
    if len(out) != size:
        raise GpbError('inflated %d bytes, header says %d' % (len(out), size))
    return out, True


def cstring(data, off):
    end = data.find(b'\0', off)
    if off >= len(data) or end < 0:
        raise GpbError('name offset 0x%x out of range' % off)
    return data[off:end].decode('latin1')


def parse(data):
    """Returns (version, [(name, data_off, stored_size)]) with the stored (possibly compressed) extents."""
    if len(data) < 16 or data[:3] != b'gpb' or data[3:4] not in (b'1', b'2'):
        raise GpbError('not a gpb pack')
    version = data[3] - 0x30
    base, zero, count = struct.unpack_from('<3I', data, 4)
    if base != 0 or zero != 0:
        raise GpbError('unexpected header words %x %x' % (base, zero))
    esize = 8 if version == 1 else 16
    if 16 + count * esize > len(data):
        raise GpbError('entry table out of range')
    raw = []
    for i in range(count):
        if version == 1:
            no, do = struct.unpack_from('<2I', data, 16 + 8 * i)
            raw.append([no, do, None])
        else:
            no, do, size, pad = struct.unpack_from('<4I', data, 16 + 16 * i)
            if pad != 0:
                raise GpbError('entry %d: nonzero reserved word' % i)
            raw.append([no, do, size])
    if version == 1:  # no size field: extent = up to the next larger data offset (or end of file)
        starts = sorted({e[1] for e in raw}) + [len(data)]
        for e in raw:
            e[2] = starts[starts.index(e[1]) + 1] - e[1]
    entries = []
    names = []
    for no, do, size in raw:
        if do + size > len(data):
            raise GpbError('entry data out of range')
        name = cstring(data, no)
        names.append(name.encode('latin1'))
        entries.append((name, do, size))
    if names != sorted(names):
        raise GpbError('names not sorted (lookup is a bsearch)')
    return version, entries


def entry_data(data, entry):
    _, do, size = entry
    blob = data[do:do + size]
    if blob[:4] == PDI_DEFLATE:
        return inflate_pdi(blob)
    # gpb1 extents include the '^' padding up to the next entry; raw entries are returned as stored
    return bytes(blob), False


def safe_name(name):
    parts = [p for p in name.replace('\\', '/').split('/') if p not in ('', '.', '..')]
    return '/'.join(parts) or '_'


def magic_of(b):
    m = b[:4]
    return m.decode('latin1') if all(32 <= c < 127 for c in m) else m.hex()


def cmd_list(path):
    data = Path(path).read_bytes()
    version, entries = parse(data)
    print('gpb%d entries=%d' % (version, len(entries)))
    for e in entries:
        body, packed = entry_data(data, e)
        print('%-60s stored=%7d size=%7d %s %s' % (e[0], e[2], len(body), 'deflate' if packed else 'raw    ',
                                                    magic_of(body)))


def cmd_dump(args):
    opts = {}
    png = '--png' in args
    if png:
        args.remove('--png')
    for key in ('--out', '--root'):
        if key in args:
            i = args.index(key)
            opts[key] = args[i + 1]
            del args[i:i + 2]
    out = Path(opts.get('--out', 'work/exports/ui/gpb'))
    files = []
    for a in map(Path, args):
        files += sorted(a.rglob('*.gpb')) if a.is_dir() else [a]
    root = Path(opts.get('--root', args[0] if Path(args[0]).is_dir() else Path(args[0]).parent))
    tex1 = None
    if png:
        import gt4_tex1 as tex1
    stats = Counter()
    kinds = Counter()
    failures = []
    index = {}
    for f in files:
        data = f.read_bytes()
        try:
            version, entries = parse(data)
        except GpbError as e:
            failures.append((str(f), str(e)))
            continue
        stats['gpb%d' % version] += 1
        rel = f.relative_to(root).as_posix()
        listing = []
        for e in entries:
            try:
                body, packed = entry_data(data, e)
            except (GpbError, zlib.error) as ex:
                failures.append((rel + ':' + e[0], str(ex)))
                continue
            stats['entries'] += 1
            kind = magic_of(body)
            kinds[kind] += 1
            dst = out / rel / safe_name(e[0])
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(body)
            item = {'name': e[0], 'stored': e[2], 'size': len(body), 'deflate': packed, 'magic': kind}
            if png and body[:4] == b'Tex1':
                try:
                    t = tex1.Tex1(body)
                    paths = tex1.write_set_pngs(t, dst.parent, dst.name + '_')
                    item['png'] = len(paths)
                    stats['png'] += len(paths)
                except Exception as ex:  # report and continue: one bad texture must not stop the dump
                    failures.append((rel + ':' + e[0], 'tex1: %s' % ex))
            listing.append(item)
        index[rel] = {'version': version, 'entries': listing}
    out.mkdir(parents=True, exist_ok=True)
    (out / 'index.json').write_text(json.dumps(index, indent=1), encoding='utf8')
    print('packs=%d %s entries=%d png=%d failures=%d' % (len(files), dict(stats), stats['entries'], stats['png'],
                                                         len(failures)))
    print('entry kinds: %s' % dict(kinds.most_common()))
    for f, e in failures[:50]:
        print('FAIL %s: %s' % (f, e))
    return 1 if failures else 0


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    if sys.argv[1] == 'list':
        cmd_list(sys.argv[2])
        return 0
    if sys.argv[1] == 'dump':
        return cmd_dump(sys.argv[2:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main())
