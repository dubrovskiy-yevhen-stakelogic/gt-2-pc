"""GT4 'MDLS' model sets (ModelSet2): header, models + render command streams, shapes (VIF packets), materials,
texture sets (Tex1) -> decoded geometry, OBJ export.

Format, code addresses and evidence: docs/formats/mdls.md. Key code (CORE.GT4 US 1.01):
  FUN_00454410 relocation/init, FUN_00455708 model render-command interpreter (opcode switch),
  FUN_0049d308 shape call (DMA of VIF packets, VU1 microprogram), FUN_0049e548 shape scale upload,
  FUN_0049cea0 descriptor flags -> texture / material binding, FUN_004551d0 colour variant.

Canonical geometry stream (C++/Python agreement): per shape, per VIF packet: the raw 32-bit VU1 memory words
written by every UNPACK (after STMOD/STROW/STMASK processing) plus the triangle index list derived from the
strip table. See mdls.md "Canonical streams".

Usage:
  python scripts/gt4_mdls.py info <file> [--offset N]
  python scripts/gt4_mdls.py cmds <file> [--offset N] [--model I]
  python scripts/gt4_mdls.py obj <file> [--offset N] [--model I] [--lod L] [--out work/exports/mdls]
"""
import argparse
import hashlib
import math
import struct
from pathlib import Path

import gt4_tex1

MAGIC = b'MDLS'


class FormatError(ValueError):
    pass


def f32(bits):
    return struct.unpack('<f', struct.pack('<I', bits & 0xFFFFFFFF))[0]


# ---------------------------------------------------------------- render commands (FUN_00455708)
# operand byte counts of fixed-size opcodes; None = variable (handled in command_length)
OPERANDS = {
    0x00: 0, 0x01: 0, 0x02: 1, 0x03: 2, 0x04: 1, 0x05: 2, 0x06: None, 0x07: None, 0x08: 1, 0x09: 2, 0x0A: None,
    0x0B: 0, 0x0C: 0, 0x0D: 0, 0x0E: 1, 0x0F: 64, 0x10: 64, 0x11: 12, 0x12: 12, 0x13: 16, 0x14: 4, 0x15: 4,
    0x16: 4, 0x17: 0, 0x18: 0, 0x19: 1, 0x1A: 0, 0x1B: 0, 0x1C: 2, 0x1D: 0, 0x1E: 0, 0x1F: 1, 0x20: 2,
    0x21: 4, 0x22: 0, 0x23: 0, 0x24: 4, 0x25: 0, 0x26: 0, 0x27: 4, 0x28: 16, 0x29: 1, 0x2A: 1, 0x2B: 1,
    0x2C: 2, 0x2D: 0, 0x2E: 0, 0x2F: 1, 0x30: 0, 0x31: 12, 0x32: 4, 0x33: 16, 0x34: 4, 0x35: 4, 0x36: 4,
    0x37: 16, 0x38: 0, 0x39: 0, 0x3A: 0, 0x3B: 0, 0x3C: 0, 0x3D: 0, 0x3E: 0, 0x3F: 0, 0x40: 0, 0x41: 3,
    0x42: 3, 0x43: 0, 0x44: 2, 0x45: 2, 0x46: 2, 0x47: 0, 0x48: 2, 0x49: 2, 0x4A: 2, 0x4B: 2, 0x4C: 2,
    0x4D: None, 0x4E: 0, 0x4F: 0, 0x50: 1, 0x51: 2, 0x52: 16, 0x53: 16, 0x54: 8, 0x55: 8, 0x56: 0, 0x57: 0,
    0x58: 0, 0x59: 1, 0x5A: 2,
}
NAMES = {
    0x00: 'end', 0x02: 'call_model', 0x03: 'call_model', 0x04: 'shape', 0x05: 'shape', 0x06: 'callback_branch',
    0x07: 'lod_select', 0x08: 'jump', 0x09: 'jump', 0x0A: 'bbox_cull', 0x0B: 'end_clip', 0x0C: 'push_matrix',
    0x0D: 'pop_matrix', 0x0E: 'matrix_mode', 0x0F: 'load_matrix', 0x10: 'mult_matrix', 0x11: 'translate',
    0x12: 'scale', 0x13: 'rotate', 0x14: 'rotate_x', 0x15: 'rotate_y', 0x16: 'rotate_z', 0x17: 'enable_depth_test',
    0x18: 'disable_depth_test', 0x19: 'depth_func', 0x1A: 'enable_alpha_test', 0x1B: 'disable_alpha_test',
    0x1C: 'alpha_func', 0x1D: 'enable_dest_alpha_test', 0x1E: 'disable_dest_alpha_test',
    0x1F: 'dest_alpha_func', 0x20: 'blend_func', 0x21: 'fog_color', 0x22: 'store_fog_color',
    0x23: 'restore_fog_color', 0x24: 'color_mask', 0x25: 'depth_mask_off', 0x26: 'depth_mask_on',
    0x27: 'depth_bias', 0x29: 'external_tex_index', 0x2A: 'external_mat_index', 0x2B: 'tex_set', 0x2C: 'tex_set',
    0x2D: 'enable_cull', 0x2E: 'disable_cull', 0x2F: 'alpha_fail', 0x31: 'cylinder_map_hint',
    0x34: 'shape_tween_ratio', 0x35: 'tween_shape', 0x40: 'cull_face_auto', 0x43: 'call_vm',
    0x44: 'vm_mult_matrix', 0x45: 'vm_translate', 0x46: 'vm_scale', 0x48: 'vm_rotate', 0x49: 'vm_rotate_x',
    0x4A: 'vm_rotate_y', 0x4B: 'vm_rotate_z', 0x4C: 'vm_tween_ratio', 0x4D: 'vm_branch', 0x4E: 'cull_face_2',
    0x4F: 'cull_face_1', 0x50: 'tex_table_external', 0x51: 'tex_table_external', 0x52: 'variable_color_scale',
    0x53: 'variable_color_offset', 0x54: 'vm_variable_color_scale', 0x55: 'vm_variable_color_offset',
    0x56: 'texgen_facing', 0x57: 'texgen_default', 0x58: 'disable_19_14', 0x59: 'vm_callback',
    0x5A: 'vm_callback',
}


