"""Read GT4 course geometry, start grids, walls and AI lines from extracted course files."""
import json
import math
import os
import struct
import sys
from pathlib import Path

SLOT_COUNT = 64

# Slot -> (expected magic, short role). Roles come from the pack relocation routine 0x00396298 (which init function
# is called on each slot) and from the draw/physics code that reads the slot; see docs/formats/crs.md.
SLOTS = {
    1: ('MDLS', 'course model (main, all view passes)'),
    2: ('Vls0', 'visibility grid for slot 1, pass A (+GTFX flares)'),
    3: ('Vls0', 'visibility grid for slot 1, pass C'),
    4: ('Vls0', 'visibility grid for slot 1, pass B'),
    5: ('MDLS', 'course model 2 (animated/time updated with 1)'),
    6: ('Vls0', 'visibility grid for slot 5'),
    7: ('Vls0', 'visibility grid for slot 1, pass C alt'),
    8: ('Vls0', 'visibility grid for slot 1, pass D'),
    9: ('MDLS', 'course model 3 (drawn after slot 50)'),
    10: ('Vls0', 'visibility grid for slot 9'),
    13: ('MDLS', 'course model 4'),
    14: ('Vls0', 'visibility grid for slot 13'),
    17: ('MDLS', 'course model 5'),
    18: ('Vls0', 'visibility grid for slot 17'),
    19: ('Vls0', 'visibility grid'),
    20: ('Vls0', 'visibility grid'),
    21: ('MDLS', 'sky model (drawn with its own projection)'),
    22: ('MDLS', 'far background model (depth x100)'),
    23: ('MDLS', 'model'),
    24: ('MDLS', 'model (second view pass)'),
    25: (None, 'raw block (relocated only)'),
    26: ('Tex1', 'texture set'),
    27: ('MDLS', 'model (not relocated by 0x00396298)'),
    29: ('GTFX', 'flare / light-glow groups'),
    30: ('BLBd', 'billboards'),
    31: (None, 'raw block (relocated unconditionally)'),
    32: ('Env0', 'environment: lights, fog, sun, colour params'),
    33: ('GTCM', 'course map (minimap) + texture'),
    35: ('CRSS', 'ambient sound sources along the track'),
    37: (None, 'VIF packet set (ptr, qword count) list'),
    38: ('Tex1', 'texture set'),
    39: ('Tex1', 'texture set'),
    40: ('Tex1', 'texture set'),
    42: ('Tex1', 'texture set'),
    43: ('MDLS', 'model (single shape, coloured)'),
    44: ('REP4', 'replay camera set'),
    45: ('REP4', 'replay camera set'),
    46: ('REP4', 'replay camera set'),
    47: ('GDGT', 'gadget model'),
    48: ('REP4', 'replay camera set'),
    49: ('Tex1', 'texture set'),
    50: ('MDLS', 'model drawn before slot 9'),
    51: ('CRPM', 'photo-mode scene data (+model)'),
    52: ('Mot1', 'motion set (start sequence)'),
    53: ('Mot1', 'motion set'),
    54: ('MDLS', 'camera-pass model'),
    55: ('RNW4', 'runway: road surface, kd-tree, centreline, grid, walls'),
}


class CrsError(Exception):
    pass


def u16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def s16(b, o):
    return struct.unpack_from('<h', b, o)[0]


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def f32(b, o):
    return struct.unpack_from('<f', b, o)[0]


def need(cond, msg):
    if not cond:
        raise CrsError(msg)


def align(v, a):
    return (v + a - 1) & ~(a - 1)


# ---------------------------------------------------------------- pack table

def parse_table(data):
    need(len(data) >= SLOT_COUNT * 4, 'file shorter than slot table')
    table = list(struct.unpack_from('<64I', data, 0))
    need(table[0] == 0, 'slot 0 (relocation base) is not 0')
    present = sorted((o, i) for i, o in enumerate(table) if i and o)
    need(present and present[0][0] == SLOT_COUNT * 4, 'first section does not follow the table')
    sections = []
    for k, (off, slot) in enumerate(present):
        end = present[k + 1][0] if k + 1 < len(present) else len(data)
        need(off % 0x80 == 0, f'slot {slot} offset {off:#x} not 0x80-aligned')
        need(end > off, f'slot {slot} empty or overlapping')
        magic = data[off:off + 4]
        sections.append({'slot': slot, 'offset': off, 'size': end - off, 'magic': magic})
    return sections


