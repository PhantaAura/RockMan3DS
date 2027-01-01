"""Make a local RockManDash2 sector overlay from an offset/bytes JSON patch."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import struct

SECTOR = 2352
USER = 2048
US_TRACK = 'e7039345d54c1bfc3775a468d4125d48'


def checksum(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h


def convert(source, patch, dest):
    if dest.suffix != '.d2m' or not dest.stem.isascii() or len(dest.stem)>40 or not all(
            c.isalnum() or c in '-_ ' for c in dest.stem):
        raise ValueError('Choose a short ASCII mod name ending in .d2m')
    if source.stat().st_size % SECTOR or patch.stat().st_size > 32*1024*1024:
        raise ValueError('Expected a raw Track 1 BIN and a JSON patch under 32 MiB')
    with source.open('rb') as f:
        md = hashlib.md5(usedforsecurity=False)
        for block in iter(lambda: f.read(1024*1024), b''):
            md.update(block)
        if md.hexdigest()!=US_TRACK:
            raise ValueError('Select an unmodified US Mega Man Legends 2 Track 1 BIN')
        sectors = {}
        for record in json.loads(patch.read_text(encoding='utf-8')):
            pos = record['offset']
            data = base64.b64decode(record['bytes'], validate=True)
            if type(pos)!=int or pos<0 or pos+len(data)>source.stat().st_size:
                raise ValueError('Out of range patch')
            end=pos+len(data)
            while pos<end:
                lba, skip=divmod(pos,SECTOR)
                stop=min(end,(lba+1)*SECTOR)
                lo=max(skip,24)
                hi=min(stop-lba*SECTOR,24+USER)
                if hi>lo:
                    if lba not in sectors:
                        if len(sectors)>=4096: raise ValueError('Too many modified sectors')
                        f.seek(lba*SECTOR+24)
                        original=f.read(USER)
                        sectors[lba]=(original,bytearray(original))
                    begin=lba*SECTOR+lo-record['offset']
                    sectors[lba][1][lo-24:hi-24]=data[begin:begin+hi-lo]
                pos=stop
    if not sectors: raise ValueError('Empty patch')
    with dest.open('xb') as out:
        out.write(struct.pack('<4sII',b'D2M1',source.stat().st_size//SECTOR,len(sectors)))
        for lba,(old,new) in sorted(sectors.items()):
            out.write(struct.pack('<III',lba,checksum(old),checksum(new)))
            out.write(bytes(x^y for x,y in zip(old,new)))
    print(f'{dest.name}  {len(sectors)} sectors  {dest.stat().st_size} bytes')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ('track1','patch','output'):
        p.add_argument(arg,type=Path)
    args=p.parse_args()
    try:
        convert(args.track1,args.patch,args.output)
    except (KeyError,TypeError,ValueError,OSError) as exc:
        p.error(str(exc))
