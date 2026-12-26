#!/usr/bin/env python3
"""Offline USA save transfer. Creates one new file and never edits a memory card."""
import argparse
from functools import reduce
import operator
from pathlib import Path
import struct

PREFIX = b'BASLUS-00603-DASH'
SIZE = 0x1F00
MASK = 0xFFFFFFFF


def validate(data):
    if len(data) != SIZE or data[:2] != b'SC':
        raise ValueError('Expected a complete 7936-byte USA save')
    w = struct.unpack('<1984I', data)
    for start, end, a, b, c in [
        (0, 0x5c, 0, 0xe1, 0x57), (0x60, 0x6c, 0xff, 0x33, 0xcc),
        (0x70, 0x7c, 0x69, 0x2b, 0xb8), (0x80, 0xdc, 0, 0x1e, 0x75),
        (0xe0, 0x74c, 0xff, 0x33, 0xcc), (0x750, 0x7b8, 0x96, 0xb2, 0x8b)
    ]:
        seed = w[end]
        sums = [seed ^ (v * 0x01010101) for v in (a,b,c)]
        for i in range(start,end):
            sums[0] += (w[i] << 16) | (w[i] >> 16)
            sums[2-(i&1)] += w[i] ^ (seed + i)
        if tuple(x & MASK for x in sums) != w[end+1:end+4]:
            raise ValueError(f'Invalid checksum near word {end:X}')
    seeds = (0x5c,0x6c,0x7c,0xdc,0x74c,0x7b8)
    def master(k, keys):
        return sum((w[seeds[j]+k]+w[seeds[j+1]+k]) ^ w[seeds[key]]
                   for j,key in zip((0,2,4),keys)) & MASK
    x,y,z = master(1,(0,2,4)), master(2,(1,3,5)), master(3,(0,1,2))
    if w[-4:] != ((~x+(y^0xaaaaaaaa)+(z^0x55555555)) & MASK,x,y,z):
        raise ValueError('Invalid master checksum')
    return data


def name(slot):
    return PREFIX + f'{slot:02d}'.encode('ascii')


def extract(blob, slot):
    if len(blob) in (SIZE,8192):
        return validate(blob[:SIZE])
    if len(blob)==134976 and blob.startswith(b'123-456-STD'):
        blob = blob[3904:]
    if len(blob)==131072 and blob.startswith(b'MC'):
        entries = [(blob[i*128:i*128+128],blob[i*8192:(i+1)*8192]) for i in range(1,16)]
    elif len(blob)==8320:
        entries = [(blob[:128],blob[128:])]
    else:
        raise ValueError('Expected GME, raw PS1 card, MCS, or a single save block')
    for entry,block in entries:
        if entry[0]!=0x51 or entry[10:30].rstrip(b'\0')!=name(slot):
            continue
        if reduce(operator.xor,entry) or entry[8:10]!=b'\xff\xff':
            raise ValueError('Damaged or multi-block directory entry')
        return validate(block[:SIZE])
    raise ValueError(f'No active {name(slot).decode()} entry in file')


def mcs(data, slot):
    entry = bytearray(128)
    struct.pack_into('<IIH', entry, 0, 0x51, 8192, 0xffff)
    entry[10:29] = name(slot)
    entry[127] = reduce(operator.xor,entry)
    return bytes(entry) + validate(data).ljust(8192,b'\0')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('import','export'))
    parser.add_argument('source',type=Path)
    parser.add_argument('folder',type=Path,help='Destination folder, preferably outside your live saves')
    parser.add_argument('--slot',type=int,choices=range(5),default=0,help='PS1 filename suffix, e.g. 0 for DASH00')
    args = parser.parse_args()
    data = extract(args.source.read_bytes(),args.slot)
    export = args.mode=='export'
    payload = mcs(data,args.slot) if export else data
    args.folder.mkdir(parents=True,exist_ok=True)
    path = args.folder / (name(args.slot).decode()+('.mcs' if export else ''))
    with path.open('xb') as f:
        f.write(payload)
    if extract(path.read_bytes(),args.slot)!=data:
        raise IOError('Output verification failed')
    print(f'Verified {path}')


if __name__=='__main__':
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit(str(error))