# ---------------------------------------------------------------- RNW4

def parse_rnw4(data, base, limit):
    b = data
    need(b[base:base + 4] == b'RNW4', 'slot 55 is not RNW4')
    r = {}
    rel = lambda o: base + o
    hdr_size = u32(b, base + 8)
    need(hdr_size <= limit, 'RNW4 size field exceeds section')
    r['size'] = hdr_size
    r['flags10'] = u32(b, base + 0x10)
    r['length'] = f32(b, base + 0x14)
    r['start_dist'] = f32(b, base + 0x18)
    r['goal_dist'] = f32(b, base + 0x1c)
    r['bbox_min'] = struct.unpack_from('<3f', b, base + 0x20)
    r['bbox_max'] = struct.unpack_from('<3f', b, base + 0x2c)
    (n_split, n_grid, n_cl, n_seg, n_light, n_lidx, n_rigid, n_vert, n_tri, n_cell, depth, n_wall,
     light_stride, n_aux, n_alt, pad56) = struct.unpack_from('<16H', b, base + 0x38)
    ptr = dict(zip(['split', 'grid', 'cl', 'seg', 'light', 'lidx', 'rigid', 'vert', 'tri', 'cell', 'kd', 'wall'],
                   struct.unpack_from('<12I', b, base + 0x58)))
    n_widx = u32(b, base + 0x88)
    ptr['widx'] = u32(b, base + 0x8c)
    ptr['aux'] = u32(b, base + 0x90)
    r['course_flags'] = u32(b, base + 0x94)
    r['course_flags2'] = u32(b, base + 0x98)
    ptr['alt'] = u32(b, base + 0x9c)
    r['counts'] = dict(split_lists=n_split, grid=n_grid, centerline=n_cl, seg_index=n_seg, lights=n_light,
                       light_index=n_lidx, rigid=n_rigid, verts=n_vert, tris=n_tri, cells=n_cell, kd_depth=depth,
                       wall_points=n_wall, light_stride=light_stride, aux=n_aux, alt_sets=n_alt, wall_index=n_widx)
    r['ptr'] = ptr
    need(pad56 == 0, 'RNW4 +0x56 not zero')
    need(n_cell == (1 << depth), 'cell count != 2^depth')
    for k, v in ptr.items():
        need(0x58 <= v <= hdr_size, f'RNW4 pointer {k} out of range')
    need(ptr['split'] + 8 * n_split <= ptr['grid'], 'RNW4 split table overruns grid')
    need(ptr['alt'] + 32 * n_alt <= hdr_size, 'RNW4 event table out of range')

    # Expected layout (each block directly follows the previous one, 16-byte aligned).
    def span(k, size, nxt):
        need(ptr[k] + size <= ptr[nxt], f'RNW4 block {k} overruns {nxt}')

    # split lists: n x {u32 count, u32 ptr -> f32[count]}
    splits = []
    for i in range(n_split):
        e = rel(ptr['split'] + 8 * i)
        cnt, p = u32(b, e), u32(b, e + 4)
        need(p + 4 * cnt <= ptr['grid'], 'split list overruns grid')
        splits.append(list(struct.unpack_from(f'<{cnt}f', b, rel(p))))
    r['splits'] = splits
    span('grid', 16 * n_grid, 'cl')
    r['grid'] = [struct.unpack_from('<4f', b, rel(ptr['grid'] + 16 * i)) for i in range(n_grid)]
    span('cl', 40 * n_cl, 'seg')
    cl = []
    for i in range(n_cl):
        v = struct.unpack_from('<10f', b, rel(ptr['cl'] + 40 * i))
        cl.append({'left': v[0:3], 'mid': v[3:6], 'right': v[6:9], 'dist': v[9]})
    r['centerline'] = cl
    span('seg', 2 * n_seg, 'light')
    r['seg_index'] = list(struct.unpack_from(f'<{n_seg}h', b, rel(ptr['seg'])))
    need(all(0 <= s < max(n_cl, 1) for s in r['seg_index']), 'segment index out of centreline range')
    span('light', 32 * n_light, 'lidx')
    r['lights'] = [struct.unpack_from('<I7f', b, rel(ptr['light'] + 32 * i)) for i in range(n_light)]
    span('lidx', 2 * n_lidx, 'rigid')
    r['light_index'] = list(struct.unpack_from(f'<{n_lidx}h', b, rel(ptr['lidx'])))
    need(all(0 <= s < n_light for s in r['light_index']), 'light index out of range')
    span('rigid', 32 * n_rigid, 'vert')
    r['rigid'] = [struct.unpack_from('<2I6f', b, rel(ptr['rigid'] + 32 * i)) for i in range(n_rigid)]
    span('vert', 16 * n_vert, 'tri')
    verts = []
    for i in range(n_vert):
        x, y, z, li, w0, w1 = struct.unpack_from('<3fhBB', b, rel(ptr['vert'] + 16 * i))
        need(li == -1 or 0 <= li < max(n_lidx, 1), 'vertex light-list index out of range')
        verts.append((x, y, z, li, w0, w1))
    r['verts'] = verts
    span('tri', 12 * n_tri, 'kd')
    tris = []
    for i in range(n_tri):
        a, c, d, surf, attr, wref = struct.unpack_from('<3HBBI', b, rel(ptr['tri'] + 12 * i))
        need(a < n_vert and c < n_vert and d < n_vert, f'triangle {i} vertex index out of range')
        ws, wn = wref & 0xffffff, wref >> 24
        need(ws + wn <= n_widx, f'triangle {i} wall-index range out of bounds')
        tris.append((a, c, d, surf, attr, ws, wn))
    r['tris'] = tris
    span('kd', n_cell - 1, 'cell')
    r['kd'] = list(b[rel(ptr['kd']):rel(ptr['kd']) + n_cell - 1])
    cells = []
    tri_list_end = ptr['wall']
    for i in range(n_cell):
        e = rel(ptr['cell'] + 16 * i)
        ntri, nseg, seg0, pad6 = struct.unpack_from('<4h', b, e)
        p, padc = u32(b, e + 8), u32(b, e + 12)
        need(pad6 == 0 and padc == 0, f'cell {i} padding not zero')
        need(ntri >= 0 and nseg >= 0 and (seg0 >= 0 or (seg0 == -1 and nseg == 0)) and seg0 + nseg <= n_seg,
             f'cell {i} segment range bad')
        lst = []
        if ntri:
            need(ptr['cell'] + 16 * n_cell <= p and p + 2 * ntri <= tri_list_end, f'cell {i} tri list out of range')
            lst = list(struct.unpack_from(f'<{ntri}H', b, rel(p)))
            need(all(t < n_tri for t in lst), f'cell {i} triangle index out of range')
        cells.append((ntri, nseg, seg0, lst))
    r['cells'] = cells
    span('wall', 16 * n_wall, 'widx')
    walls = []
    for i in range(n_wall):
        x, y, z, link, extra = struct.unpack_from('<3fhh', b, rel(ptr['wall'] + 16 * i))
        need(link >= 0 or i + 1 + link >= 0, f'wall point {i} back-link out of range')
        walls.append((x, y, z, link, extra))
    r['walls'] = walls
    span('widx', 2 * n_widx, 'aux')
    r['wall_index'] = list(struct.unpack_from(f'<{n_widx}h', b, rel(ptr['widx'])))
    need(all(0 <= s < n_wall for s in r['wall_index']), 'wall index out of range')
    span('aux', 16 * n_aux, 'alt')
    r['aux'] = [struct.unpack_from('<4f', b, rel(ptr['aux'] + 16 * i)) for i in range(n_aux)]
    alts = []
    for i in range(n_alt):
        e = rel(ptr['alt'] + 32 * i)
        start, goal = struct.unpack_from('<2f', b, e)
        a_split, a_grid, a_rigid, a_gate = struct.unpack_from('<4H', b, e + 8)
        p_gate, p_split, p_grid, p_rigid = struct.unpack_from('<4I', b, e + 16)
        for p, n, sz in ((p_gate, a_gate, 16), (p_split, a_split, 8), (p_grid, a_grid, 16), (p_rigid, a_rigid, 32)):
            need(p + n * sz <= hdr_size, f'alt set {i} block out of range')
        a_splits = []
        for k in range(a_split):
            cnt, p = u32(b, rel(p_split + 8 * k)), u32(b, rel(p_split + 8 * k + 4))
            need(p + 4 * cnt <= hdr_size, 'alt split list out of range')
            a_splits.append(list(struct.unpack_from(f'<{cnt}f', b, rel(p))))
        alts.append({
            'start_dist': start, 'goal_dist': goal,
            'gates': [struct.unpack_from('<4f', b, rel(p_gate + 16 * k)) for k in range(a_gate)],
            'splits': a_splits,
            'grid': [struct.unpack_from('<4f', b, rel(p_grid + 16 * k)) for k in range(a_grid)],
            'rigid': [struct.unpack_from('<2I6f', b, rel(p_rigid + 32 * k)) for k in range(a_rigid)],
        })
    r['alt_sets'] = alts
    return r