def command_length(b, p):
    """Total length (opcode included) of the render command at p."""
    op = b[p]
    n = OPERANDS.get(op, 0)
    if n is not None:
        return 1 + n
    if op in (0x06, 0x4D):                   # u16 id/register, u8 count, s16 table[count]
        return 4 + 2 * b[p + 3]
    if op == 0x07:                           # vec3 centre, f32 radius, u8 count, s16 table[count]
        return 0x12 + 2 * b[p + 0x11]
    if op == 0x0A:                           # u8 count, vec3 points[count], s16 skip
        return 2 + 12 * b[p + 1] + 2
    raise FormatError(f'opcode 0x{op:02x}')


def command_targets(b, p, base):
    """Branch targets (absolute offsets) and whether execution can fall through to the next command."""
    op = b[p]
    ln = command_length(b, p)
    if op == 0x00:
        return [], False
    if op == 0x08:
        return [p + 1 + struct.unpack_from('<b', b, p + 1)[0]], False
    if op == 0x09:
        return [p + 1 + struct.unpack_from('<h', b, p + 1)[0]], False
    if op in (0x06, 0x4D):
        n = b[p + 3]
        return [p + 4 + 2 * i + struct.unpack_from('<h', b, p + 4 + 2 * i)[0] for i in range(n)], True
    if op == 0x07:
        n = b[p + 0x11]
        return [p + 0x12 + 2 * i + struct.unpack_from('<h', b, p + 0x12 + 2 * i)[0] for i in range(n)], False
    if op == 0x0A:
        q = p + 2 + 12 * b[p + 1]
        return [q + struct.unpack_from('<h', b, q)[0]], True
    return [], True


def decode_commands(b, start, limit):
    """All reachable commands from start (follows every branch). Returns {offset: (op, length)} in order."""
    seen = {}
    work = [start]
    while work:
        p = work.pop()
        while True:
            if p in seen:
                break
            if not (0 <= p < limit):
                raise FormatError(f'command offset 0x{p:x} outside model set')
            ln = command_length(b, p)
            if p + ln > limit:
                raise FormatError('command runs past model set')
            seen[p] = (b[p], ln)
            targets, fall = command_targets(b, p, start)
            work.extend(targets)
            if not fall:
                break
            p += ln
    return dict(sorted(seen.items()))


# ---------------------------------------------------------------- VIF packets of a shape (FUN_0049d308)
class Packet:
    """One VIF packet = one VU1 batch (<= 64 vertices)."""
    __slots__ = ('offset', 'qwc', 'mat', 'tex', 'mem', 'fmt', 'unpacks', 'gif', 'nloop', 'strips', 'canon')

    def __init__(self):
        self.mem = {}       # (address) -> [x, y, z, w] raw 32-bit values (None = not written)
        self.fmt = {}       # address -> (vn, bits, usn) of the last unpack that wrote x
        self.unpacks = []   # (addr, components, bits, usn, num, mode, masked)
        self.gif = None
        self.nloop = 0
        self.strips = []


UNPACK_BITS = (32, 16, 8, 5)


