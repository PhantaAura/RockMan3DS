#!/usr/bin/env python3
"""Build ROCK_NEO.EXE + 3DS hardware shim into a native Old 3DS .3dsx executable.

Usage:
  python3 decomp_port/build_3ds.py [--decomp PATH] [--out-dir PATH]

Defaults:
  --decomp  ~/Desktop/3DSPORTS/MegaManLegendsDecomp-clean
  --out-dir /tmp/mml3ds-decomp-build  (kept out of the git repo and lean on disk)
"""
import argparse
import concurrent.futures
import glob
import os
import subprocess
import sys

DKP = os.environ.get("DEVKITPRO", "/opt/devkitpro")
GCC = f"{DKP}/devkitARM/bin/arm-none-eabi-gcc"
NM = f"{DKP}/devkitARM/bin/arm-none-eabi-nm"
TOOL_3DSX = f"{DKP}/tools/bin/3dsxtool"
LIBCTRU_INC = f"{DKP}/libctru/include"
LIBCTRU_LIB = f"{DKP}/libctru/lib"

# With -DNON_MATCHING=1, all 17 INCLUDE_ASM functions in ROCK_NEO.EXE compile directly from C!
INCLUDE_ASM_MAP = []


def run_checked(cmd, label=""):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"FAIL {label}: {' '.join(cmd)}\n{r.stdout}\n{r.stderr}\n")
        sys.exit(r.returncode)
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decomp", default=os.path.expanduser("~/Desktop/3DSPORTS/MegaManLegendsDecomp-clean"))
    ap.add_argument("--out-dir", default="/tmp/mml3ds-decomp-build")
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()

    port_dir = os.path.dirname(os.path.abspath(__file__))
    shim_inc = os.path.join(port_dir, "shim_include")
    cc_decomp = os.path.join(port_dir, "tools", "cc_decomp.py")
    gen_tables = os.path.join(port_dir, "tools", "gen_psx_tables.py")

    obj_decomp_dir = os.path.join(args.out_dir, "obj_decomp")
    obj_shim_dir = os.path.join(args.out_dir, "obj_shim")
    os.makedirs(obj_decomp_dir, exist_ok=True)
    os.makedirs(obj_shim_dir, exist_ok=True)

    # 1. Compile all 28 ROCK_NEO.EXE C files in parallel
    decomp_srcs = sorted(glob.glob(os.path.join(args.decomp, "src/rock_neo.exe/*.c")))
    assert len(decomp_srcs) == 28, f"Expected 28 rock_neo.exe C files, found {len(decomp_srcs)}"

    def compile_one_decomp(src):
        base = os.path.basename(src)[:-2]
        out_o = os.path.join(obj_decomp_dir, f"{base}.o")
        cmd = [
            sys.executable, cc_decomp,
            "--gcc", GCC,
            "--decomp", args.decomp,
            "--shim-inc", shim_inc,
            "--src", src,
            "--out", out_o,
        ]
        if base == "main":
            cmd += ["--define", "main=psx_game_main"]
        run_checked(cmd, f"decomp/{base}.c")
        return out_o

    print(f"[1/4] Compiling {len(decomp_srcs)} ROCK_NEO.EXE C files for ARM32...")
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        decomp_objs = list(ex.map(compile_one_decomp, decomp_srcs))

    # 2. Generate psx_syms.ld and psx_reloc_table.c from compiled objects + symbol_addrs.txt
    psx_syms_ld = os.path.join(args.out_dir, "psx_syms.ld")
    psx_reloc_c = os.path.join(args.out_dir, "psx_reloc_table.c")
    print("[2/4] Generating PS1 RAM symbol map and relocation tables...")
    r_gen = run_checked([
        sys.executable, gen_tables,
        "--nm", NM,
        "--decomp", args.decomp,
        "--out-ld", psx_syms_ld,
        "--out-c", psx_reloc_c,
        "--objs", *decomp_objs,
        "--extra-funcs", *INCLUDE_ASM_MAP,
    ], "gen_psx_tables")
    print(r_gen.stdout.strip())

    # 3. Compile 3DS shim C and ASM files + generated relocation table
    shim_srcs = sorted(glob.glob(os.path.join(port_dir, "src/*.c"))) + \
                sorted(glob.glob(os.path.join(port_dir, "src/*.S"))) + \
                [psx_reloc_c]

    print(f"[3/4] Compiling {len(shim_srcs)} 3DS runtime shim files...")
    shim_objs = []
    common_shim_flags = [
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-O2", "-D__3DS__", "-DM2CTX=1",
        f"-I{LIBCTRU_INC}",
        f"-I{shim_inc}",
        f"-I{os.path.join(port_dir, 'src')}",
        f"-I{args.decomp}/include",
        f"-I{args.decomp}/include/rock_neo.exe",
    ]
    for src in shim_srcs:
        base = os.path.basename(src).replace(".", "_")
        out_o = os.path.join(obj_shim_dir, f"{base}.o")
        flags = common_shim_flags + (["-Wall", "-Wextra"] if src.endswith(".c") and src != psx_reloc_c else [])
        run_checked([GCC] + flags + ["-c", src, "-o", out_o], f"shim/{os.path.basename(src)}")
        shim_objs.append(out_o)

    # 4. Link into ELF and convert to .3dsx
    elf_path = os.path.join(args.out_dir, "Legends3DSDecomp.elf")
    dsx_path = os.path.join(args.out_dir, "Legends3DSDecomp.3dsx")
    print("[4/4] Linking Legends3DSDecomp.elf -> Legends3DSDecomp.3dsx...")
    link_cmd = [
        GCC, "-specs=3dsx.specs",
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-Wl,-Map," + os.path.join(args.out_dir, "Legends3DSDecomp.map"),
        *shim_objs,
        *decomp_objs,
        psx_syms_ld,
        f"-L{LIBCTRU_LIB}", "-lctru", "-lm",
        "-o", elf_path,
    ]
    run_checked(link_cmd, "link")
    run_checked([TOOL_3DSX, elf_path, dsx_path], "3dsxtool")
    sz = os.path.getsize(dsx_path)
    print(f"SUCCESS: built {dsx_path} ({sz} bytes)")


if __name__ == "__main__":
    main()
