"""GT4 'Tex1' texture sets (PS2 GS textures) -> RGBA texels / PNG.

Format, code addresses and evidence: docs/formats/tex1.md. Summary:
- Tex1 = header + table of 0x28-byte "pglu textures" (raw 64-bit GS registers TEX0, TEX1, MIPTBP1, MIPTBP2,
  CLAMP) + table of 12-byte GS transfers {u32 data offset, u16 BP, u8 BW, u8 PSM, u16 W, u16 H} + optional
  CLUT patch sets (colour variants). Loader/relocation FUN_00498b28, TBP/CBP rebasing FUN_00498828, upload
  FUN_00499508 (one host->local GS transfer per entry at DBP=BP, DBW=BW, DPSM=PSM, rectangle (0,0,W,H)).
- Textures are read back through TEX0 exactly like the GS does: we emulate GS local memory (4 MB) with the
  hardware swizzle of PSMCT32/24/16 and PSMT8/T4, replay the transfers, then sample TEX0 (TBP0/TBW/PSM/TW/TH)
  and resolve CLUTs the way the texture-bind code FUN_0049cc48 does (CSM1; when CLD!=0 and CSA!=0 the game
  loads a 256-entry T8 CLUT from CBP and lets CSA select 16 entries).

Canonical texel output (used for the C++/Python agreement check): full 2^TW x 2^TH image, row-major, 4 bytes
per texel R,G,B,A with the raw GS alpha (0x80 = 1.0). PNG output rescales alpha to 0..255.

Usage:
  python scripts/gt4_tex1.py decode <file> [--offset N] [--out work/exports/tex]
  python scripts/gt4_tex1.py info <file> [--offset N]
Batch checks over the whole volume live in scripts/gt4_car4.py (batch / digest).
No third-party dependencies (PNG is written with zlib).
"""
import argparse
import array
import operator
import struct
import sys
import zlib
from pathlib import Path

MAGIC = b'Tex1'
GS_MEM_BYTES = 4 * 1024 * 1024

PSMCT32, PSMCT24, PSMCT16, PSMCT16S = 0x00, 0x01, 0x02, 0x0A
PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH = 0x13, 0x14, 0x1B, 0x24, 0x2C
PSM_NAMES = {0: 'PSMCT32', 1: 'PSMCT24', 2: 'PSMCT16', 0x0A: 'PSMCT16S', 0x13: 'PSMT8', 0x14: 'PSMT4'}


class FormatError(ValueError):
    pass


# ---------------------------------------------------------------- GS swizzle (GS User's Manual, local memory)
def _col32(x, y):
    """Word index of pixel (x 0..7, y 0..1) inside one 8x2 PSMCT32 column."""
    return (x & 1) | ((y & 1) << 1) | (((x >> 1) & 1) << 2) | ((x >> 2) << 3)


def _block32(bx, by):
    """Block number inside a PSMCT32/PSMT8 page (8 x 4 blocks)."""
    return (bx & 1) | ((by & 1) << 1) | (((bx >> 1) & 1) << 2) | (((by >> 1) & 1) << 3) | ((bx >> 2) << 4)


def _block16(bx, by):
    """Block number inside a PSMCT16/PSMT4 page (4 x 8 blocks)."""
    return (by & 1) | ((bx & 1) << 1) | (((by >> 1) & 1) << 2) | (((bx >> 1) & 1) << 3) | ((by >> 2) << 4)


def _elem_in_block(psm, x, y):
    if psm in (PSMCT32, PSMCT24):            # block 8x8, 4 columns of 8x2, unit = word
        return 16 * (y >> 1) + _col32(x, y)
    if psm in (PSMCT16, PSMCT16S):           # block 16x8, unit = halfword
        return 32 * (y >> 1) + 2 * _col32(x & 7, y) + (x >> 3)
    c, r = y >> 2, y & 3                     # PSMT8: block 16x16 (unit byte), PSMT4: 32x16 (unit nibble)
    rot = ((r >> 1) ^ (c & 1)) << 2
    word = _col32((x & 7) ^ rot, r & 1)
    sub = (x >> 3) * 2 + (r >> 1)
    if psm == PSMT8:
        return c * 64 + word * 4 + sub
    return c * 128 + word * 8 + sub


