"""Compare a local build to a known-good RockMan3DS CIA and 3DSX pair."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct


def packaged_assets(folder):
    cia = (folder / 'RockMan3DS.cia').read_bytes()
    # Single unencrypted homebrew NCCH, with 64-byte-aligned CIA sections.
    header, _, _, cert, ticket, tmd = struct.unpack_from('<IHHIII', cia)
    base = sum((n + 63) & ~63 for n in (header, cert, ticket, tmd))
    if cia[base+256:base+260] != b'NCCH':
        raise ValueError('Expected the homebrew CIA produced by makerom')
    exefs = base + 512 * struct.unpack_from('<I', cia, base+0x1a0)[0]
    assets = {'title ID': cia[base+0x118:base+0x120]}
    for i in range(10):
        name, offset, size = struct.unpack_from('<8sII', cia, exefs+i*16)
        name = name.rstrip(b'\0')
        if name in (b'icon', b'banner', b'logo'):
            start = exefs + 512 + offset
            if not size or start+size > len(cia):
                raise ValueError('Invalid ExeFS extent')
            assets[name.decode()] = cia[start:start+size]
    dsx = (folder / 'RockMan3DS.3dsx').read_bytes()
    offset, size = struct.unpack_from('<II', dsx, 32)
    if dsx[:4] != b'3DSX' or size != 14016 or offset+size > len(dsx):
        raise ValueError('Missing 3DSX icon')
    assets['3DSX SMDH'] = dsx[offset:offset+size]
    if assets['3DSX SMDH'] != assets['icon'] or not assets['icon'].startswith(b'SMDH'):
        raise ValueError('Inconsistent packaged icons')
    return assets


def verify_release(folder):
    """Check the actual packaged bytes, including the 3DSX embedded SMDH."""
    expected = {
        "title ID": "368ffd18deb7c57942c53d668a478da334d8d7bf8036c12836ccb706dc72f720",
        "icon": "51843bf26be2f65e34e73742e9a288dbbf18c37e35ad8269ef1ff6f76db4eb31",
        "banner": "d0ba5288f0c422c351ed3aff7d78008bb4c64d011b77e4fe8a17f81f54d4ddcb",
        "logo": "62a5a1f9091aefb46b52e31fbeca2fdba9a99fe2473237e21e35b8d2e5659dff",
    }
    assets = packaged_assets(folder)
    for key, digest in expected.items():
        if sha256(assets[key]).hexdigest() != digest:
            raise ValueError(f'Release blocked by changed packaged {key}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference', type=Path)
    parser.add_argument('candidate', type=Path)
    args = parser.parse_args()
    original = packaged_assets(args.reference)
    candidate = packaged_assets(args.candidate)
    for key in ('title ID', 'icon', 'banner', 'logo', '3DSX SMDH'):
        if original[key] != candidate[key]:
            raise SystemExit(f'Changed {key}')
        print(f'PASS identical {key} ({len(candidate[key])} bytes)')