def kd_split(box, node_byte):
    axis = node_byte >> 6
    t = ((node_byte & 0x3f) + 0.5) * 0.015625
    return axis, box[axis] * (1.0 - t) + box[axis + 3] * t


def rnw_cell_of(r, x, y, z):
    """Leaf cell containing a point, walking the implicit kd-tree like 0x003e5bc8 (node i: left i+1,
    right i + 2^level; leaf index built from the path bits)."""
    box = list(r['bbox_min']) + list(r['bbox_max'])
    node, leaf, level = 0, 0, r['counts']['kd_depth'] - 1
    p = (x, y, z)
    while level >= 0:
        axis, split = kd_split(box, r['kd'][node])
        if p[axis] < split:
            box[axis + 3] = split
            node, leaf = node + 1, leaf * 2
        else:
            box[axis] = split
            node, leaf = node + (1 << level), leaf * 2 + 1
        level -= 1
    return leaf


def rnw_drop(r, x, z, y_from=None):
    """Vertical ray cast like 0x003e5a30 (ray from y_from down to bbox min), returns (y, tri) or None.
    Scout-level float math (Python doubles): good for exports/validation, not a bit-exact replica."""
    y0 = r['bbox_max'][1] if y_from is None else min(y_from, r['bbox_max'][1])
    cell = rnw_cell_of(r, x, y0, z)
    best = None
    for t in r['cells'][cell][3]:
        a, c, d = (r['verts'][i] for i in r['tris'][t][:3])
        # barycentric test in xz
        det = (c[0] - a[0]) * (d[2] - a[2]) - (d[0] - a[0]) * (c[2] - a[2])
        if det == 0:
            continue
        u = ((x - a[0]) * (d[2] - a[2]) - (d[0] - a[0]) * (z - a[2])) / det
        v = ((c[0] - a[0]) * (z - a[2]) - (x - a[0]) * (c[2] - a[2])) / det
        if u < -1e-6 or v < -1e-6 or u + v > 1 + 1e-6:
            continue
        y = a[1] + u * (c[1] - a[1]) + v * (d[1] - a[1])
        if y <= y0 + 1e-3 and (best is None or y > best[0]):
            best = (y, t)
    return best