# per PSM: (page width, page height, block width, block height, elements per block, block function)
_GEOM = {
    PSMCT32: (64, 32, 8, 8, 64, _block32),
    PSMCT24: (64, 32, 8, 8, 64, _block32),
    PSMCT16: (64, 64, 16, 8, 128, _block16),
    PSMT8: (128, 64, 16, 16, 256, _block32),
    PSMT4: (128, 128, 32, 16, 512, _block16),
}
_PAGE_TABLE = {}


def _page_table(psm):
    """Element offset inside a page for every (x, y) of the page: list of rows."""
    if psm not in _PAGE_TABLE:
        pw, ph, bw_, bh, epb, blockf = _GEOM[psm]
        rows = []
        for y in range(ph):
            row = []
            for x in range(pw):
                row.append(blockf(x // bw_, y // bh) * epb + _elem_in_block(psm, x % bw_, y % bh))
            rows.append(row)
        _PAGE_TABLE[psm] = rows
    return _PAGE_TABLE[psm]


def _norm_psm(psm):
    if psm == PSMCT16S:
        raise FormatError('PSMCT16S not supported')
    if psm not in _GEOM:
        raise FormatError(f'unsupported PSM 0x{psm:02x}')
    return psm


_ADDR_CACHE = {}


def element_addresses(psm, bw, w, h):
    """Element addresses (relative to BP*elements_per_block) of a w x h rectangle at (0,0), row-major.

    Unit: word (CT32/24), halfword (CT16), byte (T8), nibble (T4). Pages per row = BW for CT formats and BW/2 for
    T8/T4 (their pages are 128 pixels wide while BW counts 64-pixel units)."""
    key = (psm, bw, w, h)
    if key in _ADDR_CACHE:
        return _ADDR_CACHE[key]
    pw, ph, _, _, epb, _ = _GEOM[psm]
    page_elems = epb * 32
    pages_per_row = bw if psm in (PSMCT32, PSMCT24, PSMCT16) else bw >> 1
    if pages_per_row == 0:
        pages_per_row = 1          # BW=1 with T8/T4 (never used for textures in GT4 data; transfers use CT32)
    table = _page_table(psm)
    out = []
    for y in range(h):
        trow = table[y % ph]
        prow = (y // ph) * pages_per_row
        if w <= pw:
            out.extend(trow[:w] if prow == 0 else [prow * page_elems + t for t in trow[:w]])
        else:
            for px in range(0, w, pw):
                base = (prow + px // pw) * page_elems
                seg = trow[:min(pw, w - px)]
                out.extend(seg if base == 0 else [base + t for t in seg])
    if len(_ADDR_CACHE) > 4096:
        _ADDR_CACHE.clear()
    _ADDR_CACHE[key] = out
    return out


class GSMemory:
    """4 MB GS local memory with host->local transfers and texture reads (no wrap-around beyond 4 MB)."""

    def __init__(self):
        self.mem = bytearray(GS_MEM_BYTES)
        self.words = memoryview(self.mem).cast('I')
        self.halves = memoryview(self.mem).cast('H')

    def _check(self, base, addrs, limit, what):
        if addrs and base + max(addrs) >= limit:
            raise FormatError(f'{what} outside GS memory')

    def upload(self, psm, bp, bw, w, h, data):
        """Host->local transfer at (0,0) of a w x h rectangle (linear pixels, GS transfer byte order)."""
        psm = _norm_psm(psm)
        n = w * h
        addrs = element_addresses(psm, bw, w, h)
        epb = _GEOM[psm][4]
        base = bp * epb
        if psm == PSMCT32:
            self._check(base, addrs, len(self.words), 'transfer')
            vals = struct.unpack_from(f'<{n}I', data, 0)
            wv = self.words
            for a, v in zip(addrs, vals):
                wv[base + a] = v
        elif psm == PSMCT24:
            self._check(base, addrs, len(self.words), 'transfer')
            m = self.mem
            for i, a in enumerate(addrs):
                o = (base + a) * 4
                m[o:o + 3] = data[i * 3:i * 3 + 3]
        elif psm == PSMCT16:
            self._check(base, addrs, len(self.halves), 'transfer')
            vals = struct.unpack_from(f'<{n}H', data, 0)
            hv = self.halves
            for a, v in zip(addrs, vals):
                hv[base + a] = v
        elif psm == PSMT8:
            self._check(base, addrs, len(self.mem), 'transfer')
            m = self.mem
            for a, v in zip(addrs, data[:n]):
                m[base + a] = v
        else:  # PSMT4, pixel i = nibble (i & 1) of byte i >> 1, low nibble first
            self._check(base, addrs, len(self.mem) * 2, 'transfer')
            m = self.mem
            for i, a in enumerate(addrs):
                v = (data[i >> 1] >> ((i & 1) * 4)) & 15
                o = base + a
                if o & 1:
                    m[o >> 1] = (m[o >> 1] & 0x0F) | (v << 4)
                else:
                    m[o >> 1] = (m[o >> 1] & 0xF0) | v

    def read(self, psm, bp, bw, w, h):
        """Read a w x h rectangle; returns list of raw elements (u32 / u16 / index)."""
        psm = _norm_psm(psm)
        addrs = element_addresses(psm, bw, w, h)
        base = bp * _GEOM[psm][4]
        if psm in (PSMCT32, PSMCT24):
            self._check(base, addrs, len(self.words), 'texture')
            src = self.words[base:]
        elif psm == PSMCT16:
            self._check(base, addrs, len(self.halves), 'texture')
            src = self.halves[base:]
        elif psm == PSMT8:
            self._check(base, addrs, len(self.mem), 'texture')
            src = memoryview(self.mem)[base:]
        else:
            self._check(base, addrs, len(self.mem) * 2, 'texture')
            m = self.mem
            return [(m[(base + a) >> 1] >> (((base + a) & 1) * 4)) & 15 for a in addrs]
        if len(addrs) == 1:
            return [src[addrs[0]]]
        return list(operator.itemgetter(*addrs)(src))


def ct16_to_rgba(c):
    """PSMCT16 -> 32-bit texel as the GS expands it (TEXA.AEM=0, TA0=0, TA1=0x80 assumed; see tex1.md)."""
    r = (c & 31) << 3
    g = ((c >> 5) & 31) << 3
    b = ((c >> 10) & 31) << 3
    a = 0x80 if c & 0x8000 else 0
    return r | (g << 8) | (b << 16) | (a << 24)


def clut256(gs, cbp, cpsm):
    """256-entry CLUT as loaded for PSMT8, CSM1: entry e comes from (x, y) = e' & 15, e' >> 4 of a 16x16
    CPSM rectangle at CBP (buffer width 1), with e' = e with bits 3 and 4 swapped."""
    if cpsm == PSMCT32:
        img = gs.read(PSMCT32, cbp, 1, 16, 16)
    elif cpsm == PSMCT16:
        img = [ct16_to_rgba(c) for c in gs.read(PSMCT16, cbp, 1, 16, 16)]
    else:
        raise FormatError(f'unsupported CLUT format 0x{cpsm:x}')
    out = [0] * 256
    for e in range(256):
        s = (e & 0xE7) | ((e & 0x08) << 1) | ((e & 0x10) >> 1)
        out[e] = img[s]
    return out


# ---------------------------------------------------------------- Tex1 container
def tex0_fields(t0):
    return {
        'tbp0': t0 & 0x3FFF, 'tbw': (t0 >> 14) & 0x3F, 'psm': (t0 >> 20) & 0x3F, 'tw': (t0 >> 26) & 0xF,
        'th': (t0 >> 30) & 0xF, 'tcc': (t0 >> 34) & 1, 'tfx': (t0 >> 35) & 3, 'cbp': (t0 >> 37) & 0x3FFF,
        'cpsm': (t0 >> 51) & 0xF, 'csm': (t0 >> 55) & 1, 'csa': (t0 >> 56) & 0x1F, 'cld': (t0 >> 61) & 7,
    }


def clamp_fields(c):
    return {'wms': c & 3, 'wmt': (c >> 2) & 3, 'minu': (c >> 4) & 0x3FF, 'maxu': (c >> 14) & 0x3FF,
            'minv': (c >> 24) & 0x3FF, 'maxv': (c >> 34) & 0x3FF}


class Tex1:
    """Parsed Tex1 texture set located at `offset` inside `data` (bytes-like)."""

    def __init__(self, data, offset=0):
        b = data
        o = offset
        if len(b) - o < 0x30 or bytes(b[o:o + 4]) != MAGIC:
            raise FormatError('not a Tex1')
        (_, self.reloc_base, self.unk08, self.size, self.base_tbp, self.total_blocks, ntex, ntr,
         p_tex, p_tr, p_clut, self.p_anim, self.unk28, self.unk2c) = struct.unpack_from('<4sIII hHHHIIIIII', b, o)
        if self.reloc_base != 0:
            raise FormatError('Tex1 stored relocation base != 0')
        if self.size > len(b) - o:
            raise FormatError('Tex1 size out of range')
        if self.size < 0x30 and (ntex or ntr or p_clut):
            raise FormatError('Tex1 size too small for its tables')
        end = o + self.size     # size 0 = empty set (no textures, no transfers; seen inside MDLS)
        self.textures = []
        for i in range(ntex):
            p = o + p_tex + i * 0x28
            if p + 0x28 > end:
                raise FormatError('pglu texture table outside set')
            regs = struct.unpack_from('<5Q', b, p)
            self.textures.append({'tex0': regs[0], 'tex1': regs[1], 'miptbp1': regs[2], 'miptbp2': regs[3],
                                  'clamp': regs[4]})
        self.transfers = []
        for i in range(ntr):
            p = o + p_tr + i * 12
            if p + 12 > end:
                raise FormatError('transfer table outside set')
            doff, bp, bw, psm, w, h = struct.unpack_from('<IHBBHH', b, p)
            nbytes = transfer_bytes(psm, w, h)
            if doff + nbytes > self.size:
                raise FormatError(f'transfer {i} data outside set')
            self.transfers.append({'offset': doff, 'bp': bp, 'bw': bw, 'psm': psm, 'w': w, 'h': h,
                                   'data': bytes(b[o + doff:o + doff + nbytes])})
        # CLUT patch sets: u32 count, u32 offsets[count]; each set: u32 n (low 16 bits), u32 entries[n]
        # entry: CSA bits 0-4, CBP (relative to base TBP) bits 5-18, CPSM bits 19-22, texture index bits 23-31
        # (applied by FUN_00498ca0, called from ModelSet2::setColor FUN_004551d0).
        self.clut_patches = []
        if p_clut:
            if o + p_clut + 4 > end:
                raise FormatError('clut patch table outside set')
            n = struct.unpack_from('<I', b, o + p_clut)[0]
            if n > 256 or o + p_clut + 4 + 4 * n > end:
                raise FormatError('bad clut patch count')
            for q in struct.unpack_from(f'<{n}I', b, o + p_clut + 4):
                self.clut_patches.append(self._clut_set(b, o, q, end, ntex))

    @staticmethod
    def _clut_set(b, o, q, end, ntex):
        """One CLUT patch set, or None when it cannot be applied as FUN_00498ca0 would read it (count runs past
        the set or names a missing texture). 31 wheel/ files carry such sets; their MDLS has no colour
        variations (+0x2c == 0), so ModelSet2::setColor never applies them."""
        if q == 0 or o + q + 4 > end:
            return None
        k = struct.unpack_from('<I', b, o + q)[0] & 0xFFFF
        if o + q + 4 + 4 * k > end:
            return None
        patch = []
        for e in struct.unpack_from(f'<{k}I', b, o + q + 4):
            if (e >> 23) >= ntex:
                return None
            patch.append({'tex': e >> 23, 'csa': e & 31, 'cbp': (e >> 5) & 0x3FFF, 'cpsm': (e >> 19) & 15})
        return patch

    def variant_tex0(self, index, variant):
        """TEX0 of texture `index` after applying CLUT patch set `variant` (0 = as stored when no patch set)."""
        t0 = self.textures[index]['tex0']
        if 0 <= variant < len(self.clut_patches) and self.clut_patches[variant]:
            for p in self.clut_patches[variant]:
                if p['tex'] == index:
                    t0 &= ~((0xF << 51) | (0x3FFF << 37) | (0x1F << 56))
                    t0 |= (p['cpsm'] << 51) | (((p['cbp'] + self.base_tbp) & 0x3FFF) << 37) | (p['csa'] << 56)
        return t0

    def build_gs(self):
        gs = GSMemory()
        for t in self.transfers:
            gs.upload(t['psm'], t['bp'], t['bw'], t['w'], t['h'], t['data'])
        return gs

    def num_variants(self):
        return max(1, len(self.clut_patches))


def transfer_bytes(psm, w, h):
    bits = {PSMCT32: 32, PSMCT24: 24, PSMCT16: 16, PSMCT16S: 16, PSMT8: 8, PSMT4: 4}.get(psm)
    if bits is None:
        raise FormatError(f'unsupported transfer PSM 0x{psm:x}')
    return (w * h * bits + 7) // 8


def decode_texture(gs, tex0):
    """Decode a texture to (width, height, array('I') of RGBA texels R | G<<8 | B<<16 | A<<24)."""
    f = tex0_fields(tex0)
    w, h = 1 << f['tw'], 1 << f['th']
    if f['tw'] > 10 or f['th'] > 10:
        raise FormatError('texture larger than 1024')
    psm = f['psm']
    if psm == PSMCT32:
        return w, h, array.array('I', gs.read(PSMCT32, f['tbp0'], f['tbw'], w, h))
    if psm == PSMCT24:
        return w, h, array.array('I', [(v & 0xFFFFFF) | 0x80000000 for v in gs.read(PSMCT24, f['tbp0'], f['tbw'], w, h)])
    if psm == PSMCT16:
        return w, h, array.array('I', [ct16_to_rgba(v) for v in gs.read(PSMCT16, f['tbp0'], f['tbw'], w, h)])
    if psm not in (PSMT8, PSMT4, 0x1b, 0x24, 0x2c):
        raise FormatError(f'unsupported texture PSM 0x{psm:x}')
    if f['csm'] != 0:
        raise FormatError('CSM2 CLUT not supported')
    table = clut256(gs, f['cbp'], f['cpsm'])
    if psm in (PSMT4,0x24,0x2c):
        start = f['csa'] * 16
        if start + 16 > 256:
            raise FormatError('CSA outside 256-entry CLUT')
        table = table[start:start + 16]
    if psm in (0x1b,0x24,0x2c):
        # GS high-byte indexed formats share PSMCT32 addressing.
        shift=28 if psm==0x2c else 24;mask=255 if psm==0x1b else 15
        idx=[(v>>shift)&mask for v in gs.read(PSMCT32,f['tbp0'],f['tbw'],w,h)]
    else:idx = gs.read(psm, f['tbp0'], f['tbw'], w, h)
    return w, h, array.array('I', map(table.__getitem__, idx))


def texels_bytes(pixels):
    a = array.array('I', pixels)
    if sys.byteorder != 'little':
        a.byteswap()
    return a.tobytes()


# ---------------------------------------------------------------- PNG
def png_bytes(w, h, pixels, scale_alpha=True):
    raw = bytearray()
    src = texels_bytes(pixels)
    if scale_alpha:
        buf = bytearray(src)
        for i in range(3, len(buf), 4):
            a = buf[i] * 2
            buf[i] = 255 if a > 255 else a
        src = bytes(buf)
    stride = w * 4
    for y in range(h):
        raw.append(0)
        raw.extend(src[y * stride:(y + 1) * stride])

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b''))


def write_set_pngs(tex, out_dir, prefix, variants=None, crop=False):
    """Decode every texture (and CLUT variant) of a set to PNG files. Returns list of written paths."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    gs = tex.build_gs()
    paths = []
    vs = range(tex.num_variants()) if variants is None else variants
    for v in vs:
        for i in range(len(tex.textures)):
            if v > 0 and not any(p['tex'] == i for p in (tex.clut_patches[v] or [])):
                continue
            w, h, px = decode_texture(gs, tex.variant_tex0(i, v))
            if crop:
                c = clamp_fields(tex.textures[i]['clamp'])
                cw, ch = min(w, c['maxu'] + 1), min(h, c['maxv'] + 1)
                if c['wms'] == 2 and c['wmt'] == 2 and (cw, ch) != (w, h):
                    px = array.array('I', [px[y * w + x] for y in range(ch) for x in range(cw)])
                    w, h = cw, ch
            name = f'{prefix}{i}.png' if v == 0 else f'{prefix}{i}_v{v}.png'
            (out_dir / name).write_bytes(png_bytes(w, h, px))
            paths.append(out_dir / name)
    return paths


def describe(tex):
    lines = [f'Tex1 size=0x{tex.size:x} blocks={tex.total_blocks} textures={len(tex.textures)} '
             f'transfers={len(tex.transfers)} clut_variants={len(tex.clut_patches)} anim=0x{tex.p_anim:x}']
    for i, t in enumerate(tex.textures):
        f = tex0_fields(t['tex0'])
        c = clamp_fields(t['clamp'])
        lines.append(f'  tex{i}: {PSM_NAMES.get(f["psm"], hex(f["psm"]))} {1 << f["tw"]}x{1 << f["th"]} '
                     f'tbp={f["tbp0"]:#x} tbw={f["tbw"]} cbp={f["cbp"]:#x} cpsm={f["cpsm"]} csa={f["csa"]} '
                     f'cld={f["cld"]} tcc={f["tcc"]} tfx={f["tfx"]} mxl={(t["tex1"] >> 2) & 7} '
                     f'wrap=({c["wms"]},{c["wmt"]}) max=({c["maxu"]},{c["maxv"]})')
    for i, t in enumerate(tex.transfers):
        lines.append(f'  transfer{i}: {PSM_NAMES.get(t["psm"], hex(t["psm"]))} {t["w"]}x{t["h"]} bp={t["bp"]:#x} '
                     f'bw={t["bw"]} data=0x{t["offset"]:x}')
    return '\n'.join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['info', 'decode'])
    ap.add_argument('file')
    ap.add_argument('--offset', type=lambda s: int(s, 0), default=0)
    ap.add_argument('--out', default='work/exports/tex')
    ap.add_argument('--crop', action='store_true', help='crop REGION_CLAMP textures to MAXU/MAXV')
    a = ap.parse_args()
    data = Path(a.file).read_bytes()
    tex = Tex1(data, a.offset)
    print(describe(tex))
    if a.command == 'decode':
        paths = write_set_pngs(tex, a.out, Path(a.file).name + '_', crop=a.crop)
        print(f'{len(paths)} PNG -> {a.out}')


if __name__ == '__main__':
    main()
