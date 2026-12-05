#!/usr/bin/env python3
"""Cook a stage's background-layer descriptors into neutral L3BG.

Reads a hash-guarded owner overlay: R3_ST01 (layer table 0x80100D5C[area])
or r3_st07 (0x80105658[area]); each table holds 11 pointers, the 0x80022FD4
input of the stage init. Each present descriptor
keeps its 11 init halfwords (p+0..p+20) and its width*height tile words
(from p+32), then (v3) the area's 40-byte record. Also prints the (CLUT, tpage) material words the tiles use,
one hex word per line, for l3cook_intro_materials. Output is owner-local
data, never part of the source release.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import zlib

OVERLAY_SHA = '96bb58fb3adbd0ecc3d2e75e42d2672a71be378a2b0b03e2e38db29d38aa8fac'
# Stage -> (overlay SHA-256, area-indexed table of layer tables, area records).
# The 40-byte area records (0x800371A0 copies one to 0x800C0DC0: ramp table,
# far colour +32..34, fog distance +0x24) sit at 0x80100DA8 / 0x80105780.
STAGES = {'st01': (OVERLAY_SHA, 0x80100D5C, 0x80100DA8),
          'st07': ('10cccd074b1e941b348fe152df05d8272e280ecbc3ed8fb02aeab08017bfa565', 0x80105658, 0x80105780),
          # Gameplay stages: the area-setup routine loads a0 = table[0x800C1B61]
          # and calls 0x80022FD4 (ST03 0x8010054C, ST04 0x80100294, ST0C
          # 0x80100C40, ST05 0x8010091C, ST06 0x80100544, ST00 0x801003B4).
          # Variable-size v4 without the area record (gameplay reads its own).
          'st00': ('9490c200edc3a8045af4629e983bed83cab56a9a53b178ac067ea76af3ce413c', 0x8011A6F0, None),
          'st03': ('9a38cdafb8d22e621f9e5386291348756aa85a7cae62a6d15e502b4e1051abb0', 0x801146C4, None),
          'st04': ('f184276036a4d7ef1a7caba8bf6cbcccce7a805f3fcfe166f163eb50ca7a786a', 0x8010A8C8, None),
          'st05': ('5b84044be613701155f03bd36f5d898e0057ac17da98824a8ad98bb93be4507e', 0x8012DCFC, None),
          'st06': ('e7c699ad7b704942173cd77a7ff638cbeca603518a86357b4ca225a89fa94e63', 0x80121EE4, None),
          'st0c': ('84da62d095854175020308aa27c9165aca6a6e35e5fe34c91011037da8a437ab', 0x8010C3A4, None)}
BASE = 0x80100000
LAYERS = 11
MAX_CELLS = 512
MAX_CELLS_V4 = 8192


def cook(overlay, stage='st01', area=0):
    sha, tables, records = STAGES[stage]
    if hashlib.sha256(overlay).hexdigest() != sha:
        raise ValueError(f'Unsupported owner {stage.upper()} overlay identity')
    def word(a): return struct.unpack_from('<I', overlay, a - BASE)[0]
    def half(a): return struct.unpack_from('<H', overlay, a - BASE)[0]
    table = word(tables + 4 * area)
    payload = bytes.fromhex(sha)
    words = set()
    for i in range(LAYERS):
        p = word(table + 4 * i)
        if not p:
            payload += struct.pack('<B3x', 0) + (bytes(22) if records is None else bytes(22 + 4 * MAX_CELLS) + bytes(2))
            continue
        init = [half(p + 2 * k) for k in range(11)]
        cells = init[1] * init[2]
        limit = MAX_CELLS if records is not None else MAX_CELLS_V4
        if not 0 < cells <= limit: raise ValueError('Background layer map size unsupported')
        tiles = [word(p + 32 + 4 * k) for k in range(cells)]
        for t in tiles:   # 0x80023554: tile word + (+0x28 << 14); CLUT is its high half
            words.add(((((t + (init[4] << 14)) & 0xFFFFFFFF) >> 16) << 16) | init[3])
        if records is None:   # v4: variable size, no padding
            payload += struct.pack('<B3x', 1) + struct.pack('<11H', *init) + b''.join(struct.pack('<I', t) for t in tiles)
            continue
        payload += struct.pack('<B3x', 1) + struct.pack('<11H', *init) + b''.join(struct.pack('<I', t) for t in tiles)
        payload += bytes(4 * (MAX_CELLS - cells)) + bytes(2)
    if records is not None:
        payload += overlay[records + 40 * area - BASE:records + 40 * area + 40 - BASE]   # v3: the area record
    package = struct.pack('<4sHHII', b'L3BG', 3 if records is not None else 4, 16, 16 + len(payload), zlib.crc32(payload) & 0xFFFFFFFF) + payload
    return package, sorted(words)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--overlay', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--words', required=True, type=Path)
    parser.add_argument('--stage', choices=sorted(STAGES), default='st01')
    parser.add_argument('--area', type=int, default=0)
    args = parser.parse_args()
    package, words = cook(args.overlay.read_bytes(), args.stage, args.area)
    args.out.write_bytes(package)
    args.words.write_text(''.join(f'{w:08x}\n' for w in words))


if __name__ == '__main__':
    main()