# ---------------------------------------------------------------- Vls0

def parse_vls0(data, base, size):
    b = data
    need(b[base:base + 4] == b'Vls0', 'not Vls0')
    nx, nz = u16(b, base + 0x10), u16(b, base + 0x12)
    p_cells = u32(b, base + 0x14)
    origin = struct.unpack_from('<2f', b, base + 0x18)
    extent = struct.unpack_from('<2f', b, base + 0x20)
    inv = struct.unpack_from('<2f', b, base + 0x28)
    n_vp, p_vp = u32(b, base + 0x30), u32(b, base + 0x34)
    need(p_cells + 4 * nx * nz <= size and p_vp + 16 * n_vp <= size, 'Vls0 tables out of range')
    vps = []
    vp_index = {}
    for i in range(n_vp):
        e = base + p_vp + 16 * i
        pl = u32(b, e)
        need(pl + 2 <= size, 'Vls0 visible list out of range')
        cnt = u16(b, base + pl)
        need(pl + 2 + 2 * cnt <= size, 'Vls0 visible list overruns section')
        vis = list(struct.unpack_from(f'<{cnt}H', b, base + pl + 2))
        vps.append((struct.unpack_from('<3f', b, e + 4), vis))
        vp_index[p_vp + 16 * i] = i
    cells = []
    for i in range(nx * nz):
        pc = u32(b, base + p_cells + 4 * i)
        lst = []
        if pc:
            k = 0
            while True:
                need(pc + 4 * k + 4 <= size, 'Vls0 cell list unterminated')
                q = u32(b, base + pc + 4 * k)
                if q == 0:
                    break
                need(q in vp_index, 'Vls0 cell entry does not point at a viewpoint')
                lst.append(vp_index[q])
                k += 1
        cells.append(lst)
    return {'nx': nx, 'nz': nz, 'origin': origin, 'extent': extent, 'inv': inv, 'viewpoints': vps, 'cells': cells}


