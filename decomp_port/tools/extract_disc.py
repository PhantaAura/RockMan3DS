#!/usr/bin/env python3
"""Extract Mega Man Legends (USA) files from a user-supplied Mode2/2352 Track 1 .bin
into an external SD/staging directory (NEVER inside the git repository).

Writes:
  <outdir>/ROCK_NEO.EXE
  <outdir>/SLUS_006.03
  <outdir>/CDDATA/... (all disc files)
  <outdir>/disc_lba.txt  (tab-separated: lba_start size rel_path)
"""
import argparse
import hashlib
import os
import struct
import sys

EXPECTED_ROCK_NEO_SHA1 = "ffc08fd2b6113e84dc0e75ba63a4feaca0eb1d46"


def read_sector(fh, lba):
    fh.seek(lba * 2352 + 24)
    return fh.read(2048)


def read_iso_file(fh, lba, size):
    out = bytearray()
    rem = size
    cur = lba
    while rem > 0:
        sec = read_sector(fh, cur)
        take = min(rem, 2048)
        out.extend(sec[:take])
        rem -= take
        cur += 1
    return bytes(out)


def walk_dir(fh, lba, size, prefix=""):
    data = read_iso_file(fh, lba, size)
    pos = 0
    results = []
    while pos < len(data):
        reclen = data[pos]
        if reclen == 0:
            pos = ((pos // 2048) + 1) * 2048
            continue
        rec = data[pos : pos + reclen]
        elba = struct.unpack_from("<I", rec, 2)[0]
        esize = struct.unpack_from("<I", rec, 10)[0]
        flags = rec[25]
        namelen = rec[32]
        if not (namelen == 1 and rec[33] in (0, 1)):
            name = rec[33 : 33 + namelen].decode("ascii", errors="replace").split(";")[0]
            rel = f"{prefix}/{name}" if prefix else name
            if flags & 2:
                results.extend(walk_dir(fh, elba, esize, rel))
            else:
                results.append((elba, esize, rel))
        pos += reclen
    return results


def read_raw_sectors(fh, lba, size):
    sectors = (size + 2047) // 2048
    fh.seek(lba * 2352)
    return fh.read(sectors * 2352)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("track1_bin", help="Path to Mega Man Legends (USA) (Track 1).bin")
    ap.add_argument("outdir", help="Destination folder (outside git!)")
    ap.add_argument("--exe-only", action="store_true", help="Extract only ROCK_NEO.EXE, SLUS_006.03, and disc_lba.txt")
    ap.add_argument("--no-xa", action="store_true", help="Skip large XA/STR files (keeps SD footprint ~100 MB)")
    args = ap.parse_args()

    os.makedirs(args.outdir, exist_ok=True)
    with open(args.track1_bin, "rb") as fh:
        pvd = read_sector(fh, 16)
        if pvd[1:6] != b"CD001":
            sys.exit("Not a valid ISO9660 Mode2/2352 PS1 Track 1 image")
        root_lba = struct.unpack_from("<I", pvd, 156 + 2)[0]
        root_size = struct.unpack_from("<I", pvd, 156 + 10)[0]
        files = sorted(walk_dir(fh, root_lba, root_size), key=lambda x: x[0])

        lba_lines = []
        extracted = 0
        for lba, size, rel in files:
            lba_lines.append(f"{lba}\t{size}\t{rel}\n")
            if args.exe_only and rel not in ("ROCK_NEO.EXE", "SLUS_006.03", "SYSTEM.CNF"):
                continue
            is_raw = rel.upper().endswith(".XA") or rel.upper().endswith(".STR")
            if args.no_xa and is_raw:
                continue
            dst = os.path.join(args.outdir, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            blob = read_raw_sectors(fh, lba, size) if is_raw else read_iso_file(fh, lba, size)
            with open(dst, "wb") as out:
                out.write(blob)
            extracted += 1
            if rel == "ROCK_NEO.EXE":
                sha1 = hashlib.sha1(blob).hexdigest()
                if sha1 != EXPECTED_ROCK_NEO_SHA1:
                    sys.exit(f"ROCK_NEO.EXE SHA-1 mismatch: got {sha1}, expected {EXPECTED_ROCK_NEO_SHA1}")
                print(f"Verified ROCK_NEO.EXE ({size} bytes, sha1={sha1})")

    with open(os.path.join(args.outdir, "disc_lba.txt"), "w") as f:
        f.writelines(lba_lines)
    print(f"Indexed {len(files)} disc files, extracted {extracted} files into {args.outdir}")


if __name__ == "__main__":
    main()