def decode_packet(b, p, qwc, init_mask):
    """Emulate the VIF unpacks of one packet into a VU1 memory image (raw 32-bit words).

    init_mask = STMASK sent by FUN_0049d308 in the DMA tag before every packet: 0x3F3F3F3F when shape byte 9
    has bit 6 set, else 0xC0C0C0C0 (write X/Y/Z, protect W = the strip table)."""
    pk = Packet()
    end = p + qwc * 16
    mode = 0
    row = [0, 0, 0, 0]
    mask = init_mask
    row_set = False
    canon = bytearray()
    while p < end:
        code = struct.unpack_from('<I', b, p)[0]
        p += 4
        imm, num, cmd = code & 0xFFFF, (code >> 16) & 0xFF, (code >> 24) & 0x7F
        if cmd >= 0x60:
            vn, vl, masked = ((cmd >> 2) & 3) + 1, cmd & 3, (cmd >> 4) & 1
            bits = UNPACK_BITS[vl]
            if bits == 5:
                raise FormatError('V4-5 unpack')
            n = num or 256
            size = (vn * bits * n + 31) // 32 * 4
            if p + size > end:
                raise FormatError('unpack data past packet end')
            usn = (imm >> 14) & 1
            addr = imm & 0x3FF
            if mode != 0 and not row_set:
                raise FormatError('STMOD without STROW in packet')
            pk.unpacks.append((addr, vn, bits, usn, n, mode, masked))
            canon += struct.pack('<HBBBBHBB', addr, vn, bits, usn, mode, n, masked, 0)
            fmt_char = {32: 'I', 16: 'H', 8: 'B'}[bits]
            if bits != 32 and not usn:
                fmt_char = fmt_char.lower()
            vals = struct.unpack_from(f'<{vn * n}{fmt_char}', b, p)
            for i in range(n):
                a = addr + i
                slot = pk.mem.setdefault(a, [None, None, None, None])
                comps = vals[i * vn:(i + 1) * vn]
                if vn == 1:
                    comps = comps * 4
                    targets = range(4)
                else:
                    targets = range(vn)
                out = []
                for e in targets:
                    if masked:
                        m = (mask >> (e * 2)) & 3     # row 0 of STMASK (all four rows are equal in GT4 data)
                        if m == 3:
                            continue
                        if m != 0:
                            raise FormatError('unsupported STMASK mode')
                    v = comps[e] & 0xFFFFFFFF
                    if mode == 1:
                        v = (v + row[e]) & 0xFFFFFFFF
                    elif mode == 2:
                        v = (v + row[e]) & 0xFFFFFFFF
                        row[e] = v
                    slot[e] = v
                    out.append((e, v))
                if not masked or out and out[0][0] == 0:
                    pk.fmt[a] = (vn, bits, usn)
                for e, v in out:
                    canon += struct.pack('<BI', e, v)
            p += size
        elif cmd == 0x00:
            pass
        elif cmd == 0x05:
            mode = imm & 3
            if mode == 3:
                raise FormatError('STMOD 3')
        elif cmd == 0x20:
            mask = struct.unpack_from('<I', b, p)[0]
            p += 4
            if mask != 0x3F3F3F3F:
                raise FormatError(f'unexpected STMASK {mask:08x}')
        elif cmd == 0x30:
            row = list(struct.unpack_from('<4I', b, p))
            row_set = True
            p += 16
        elif cmd == 0x31:
            p += 16
        else:
            raise FormatError(f'unexpected VIF command 0x{cmd:02x}')
    gif = pk.mem.get(0xC0)
    if gif is None or None in gif[:3]:
        raise FormatError('packet without GIF tag at 0xC0')
    pk.gif = tuple(gif[:3])
    pk.nloop = gif[0] & 0x7FFF
    if pk.nloop == 0 or pk.nloop > 64:
        raise FormatError('bad NLOOP')
    # strip table: W of slots 0x40.. ; first = strip count, then 3 * (strip length - 2) per strip
    cnt_slot = pk.mem.get(0x40)
    if cnt_slot is None or cnt_slot[3] is None:
        raise FormatError('packet without strip table')
    ns = cnt_slot[3] & 0xFF
    strips = []
    for i in range(ns):
        s = pk.mem.get(0x41 + i)
        if s is None or s[3] is None or (s[3] & 0xFF) % 3:
            raise FormatError('bad strip table')
        strips.append((s[3] & 0xFF) // 3 + 2)
    if sum(strips) != pk.nloop:
        raise FormatError('strip lengths do not add up to NLOOP')
    pk.strips = strips
    canon += struct.pack('<3IH', *pk.gif, ns) + bytes(strips)
    for tri in strip_triangles(strips):
        canon += struct.pack('<3H', *tri)
    pk.canon = bytes(canon)
    return pk


def strip_triangles(strips):
    """Triangle list from consecutive strips; odd triangles swapped to keep a consistent winding."""
    tris = []
    s = 0
    for ln in strips:
        for k in range(ln - 2):
            a, c = s + k, s + k + 2
            tris.append((a, a + 1, c) if k % 2 == 0 else (a + 1, a, c))
        s += ln
    return tris


class Shape:
    def __init__(self, b, so, limit):
        if so + 0x10 > limit:
            raise FormatError('shape header outside set')
        (self.reloc_base, scale_bits, self.flags8, self.flags9, nd, self.total_verts,
         self.total_tris) = struct.unpack_from('<IIBBHHH', b, so)
        if self.reloc_base != 0:
            raise FormatError('shape stored base != 0')
        self.offset = so
        self.scale = f32(scale_bits)
        self.scale_bits = scale_bits
        self.packets = []
        for k in range(nd):
            off, qwc, fl = struct.unpack_from('<IHH', b, so + 16 + 8 * k)
            if so + off + qwc * 16 > limit:
                raise FormatError('VIF packet outside set')
            pk = decode_packet(b, so + off, qwc, 0x3F3F3F3F if self.flags9 & 0x40 else 0xC0C0C0C0)
            pk.offset, pk.qwc, pk.tex, pk.mat = so + off, qwc, fl & 0x1FF, fl >> 9
            self.packets.append(pk)
        if sum(p.nloop for p in self.packets) != self.total_verts:
            raise FormatError('shape vertex total mismatch')
        if sum(sum(ln - 2 for ln in p.strips) for p in self.packets) != self.total_tris:
            raise FormatError('shape triangle total mismatch')

    @property
    def vertex_type(self):
        return self.flags8 & 0x1F

    def canonical(self):
        return struct.pack('<IBBHH', self.scale_bits, self.flags8, self.flags9, self.total_verts,
                           self.total_tris) + b''.join(
            struct.pack('<HHI', p.tex, p.mat, len(p.canon)) + p.canon for p in self.packets)


def _attr(pk, addr, comps, kind, scale):
    """Interpret a VU slot as float or fixed point according to the unpack that wrote it."""
    slot = pk.mem.get(addr)
    fmt = pk.fmt.get(addr)
    if slot is None or fmt is None or any(slot[e] is None for e in range(comps)):
        return None
    vn, bits, usn = fmt
    vals = []
    for e in range(comps):
        v = slot[e]
        if bits == 32 and usn and not (kind == 'pos' and scale):
            vals.append(f32(v))
        else:
            iv = v - (1 << 32) if v & 0x80000000 else v
            if kind == 'pos':
                vals.append(iv * scale if scale else float(iv))
            elif kind == 'uv':
                vals.append(iv / 4096.0)
            elif kind == 'nrm':
                vals.append(iv / 127.0)
            else:
                vals.append(iv & 0xFF)
    return vals


def packet_vertices(pk, scale):
    """Semantic view of a packet: list of dicts with pos/uv/nrm/col (missing = None).

    Slots: 0x00.. positions (V3), 0x40.. UV (V2) or normal (V3, vertex type 2), 0x80.. normal (V3) or colour
    (V4-8). Packed 16/8-bit positions are multiplied by the shape scale (FUN_0049e548 folds it into the matrix);
    UV 16-bit /4096 and normal 8-bit /127 are inferred from data ranges (see mdls.md)."""
    out = []
    for i in range(pk.nloop):
        v = {'pos': _attr(pk, i, 3, 'pos', scale), 'uv': None, 'nrm': None, 'col': None}
        f1 = pk.fmt.get(0x40 + i)
        if f1 is not None:
            if f1[0] == 2:
                v['uv'] = _attr(pk, 0x40 + i, 2, 'uv', scale)
            elif f1[0] == 3:
                v['nrm'] = _attr(pk, 0x40 + i, 3, 'nrm', scale)
        f2 = pk.fmt.get(0x80 + i)
        if f2 is not None:
            if f2[0] == 3:
                v['nrm'] = _attr(pk, 0x80 + i, 3, 'nrm', scale)
            elif f2[0] == 4:
                v['col'] = _attr(pk, 0x80 + i, 4, 'col', scale)
        out.append(v)
    return out


# ---------------------------------------------------------------- model set
class Model:
    def __init__(self, b, base, mo, limit):
        (self.unk0, nbounds, self.unk2, self.unk3, p_bounds, self.radius, ox, oy, oz, p_cmds, self.vm0,
         self.vm1, self.vm2) = struct.unpack_from('<BBBBIffffIiii', b, mo)
        self.origin = (ox, oy, oz)
        self.bounds = [struct.unpack_from('<3f', b, base + p_bounds + 12 * i) for i in range(nbounds)] \
            if p_bounds else []
        self.cmd_offset = p_cmds
        self.commands = decode_commands(b, base + p_cmds, limit) if p_cmds else {}


class ModelSet:
    """MDLS located at `offset` in `data`. All pointer fields are offsets from the MDLS start."""

    def __init__(self, data, offset=0, decode_shapes=True):
        b = data
        o = offset
        self.data, self.base = b, o
        if len(b) - o < 0x80 or bytes(b[o:o + 4]) != MAGIC:
            raise FormatError('not an MDLS')
        h = struct.unpack_from('<4sIIII BB HHHHH HHHHHH BBH 6s h 18I', b, o)
        (_, self.reloc_info, self.reloc_size, self.reloc_base, self.size, self.unk14, self.instance_flags,
         n_models, n_shapes, n_mats, n_texsets, n_texlists, self.n_out_regs, self.n_unk_regs,
         self.n_host_methods, self.n_externals, self.n_out_reg_infos, self.n_symbols, self.n_variations,
         self.cur_variation, self.n_bind_matrices, self.unk30, self.instance_size) = h[:23]
        ptrs = h[23:]
        (self.p_models, self.p_shapes, self.p_mats, self.p_texsets, self.p_bind, self.p_host, self.p_ext,
         self.p_outreg, self.p_symbols, self.p_vm, self.p_variations, self.p_64, self.p_params, self.p_6c,
         self.p_70, self.p_74, self.p_78, self.p_instance) = ptrs
        if self.reloc_base != 0:
            raise FormatError('MDLS stored relocation base != 0')
        limit = o + self.size
        if self.size > len(b) - o:
            raise FormatError('MDLS size past end of data')
        self.limit = limit

        def chk(p, n, what):
            if p and o + p + n > limit:
                raise FormatError(f'{what} outside MDLS')
        chk(self.p_models, 0x28 * n_models, 'models')
        chk(self.p_shapes, 4 * n_shapes, 'shape table')
        chk(self.p_mats, 0x50 * n_mats, 'materials')
        chk(self.p_texsets, 4 * n_texlists, 'texture set table')
        self.materials = [struct.unpack_from('<16f f I f f', b, o + self.p_mats + 0x50 * i) for i in range(n_mats)] \
            if self.p_mats else []
        self.variations = []
        if self.p_variations:
            chk(self.p_variations, 4 * self.n_variations, 'variation table')
            for i in range(self.n_variations):
                q = struct.unpack_from('<I', b, o + self.p_variations + 4 * i)[0]
                chk(q, 0x50 * n_mats, 'variation materials')
                self.variations.append([struct.unpack_from('<16f f I f f', b, o + q + 0x50 * k)
                                        for k in range(n_mats)])
        self.models = [Model(b, o, o + self.p_models + 0x28 * i, limit) for i in range(n_models)]
        self.shape_offsets = [struct.unpack_from('<I', b, o + self.p_shapes + 4 * i)[0] for i in range(n_shapes)]
        self.shapes = [Shape(b, o + so, limit) for so in self.shape_offsets] if decode_shapes else None
        self.texsets = []   # [list][index] -> Tex1 or None
        for i in range(n_texlists):
            lo = struct.unpack_from('<I', b, o + self.p_texsets + 4 * i)[0]
            chk(lo, 4 * n_texsets, 'texture list')
            row = []
            for j in range(n_texsets):
                to = struct.unpack_from('<I', b, o + lo + 4 * j)[0]
                row.append(gt4_tex1.Tex1(b, o + to) if to else None)
            self.texsets.append(row)
        self.params = self._params()

    def _params(self):
        """Tagged parameter list at +0x68 (searched by FUN_00454b08): u32 (id << 8 | n) then n words
        (n == 0xFF: one word), terminated by a word whose upper 24 bits are 0."""
        out = {}
        if not self.p_params:
            return out
        p = self.base + self.p_params
        while p + 4 <= self.limit:
            w = struct.unpack_from('<I', self.data, p)[0]
            if (w & 0xFFFFFF00) == 0:
                break
            n = w & 0xFF
            cnt = 1 if n == 0xFF else n
            out[w >> 8] = struct.unpack_from(f'<{cnt}I', self.data, p + 4) if cnt else ()
            p += 8 if n == 0xFF else 4 + 4 * n
        return out

    def canonical_geometry(self):
        return b''.join(s.canonical() for s in self.shapes)


# ---------------------------------------------------------------- static draw list
def draw_list(ms, model_index, lod=0, callbacks=None, vm_regs=None, texlist=0, _depth=0, _matrix=None):
    """Walk a model's command stream like FUN_00455708 with fixed choices: every bbox test passes, lod_select
    takes entry `lod`, callback_branch / vm_branch take callbacks[id] / vm_regs[reg] (default 0).
    Returns list of draws: dict(shape, texset, ext_tex, state...)."""
    if _matrix is None:_matrix={'m':[float(i%5==0) for i in range(16)],'stack':[],'touched':False}
    callbacks = callbacks or {}
    vm_regs = vm_regs or {}
    b = ms.data
    m = ms.models[model_index]
    if not m.cmd_offset:
        return []
    p = ms.base + m.cmd_offset
    state = {'texset': None, 'blend': None, 'alpha_func': None, 'alpha_test': True, 'depth_mask': True,
             'cull': None, 'ext_tex': None, 'color_mask': None, 'alpha_fail': 0}
    draws = []
    steps = 0
    while True:
        steps += 1
        if steps > 100000:
            raise FormatError('command walk does not terminate')
        op = b[p]
        ln = command_length(b, p)
        nxt = p + ln
        if op == 0x00:
            break
        elif op in (0x02, 0x03):
            idx = b[p + 1] if op == 0x02 else struct.unpack_from('<H', b, p + 1)[0]
            if _depth < 8 and idx < len(ms.models):
                draws += draw_list(ms, idx, lod, callbacks, vm_regs, texlist, _depth + 1, _matrix)
        elif op in (0x04, 0x05, 0x35):
            idx = b[p + 1] if op == 0x04 else struct.unpack_from('<H', b, p + 1)[0]
            if idx >= len(ms.shape_offsets):
                raise FormatError('shape index out of range')
            draws.append(dict(state, shape=idx, model=model_index, matrix=tuple(_matrix['m']) if _matrix['touched'] else None))
        elif op in (0x06, 0x4D):
            key = struct.unpack_from('<H', b, p + 1)[0]
            n = b[p + 3]
            val = (callbacks if op == 0x06 else vm_regs).get(key, 0)
            if 0 <= val < n:
                q = p + 4 + 2 * val
                nxt = q + struct.unpack_from('<h', b, q)[0]
        elif op == 0x07:
            n = b[p + 0x11]
            q = p + 0x12 + 2 * min(lod, n - 1)
            nxt = q + struct.unpack_from('<h', b, q)[0]
        elif op == 0x08:
            nxt = p + 1 + struct.unpack_from('<b', b, p + 1)[0]
        elif op == 0x09:
            nxt = p + 1 + struct.unpack_from('<h', b, p + 1)[0]
        elif op == 0x0c:
            _matrix['stack'].append(_matrix['m'][:])
        elif op == 0x0d:
            if _matrix['stack']:_matrix['m']=_matrix['stack'].pop()
        elif op in (0x0f,0x10,0x11,0x12,0x14,0x15,0x16):
            # Row-vector convention from Vu0MatMultiply / Translate / Scale.
            import math
            m=_matrix['m'];g=[float(i%5==0) for i in range(16)]
            if op in (0x0f,0x10):g=list(struct.unpack_from('<16f',b,p+1))
            elif op==0x11:g[12:15]=struct.unpack_from('<3f',b,p+1)
            elif op==0x12:g[0],g[5],g[10]=struct.unpack_from('<3f',b,p+1)
            else:
                a=math.radians(struct.unpack_from('<f',b,p+1)[0]);co,si=math.cos(a),math.sin(a)
                if op==0x14:g[5],g[6],g[9],g[10]=co,si,-si,co
                elif op==0x15:g[0],g[2],g[8],g[10]=co,-si,si,co
                else:g[0],g[1],g[4],g[5]=co,si,-si,co
            _matrix['m']=g if op==0x0f else [sum(g[row*4+k]*m[k*4+col] for k in range(4)) for row in range(4) for col in range(4)]
            _matrix['touched']=True
        elif op in (0x2B, 0x2C):
            idx = b[p + 1] if op == 0x2B else struct.unpack_from('<H', b, p + 1)[0]
            tl = min(texlist, len(ms.texsets) - 1)
            state['texset'] = idx if ms.texsets and idx < len(ms.texsets[tl]) else None
        elif op == 0x29:
            state['ext_tex'] = b[p + 1]
        elif op == 0x20:
            state['blend'] = (b[p + 1], b[p + 2])
        elif op == 0x1C:
            state['alpha_func'] = (b[p + 1], b[p + 2])
        elif op == 0x1A:
            state['alpha_test'] = True
        elif op == 0x1B:
            state['alpha_test'] = False
        elif op == 0x25:
            state['depth_mask'] = False
        elif op == 0x26:
            state['depth_mask'] = True
        elif op == 0x2D:
            state['cull'] = True
        elif op == 0x2E:
            state['cull'] = False
        elif op == 0x2F:
            state['alpha_fail'] = b[p + 1]
        elif op == 0x24:
            state['color_mask'] = struct.unpack_from('<I', b, p + 1)[0]
        p = nxt
    return draws


# ---------------------------------------------------------------- OBJ export
def export_obj(ms, out_dir, name, model_index=0, lod=0, callbacks=None, texlist=0, variant=0, draws=None):
    """Write <name>.obj/.mtl + textures/<set>_<tex>.png for one model. Returns stats dict."""
    out_dir = Path(out_dir)
    tex_dir = out_dir / 'textures'
    tex_dir.mkdir(parents=True, exist_ok=True)
    if draws is None:
        draws = draw_list(ms, model_index, lod, callbacks, texlist=texlist)
    obj = [f'# GT4 MDLS export (gt4_mdls.py), model {model_index}, lod {lod}', f'mtllib {name}.mtl']
    mtl = []
    materials = {}
    gs_cache = {}
    vbase = 1
    ntri = 0
    tl = min(texlist, len(ms.texsets) - 1) if ms.texsets else -1
    bound = None      # texture bound by FUN_0049cea0: descriptor index 0 keeps the previous binding
    last_set = None
    for d in draws:
        shape = ms.shapes[d['shape']]
        if d['texset'] != last_set:
            last_set = d['texset']     # tex_set resets the cached index (FUN_0049ce88), binding persists
        for pi, pk in enumerate(shape.packets):
            if pk.tex == 0x1FF:
                bound = None           # external texture (cmd 0x29 index into a runtime table)
            elif pk.tex != 0 and d['texset'] is not None:
                bound = (d['texset'], pk.tex - 1)
            textured = (pk.gif[1] >> 15) & 0x10   # PRIM.TME from the GIF tag in the packet header
            key = bound if textured else None
            mname = f'set{key[0]}_tex{key[1]}' if key else 'untextured'
            if mname not in materials:
                materials[mname] = key
                mtl.append(f'newmtl {mname}')
                mtl.append('Kd 1 1 1')
                if key:
                    ts = ms.texsets[tl][key[0]]
                    if ts is not None and key[1] < len(ts.textures):
                        if key[0] not in gs_cache:
                            gs_cache[key[0]] = ts.build_gs()
                        w, h, px = gt4_tex1.decode_texture(gs_cache[key[0]], ts.variant_tex0(key[1], variant))
                        fn = f'{name}_{mname}.png'
                        (tex_dir / fn).write_bytes(gt4_tex1.png_bytes(w, h, px))
                        mtl.append(f'map_Kd textures/{fn}')
                        mtl.append(f'map_d textures/{fn}')
                mtl.append('')
            verts = packet_vertices(pk, shape.scale)
            if any(v['pos'] is None for v in verts):
                continue
            obj.append(f'o shape{d["shape"]}_p{pi}')
            obj.append(f'usemtl {mname}')
            for v in verts:
                x, y, z = v['pos']
                if v['col']:
                    r, g, bb, a = v['col']
                    obj.append(f'v {x:.6f} {y:.6f} {z:.6f} {min(r, 128) / 128:.4f} {min(g, 128) / 128:.4f} '
                               f'{min(bb, 128) / 128:.4f}')
                else:
                    obj.append(f'v {x:.6f} {y:.6f} {z:.6f}')
            has_uv = all(v['uv'] for v in verts)
            has_n = all(v['nrm'] for v in verts)
            for v in verts:
                if has_uv:
                    obj.append(f'vt {v["uv"][0]:.6f} {1.0 - v["uv"][1]:.6f}')
            for v in verts:
                if has_n:
                    nx, ny, nz = v['nrm']
                    ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                    obj.append(f'vn {nx / ln:.5f} {ny / ln:.5f} {nz / ln:.5f}')
            for a, bq, c in strip_triangles(pk.strips):
                ia, ib, ic = vbase + a, vbase + bq, vbase + c
                if has_uv and has_n:
                    obj.append(f'f {ia}/{ia}/{ia} {ib}/{ib}/{ib} {ic}/{ic}/{ic}')
                elif has_uv:
                    obj.append(f'f {ia}/{ia} {ib}/{ib} {ic}/{ic}')
                elif has_n:
                    obj.append(f'f {ia}//{ia} {ib}//{ib} {ic}//{ic}')
                else:
                    obj.append(f'f {ia} {ib} {ic}')
                ntri += 1
            vbase += len(verts)
    # vt/vn indices above assume one vt/vn per vertex; packets lacking UV or normals still advance vbase,
    # so keep the counts aligned by emitting placeholders where needed.
    _align_obj(obj)
    (out_dir / f'{name}.obj').write_text('\n'.join(obj) + '\n')
    (out_dir / f'{name}.mtl').write_text('\n'.join(mtl) + '\n')
    return {'triangles': ntri, 'draws': len(draws), 'materials': len(materials)}


def _align_obj(lines):
    """Insert placeholder vt/vn lines so every v has a vt and vn at the same index."""
    out = []
    pending_v = 0
    nv = nt = nn = 0
    for ln in lines:
        if ln.startswith('o '):
            while nt < nv:
                out.append('vt 0 0')
                nt += 1
            while nn < nv:
                out.append('vn 0 1 0')
                nn += 1
        if ln.startswith('v '):
            nv += 1
        elif ln.startswith('vt '):
            nt += 1
        elif ln.startswith('vn '):
            nn += 1
        out.append(ln)
    del pending_v
    lines[:] = out


def describe(ms):
    lines = [f'MDLS size=0x{ms.size:x} models={len(ms.models)} shapes={len(ms.shape_offsets)} '
             f'materials={len(ms.materials)} texlists={len(ms.texsets)}x{len(ms.texsets[0]) if ms.texsets else 0} '
             f'variations={ms.n_variations} bind_matrices={ms.n_bind_matrices} params={sorted(hex(k) for k in ms.params)}']
    for i, m in enumerate(ms.models):
        ops = {}
        for op, _ in m.commands.values():
            ops[op] = ops.get(op, 0) + 1
        lines.append(f'  model{i}: radius={m.radius:.3f} origin=({m.origin[0]:.3f},{m.origin[1]:.3f},'
                     f'{m.origin[2]:.3f}) bounds={len(m.bounds)} commands={len(m.commands)} vm=({m.vm0},{m.vm1},{m.vm2}) '
                     f'ops={{{", ".join(f"{NAMES.get(k, hex(k))}:{v}" for k, v in sorted(ops.items()))}}}')
    if ms.shapes:
        tv = sum(s.total_verts for s in ms.shapes)
        tt = sum(s.total_tris for s in ms.shapes)
        lines.append(f'  geometry: {tv} vertices, {tt} triangles, '
                     f'{sum(len(s.packets) for s in ms.shapes)} packets')
    return '\n'.join(lines)


def print_commands(ms, model_index):
    b = ms.data
    m = ms.models[model_index]
    for p, (op, ln) in m.commands.items():
        arg = bytes(b[p + 1:p + ln]).hex()
        print(f'  {p - ms.base:06x}: {op:02x} {NAMES.get(op, "?"):<22} {arg[:64]}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['info', 'cmds', 'obj', 'digest'])
    ap.add_argument('file')
    ap.add_argument('--offset', type=lambda s: int(s, 0), default=0)
    ap.add_argument('--model', type=int, default=0)
    ap.add_argument('--lod', type=int, default=0)
    ap.add_argument('--out', default='work/exports/mdls')
    a = ap.parse_args()
    data = Path(a.file).read_bytes()
    ms = ModelSet(data, a.offset)
    if a.command == 'info':
        print(describe(ms))
    elif a.command == 'cmds':
        print_commands(ms, a.model)
    elif a.command == 'digest':
        print(hashlib.sha256(ms.canonical_geometry()).hexdigest())
    else:
        name = f'{Path(a.file).name}_m{a.model}'
        print(export_obj(ms, a.out, name, a.model, a.lod))


if __name__ == '__main__':
    main()


# ---------------------------------------------------------------- software preview (visual check only)
def collect_triangles(ms, draws, texlist=0, variant=0):
    """World-space textured triangles of a draw list: list of (p0, p1, p2, uv0, uv1, uv2, tex_key)."""
    tl = min(texlist, len(ms.texsets) - 1) if ms.texsets else -1
    textures = {}
    gs_cache = {}
    tris = []
    bound = None
    for d in draws:
        shape = ms.shapes[d['shape']]
        for pk in shape.packets:
            if pk.tex == 0x1FF:
                bound = None
            elif pk.tex != 0 and d['texset'] is not None:
                bound = (d['texset'], pk.tex - 1)
            key = bound if (pk.gif[1] >> 15) & 0x10 else None
            if key and key not in textures:
                ts = ms.texsets[tl][key[0]]
                if ts is None or key[1] >= len(ts.textures):
                    key = None
                else:
                    if key[0] not in gs_cache:
                        gs_cache[key[0]] = ts.build_gs()
                    textures[key] = gt4_tex1.decode_texture(gs_cache[key[0]], ts.variant_tex0(key[1], variant))
            verts = packet_vertices(pk, shape.scale)
            if any(v['pos'] is None for v in verts):
                continue
            blend = d.get('blend')
            for a, bq, c in strip_triangles(pk.strips):
                tris.append((verts[a], verts[bq], verts[c], key, blend))
    return tris, textures


def render_preview(tris, textures, path, width=640, height=400, yaw=-35.0, pitch=18.0):
    """Orthographic z-buffered textured rasterizer -> PNG (no dependencies; for eyeballing exports)."""
    cy, sy = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    cp, sp = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))

    def xf(p):
        x, y, z = p
        x, z = x * cy + z * sy, -x * sy + z * cy
        y, z = y * cp - z * sp, y * sp + z * cp
        return x, y, z
    pts = [[xf(v['pos']) for v in t[:3]] for t in tris]
    if not pts:
        raise FormatError('nothing to render')
    xs = [p[0] for t in pts for p in t]
    ys = [p[1] for t in pts for p in t]
    s = 0.92 * min(width / (max(xs) - min(xs) or 1), height / (max(ys) - min(ys) or 1))
    cx, cyy = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    zbuf = [-1e30] * (width * height)
    img = [0x40404040] * (width * height)
    light = (0.4, 0.8, 0.45)
    for t, p in zip(tris, pts):
        sx = [(q[0] - cx) * s + width / 2 for q in p]
        syy = [height / 2 - (q[1] - cyy) * s for q in p]
        sz = [q[2] for q in p]
        area = (sx[1] - sx[0]) * (syy[2] - syy[0]) - (sx[2] - sx[0]) * (syy[1] - syy[0])
        if abs(area) < 1e-9:
            continue
        # flat shade from the world-space face normal (two-sided)
        a, b, c = (v['pos'] for v in t[:3])
        u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        w = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
        n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
        ln = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2) or 1
        shade = 0.45 + 0.55 * abs(n[0] * light[0] + n[1] * light[1] + n[2] * light[2]) / ln
        tex = textures.get(t[3])
        uvs = [v['uv'] or (0.0, 0.0) for v in t[:3]]
        cols = [v['col'] for v in t[:3]]
        x0, x1 = max(0, int(min(sx))), min(width - 1, int(max(sx)) + 1)
        y0, y1 = max(0, int(min(syy))), min(height - 1, int(max(syy)) + 1)
        for yy in range(y0, y1 + 1):
            py = yy + 0.5
            for xx in range(x0, x1 + 1):
                px = xx + 0.5
                w0 = ((sx[1] - px) * (syy[2] - py) - (sx[2] - px) * (syy[1] - py)) / area
                w1 = ((sx[2] - px) * (syy[0] - py) - (sx[0] - px) * (syy[2] - py)) / area
                w2 = 1 - w0 - w1
                if w0 < 0 or w1 < 0 or w2 < 0:
                    continue
                z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2]
                i = yy * width + xx
                if z <= zbuf[i]:
                    continue
                if tex:
                    tw, th, tp = tex
                    uu = w0 * uvs[0][0] + w1 * uvs[1][0] + w2 * uvs[2][0]
                    vv = w0 * uvs[0][1] + w1 * uvs[1][1] + w2 * uvs[2][1]
                    texel = tp[(int(vv * th) % th) * tw + int(uu * tw) % tw]
                    if (texel >> 24) < 0x20:        # alpha test like ModelSet2::begin (GEQUAL 0x20)
                        continue
                    r, g, bb = texel & 255, (texel >> 8) & 255, (texel >> 16) & 255
                else:
                    r = g = bb = 200
                if cols[0]:
                    r = min(255, r * cols[0][0] // 128)
                    g = min(255, g * cols[0][1] // 128)
                    bb = min(255, bb * cols[0][2] // 128)
                zbuf[i] = z
                img[i] = (int(r * shade)) | (int(g * shade) << 8) | (int(bb * shade) << 16) | (0x80 << 24)
    Path(path).write_bytes(gt4_tex1.png_bytes(width, height, img))