# ---------------------------------------------------------------- .ad

def parse_ad(data):
    need(len(data) >= 0x80, '.ad shorter than header')
    t = struct.unpack_from('<8I', data, 0)
    need(t[0] == 0 and t[6] == 0 and t[7] == 0, '.ad header layout unexpected')
    for i in range(1, 6):
        need(0 < t[i] < len(data), f'.ad slot {i} out of range')
    for i in range(2, 6):
        need(t[i] + 0x80 <= len(data), f'.ad parameter block {i} truncated')
    res = {'slots': list(t[1:6]), 'params': [data[t[i]:t[i] + 0x80] for i in range(2, 6)]}
    a = t[1]
    if data[a:a + 4] == b'ADLN':
        n_lines, p_tab = u32(data, a + 0x14), u32(data, a + 0x18)
        size = u32(data, a + 0xc)
        need(a + size <= t[2], 'ADLN size field exceeds slot')
        need(p_tab + 4 * n_lines <= size, 'ADLN line table out of range')
        lines = []
        for i in range(n_lines):
            p = u32(data, a + p_tab + 4 * i)
            pts = []
            if p:
                cnt = u32(data, a + p)
                need(p + 0x40 + 0x40 * cnt <= size, 'ADLN line overruns block')
                for k in range(cnt):
                    e = a + p + 0x40 + 0x40 * k
                    w = struct.unpack_from('<16I', data, e)
                    fl = struct.unpack_from('<16f', data, e)
                    # 0x0046b248 negates +4/+8 and adds pi to +0x24 when the block is first bound; the consumer
                    # 0x0046a510 then uses world (x, -z). Net world position: (-raw_x, raw_z).
                    pts.append({'x': -fl[1], 'z': fl[2], 'heading': fl[9] + math.pi, 'flag': w[0] & 0xff,
                                'f18': fl[6], 'raw': w})
            lines.append(pts)
        res['adln'] = {'size': size, 'lines': lines}
    else:
        res['adln'] = None
    return res


# ---------------------------------------------------------------- pack

def parse_pack(data):
    secs = parse_table(data)
    pack = {'sections': secs, 'by_slot': {s['slot']: s for s in secs}, 'warnings': []}
    for s in secs:
        exp = SLOTS.get(s['slot'])
        if exp is None:
            raise CrsError(f'unknown slot {s["slot"]}')
        if exp[0] is not None and s['magic'] != exp[0].encode():
            raise CrsError(f'slot {s["slot"]} magic {s["magic"]!r} != {exp[0]}')
    need(55 in pack['by_slot'], 'no RNW4 slot')
    rs = pack['by_slot'][55]
    pack['rnw4'] = parse_rnw4(data, rs['offset'], rs['size'])
    pack['vls0'] = {}
    for s in secs:
        if s['magic'] == b'Vls0':
            pack['vls0'][s['slot']] = parse_vls0(data, s['offset'], s['size'])
    return pack


# ---------------------------------------------------------------- digest (C++ agreement contract)

class Fnv:
    def __init__(self):
        self.h = 0xcbf29ce484222325

    def bytes(self, bs):
        h = self.h
        for c in bs:
            h ^= c
            h = (h * 0x100000001b3) & 0xffffffffffffffff
        self.h = h

    def u32(self, v):
        self.bytes(struct.pack('<I', v & 0xffffffff))

    def f32(self, v):
        self.bytes(struct.pack('<f', v))


def pack_digest(name, pack):
    r = pack['rnw4']
    h = Fnv()
    for s in pack['sections']:
        h.u32(s['slot'])
        h.u32(s['offset'])
        h.u32(s['size'])
    for v in (r['length'], r['start_dist'], r['goal_dist'], *r['bbox_min'], *r['bbox_max']):
        h.f32(v)
    for lst in r['splits']:
        h.u32(len(lst))
        for v in lst:
            h.f32(v)
    for g in r['grid']:
        for v in g:
            h.f32(v)
    for c in r['centerline']:
        for v in (*c['left'], *c['mid'], *c['right'], c['dist']):
            h.f32(v)
    for v in r['seg_index']:
        h.u32(v)
    for v in r['verts']:
        for k in v[:3]:
            h.f32(k)
        h.u32(v[3])
        h.u32(v[4])
        h.u32(v[5])
    for t in r['tris']:
        for k in t:
            h.u32(k)
    for k in r['kd']:
        h.u32(k)
    for c in r['cells']:
        h.u32(c[0])
        h.u32(c[1])
        h.u32(c[2])
        for t in c[3]:
            h.u32(t)
    for w in r['walls']:
        for k in w[:3]:
            h.f32(k)
        h.u32(w[3])
        h.u32(w[4])
    for v in r['wall_index']:
        h.u32(v)
    for a in r['aux']:
        for v in a:
            h.f32(v)
    for x in r['lights']:
        h.u32(x[0])
        for v in x[1:]:
            h.f32(v)
    for v in r['light_index']:
        h.u32(v)
    for x in r['rigid']:
        h.u32(x[0])
        h.u32(x[1])
        for v in x[2:]:
            h.f32(v)
    for a in r['alt_sets']:
        h.f32(a['start_dist'])
        h.f32(a['goal_dist'])
        h.u32(len(a['gates']))
        h.u32(len(a['splits']))
        h.u32(len(a['grid']))
        h.u32(len(a['rigid']))
    c = r['counts']
    vis = Fnv()
    nvp = 0
    for slot in sorted(pack['vls0']):
        v = pack['vls0'][slot]
        vis.u32(slot)
        vis.u32(v['nx'])
        vis.u32(v['nz'])
        for vp in v['viewpoints']:
            nvp += 1
            for k in vp[0]:
                vis.f32(k)
            vis.u32(len(vp[1]))
            for i in vp[1]:
                vis.u32(i)
        for cell in v['cells']:
            vis.u32(len(cell))
            for i in cell:
                vis.u32(i)
    return (f'{name} sections={len(pack["sections"])} verts={c["verts"]} tris={c["tris"]} cells={c["cells"]} '
            f'cl={c["centerline"]} grid={c["grid"]} walls={c["wall_points"]} alt={c["alt_sets"]} '
            f'length={r["length"]:.3f} rnw={h.h:016x} vls={len(pack["vls0"])}/{nvp}/{vis.h:016x}')


def ad_digest(name, ad):
    h = Fnv()
    for s in ad['slots']:
        h.u32(s)
    for p in ad['params']:
        h.bytes(p)
    nl = npt = 0
    if ad['adln']:
        for line in ad['adln']['lines']:
            nl += 1
            h.u32(len(line))
            for p in line:
                npt += 1
                for w in p['raw']:
                    h.u32(w)
    kind = 'ADLN' if ad['adln'] else 'legacy'
    return f'{name} kind={kind} lines={nl} points={npt} ad={h.h:016x}'


# ---------------------------------------------------------------- exports

def write_surface_obj(path, r):
    with open(path, 'w', newline='\n') as f:
        f.write('# GT4 RNW4 road surface (physics). Groups by surface id (tri byte +6 & 0x1f).\n')
        for v in r['verts']:
            f.write(f'v {v[0]:.4f} {v[1]:.4f} {v[2]:.4f}\n')
        by = {}
        for t in r['tris']:
            by.setdefault(t[3] & 0x1f, []).append(t)
        for s in sorted(by):
            f.write(f'g surface_{s:02d}\n')
            for t in by[s]:
                f.write(f'f {t[0] + 1} {t[1] + 1} {t[2] + 1}\n')


def write_lines_obj(path, r, ad):
    with open(path, 'w', newline='\n') as f:
        f.write('# GT4 course lines: centreline (left/mid/right), walls, grid, AI lines\n')
        n = 0

        def poly(name, pts, closed=False):
            nonlocal n
            if len(pts) < 2:
                return
            f.write(f'o {name}\n')
            for p in pts:
                f.write(f'v {p[0]:.4f} {p[1]:.4f} {p[2]:.4f}\n')
            idx = list(range(n + 1, n + len(pts) + 1))
            if closed:
                idx.append(n + 1)
            f.write('l ' + ' '.join(map(str, idx)) + '\n')
            n += len(pts)

        cl = r['centerline']
        for side in ('left', 'mid', 'right'):
            poly('centerline_' + side, [c[side] for c in cl], closed=r['start_dist'] == 0 and r['goal_dist'] == 0)
        # walls: consecutive points chain until a negative back-link closes a loop
        chain, k = [], 0
        for i, w in enumerate(r['walls']):
            chain.append(w[:3])
            if w[3] < 0:
                poly(f'wall_{k}', chain, closed=True)
                chain, k = [], k + 1
        if chain:
            poly(f'wall_{k}', chain)
        for i, g in enumerate(r['grid']):
            yaw = g[3]
            poly(f'grid_{i}', [g[:3], (g[0] + 2 * math.sin(yaw), g[1], g[2] + 2 * math.cos(yaw))])
        if ad and ad['adln']:
            for li, line in enumerate(ad['adln']['lines']):
                pts = []
                for p in line:
                    hit = rnw_drop(r, p['x'], p['z'])
                    pts.append((p['x'], hit[0] + 0.3 if hit else 0.0, p['z']))
                poly(f'ai_line_{li}', pts)


def export_one(name, data, ad_data, out):
    pack = parse_pack(data)
    ad = parse_ad(ad_data) if ad_data is not None else None
    r = pack['rnw4']
    out.mkdir(parents=True, exist_ok=True)
    write_surface_obj(out / f'{name}.surface.obj', r)
    write_lines_obj(out / f'{name}.lines.obj', r, ad)
    surf_hist = {}
    for t in r['tris']:
        surf_hist[t[3] & 0x1f] = surf_hist.get(t[3] & 0x1f, 0) + 1
    j = {
        'name': name,
        'sections': [{'slot': s['slot'], 'offset': s['offset'], 'size': s['size'],
                      'magic': s['magic'].decode('latin1') if s['magic'].isascii() else s['magic'].hex(),
                      'role': SLOTS[s['slot']][1]} for s in pack['sections']],
        'length': r['length'], 'start_dist': r['start_dist'], 'goal_dist': r['goal_dist'],
        'bbox': [r['bbox_min'], r['bbox_max']], 'counts': r['counts'],
        'course_flags': r['course_flags'], 'course_flags2': r['course_flags2'],
        'surface_histogram': surf_hist,
        'splits': r['splits'],
        'grid': [{'pos': g[:3], 'yaw': g[3]} for g in r['grid']],
        'pit_boxes': [{'pos': g[:3], 'yaw': g[3]} for g in r['aux']],
        'rigid_bodies': [{'kind': x[0], 'u1': x[1], 'pos': x[2:5], 'f14': x[5], 'f18': x[6], 'f1c': x[7]}
                         for x in r['rigid']],
        'lights': [{'type': x[0], 'dir': x[1:4], 'pos': x[4:7], 'f1c': x[7]} for x in r['lights']],
        'alt_sets': r['alt_sets'],
        'centerline': r['centerline'],
        'ai_lines': ([[{'x': p['x'], 'z': p['z'], 'heading': p['heading']} for p in line]
                      for line in ad['adln']['lines']] if ad and ad['adln'] else None),
    }
    with open(out / f'{name}.json', 'w', newline='\n') as f:
        json.dump(j, f, indent=1)
    # validation: grid and centre points must land on the surface
    miss = sum(1 for g in r['grid'] if rnw_drop(r, g[0], g[2], g[1] + 5.0) is None)
    # centreline heights are not surface heights (0x003e6610 compares them only to pick the nearest layer),
    # so the centre points are dropped from the top of the bounding box
    miss_cl = sum(1 for c in r['centerline'] if rnw_drop(r, c['mid'][0], c['mid'][2]) is None)
    return miss, miss_cl


# ---------------------------------------------------------------- CLI

def pack_names(folder):
    return sorted(p.name for p in folder.iterdir() if p.is_file() and not p.name.endswith('.ad'))


def cmd_scan(folder):
    ok = fail = ad_ok = ad_fail = 0
    totals = {}
    for p in sorted(folder.iterdir()):
        if not p.is_file():
            continue
        try:
            if p.name.endswith('.ad'):
                ad = parse_ad(p.read_bytes())
                ad_ok += 1
                k = 'ad_adln' if ad['adln'] else 'ad_legacy'
                totals[k] = totals.get(k, 0) + 1
            else:
                pack = parse_pack(p.read_bytes())
                ok += 1
                for k, v in pack['rnw4']['counts'].items():
                    totals[k] = totals.get(k, 0) + v
                for s in pack['sections']:
                    m = 'slot%02d' % s['slot']
                    totals[m] = totals.get(m, 0) + 1
        except (CrsError, struct.error) as e:
            if p.name.endswith('.ad'):
                ad_fail += 1
            else:
                fail += 1
            print(f'FAIL {p.name}: {e}')
    print(f'packs: {ok} ok, {fail} failed; .ad: {ad_ok} ok, {ad_fail} failed')
    for k in sorted(totals):
        print(f'  {k}: {totals[k]}')
    return 0 if fail == 0 and ad_fail == 0 else 1


def cmd_digest(folder, output):
    lines = []
    for p in sorted(folder.iterdir()):
        if not p.is_file():
            continue
        try:
            if p.name.endswith('.ad'):
                lines.append(ad_digest(p.name, parse_ad(p.read_bytes())))
            else:
                lines.append(pack_digest(p.name, parse_pack(p.read_bytes())))
        except (CrsError, struct.error) as e:
            lines.append(f'{p.name} FAIL {e}')
    Path(output).write_text('\n'.join(lines) + '\n', newline='\n')
    print(f'{len(lines)} digest lines -> {output}')
    return 0


def cmd_export(folder, out, names):
    names = names or pack_names(folder)
    bad = 0
    for n in names:
        adp = folder / (n + '.ad')
        miss, miss_cl = export_one(n, (folder / n).read_bytes(), adp.read_bytes() if adp.exists() else None, out)
        r_note = f' grid-miss={miss} centre-miss={miss_cl}' if miss or miss_cl else ''
        print(f'{n}: exported{r_note}')
        bad += miss
    print(f'{len(names)} courses -> {out}')
    return 0


def cmd_render(folder, out, names, slots):
    import gt4_mdls
    out.mkdir(parents=True, exist_ok=True)
    for n in names:
        data = (folder / n).read_bytes()
        pack = parse_pack(data)
        for slot in slots:
            s = pack['by_slot'].get(slot)
            if s is None or s['magic'] != b'MDLS':
                continue
            ms = gt4_mdls.ModelSet(data, s['offset'])
            draws = []
            for i in range(len(ms.models)):
                draws += gt4_mdls.draw_list(ms, i)
            st = gt4_mdls.export_obj(ms, out, f'{n}_slot{slot:02d}', draws=draws)
            print(f'{n} slot {slot}: {len(ms.models)} models, {st["triangles"]} triangles, '
                  f'{st["materials"]} materials')
    return 0


def cmd_info(path):
    data = Path(path).read_bytes()
    pack = parse_pack(data)
    for s in pack['sections']:
        print(f'slot {s["slot"]:2d} {s["offset"]:#010x} {s["size"]:9d} {s["magic"]!r:10} {SLOTS[s["slot"]][1]}')
    r = pack['rnw4']
    print('RNW4 length', r['length'], 'start', r['start_dist'], 'goal', r['goal_dist'])
    print('  counts', r['counts'])
    print('  flags %#x %#x' % (r['course_flags'], r['course_flags2']))
    return 0


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    cmd, args = argv[0], argv[1:]

    def opt(name, default):
        if name in args:
            i = args.index(name)
            v = args[i + 1]
            del args[i:i + 2]
            return v
        return default

    folder = Path(opt('--dir', 'work/disc/vol/crs'))
    if cmd == 'scan':
        return cmd_scan(folder)
    if cmd == 'digest':
        return cmd_digest(folder, opt('--output', 'work/exports/crs/digest_py.txt'))
    if cmd == 'export':
        return cmd_export(folder, Path(opt('--out', 'work/exports/crs')), args)
    if cmd == 'info':
        return cmd_info(args[0])
    if cmd == 'render':
        slots = [int(x) for x in opt('--slots', '1').split(',')]
        return cmd_render(folder, Path(opt('--out', 'work/exports/crs/render')), args, slots)
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
