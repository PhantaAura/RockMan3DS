#!/usr/bin/env python3
"""Build ROCK_NEO.EXE + selected stage overlays + 3DS hardware shim into a native Old 3DS .3dsx.

Usage:
  python3 decomp_port/build_3ds.py [--decomp PATH] [--out-dir PATH]
"""
import argparse
import concurrent.futures
import glob
import os
import re
import subprocess
import sys

DKP = os.environ.get("DEVKITPRO", "/opt/devkitpro")
GCC = f"{DKP}/devkitARM/bin/arm-none-eabi-gcc"
NM = f"{DKP}/devkitARM/bin/arm-none-eabi-nm"
OBJCOPY = f"{DKP}/devkitARM/bin/arm-none-eabi-objcopy"
TOOL_3DSX = f"{DKP}/tools/bin/3dsxtool"
PICASSO = f"{DKP}/tools/bin/picasso"
LIBCTRU_INC = f"{DKP}/libctru/include"
LIBCTRU_LIB = f"{DKP}/libctru/lib"

# All 44 game overlays compiled and linked natively into the 3DSX:
# - 31 stage overlays: r3_st00..r3_st1e (id = stage_no 0..30)
# - 1 support car / shop overlay: r3_sup (id = 100, loaded at 0x801D8000)
# - 12 special weapon overlays: r3_shl02..r3_shl0d (id = 100 + header_id 0x5..0x10, loaded at 0x800D8800)
OVERLAYS = (
    [(f"r3_st{i:02x}", i) for i in range(31)]
    + [("r3_sup", 100)]
    + [(f"r3_shl{i:02x}", 100 + i + 3) for i in range(2, 14)]
)


def run_checked(cmd, label=""):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"FAIL {label}: {' '.join(cmd)}\n{r.stdout}\n{r.stderr}\n")
        sys.exit(r.returncode)
    return r


def parse_overlay_yaml(decomp, name):
    """Extract (vram_base, data_vram_start, data_vram_end, [stage_common_names]) from config/<name>/<name>.yaml."""
    ypath = os.path.join(decomp, f"config/{name}/{name}.yaml")
    txt = open(ypath).read()
    stcom = sorted(set(re.findall(r"name:\s*(stcom\d+)", txt)))
    m_vram = re.search(r"vram:\s*0x([0-9A-Fa-f]+)", txt)
    vbase = int(m_vram.group(1), 16) if m_vram else 0x80100000
    m_data = re.search(r"-\s*\[\s*0x([0-9A-Fa-f]+)\s*,\s*data\b", txt)
    m_end = re.findall(r"-\s*\[\s*0x([0-9A-Fa-f]+)\s*\]", txt)
    dstart = vbase + int(m_data.group(1), 16) if m_data else vbase
    dend = vbase + int(m_end[-1], 16) if m_end else dstart
    return vbase, dstart, dend, stcom


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decomp", default=os.path.expanduser("~/Desktop/3DSPORTS/MegaManLegendsDecomp-clean"))
    ap.add_argument("--out-dir", default="/tmp/mml3ds-decomp-build")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--rebuild", action="store_true", help="Force full recompile of all objects")
    args = ap.parse_args()

    port_dir = os.path.dirname(os.path.abspath(__file__))
    shim_inc = os.path.join(port_dir, "shim_include")
    cc_decomp = os.path.join(port_dir, "tools", "cc_decomp.py")
    gen_tables = os.path.join(port_dir, "tools", "gen_psx_tables.py")
    pre_h_mtime = max(
        os.path.getmtime(cc_decomp),
        os.path.getmtime(os.path.join(shim_inc, "decomp_pre.h")),
        os.path.getmtime(os.path.join(shim_inc, "stage_common", "gte.h")),
    )

    def needs_compile(src, out_o):
        if args.rebuild or not os.path.exists(out_o):
            return True
        om = os.path.getmtime(out_o)
        return om < os.path.getmtime(src) or om < pre_h_mtime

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
        if not needs_compile(src, out_o):
            return out_o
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

    print(f"[1/5] Compiling {len(decomp_srcs)} ROCK_NEO.EXE C files for ARM32...")
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        decomp_objs = list(ex.map(compile_one_decomp, decomp_srcs))

    # 2. Compile all configured stage overlays in parallel and prefix their defined symbols with objcopy
    print(f"[2/5] Compiling {len(OVERLAYS)} stage overlays (jobs={args.jobs})...")
    overlay_tasks = []
    overlay_meta = {}
    for ovl_name, stage_no in OVERLAYS:
        vbase, dstart, dend, stcom = parse_overlay_yaml(args.decomp, ovl_name)
        ovl_dir = os.path.join(args.out_dir, f"obj_{ovl_name}")
        os.makedirs(ovl_dir, exist_ok=True)
        ovl_srcs = sorted(glob.glob(os.path.join(args.decomp, f"src/{ovl_name}/*.c"))) + \
                   [os.path.join(args.decomp, f"src/stage_common/{s}.c") for s in stcom]
        raw_objs = []
        for src in ovl_srcs:
            b = os.path.basename(src)[:-2]
            out_o = os.path.join(ovl_dir, f"{b}.raw.o")
            raw_objs.append(out_o)
            if needs_compile(src, out_o):
                overlay_tasks.append((ovl_name, b, src, out_o))
        overlay_meta[ovl_name] = (stage_no, vbase, dstart, dend, ovl_dir, raw_objs)

    def compile_one_ovl(task):
        ovl_name, b, src, out_o = task
        cmd = [
            sys.executable, cc_decomp,
            "--gcc", GCC,
            "--decomp", args.decomp,
            "--shim-inc", shim_inc,
            "--src", src,
            "--out", out_o,
            "--extra-inc", os.path.join(args.decomp, f"include/{ovl_name}"),
            "--extra-inc", os.path.join(args.decomp, "include/stage_common"),
        ]
        run_checked(cmd, f"{ovl_name}/{b}.c")

    if overlay_tasks:
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            list(ex.map(compile_one_ovl, overlay_tasks))

    overlay_objs_all = []
    overlay_specs = []
    total_ovl_funcs = 0
    for ovl_name, stage_no in OVERLAYS:
        stage_no, vbase, dstart, dend, ovl_dir, raw_objs = overlay_meta[ovl_name]
        # Prefix all globally defined symbols AND overlay-private data symbols (from config/<ovl>/symbol_addrs.txt)
        # so multiple overlays (and shared stage_common copies) never collide.
        r_nm = run_checked([NM, "--defined-only", "-g"] + raw_objs, f"nm/{ovl_name}")
        redef_path = os.path.join(ovl_dir, "redef.syms")
        seen = set()
        ovl_sym_file = os.path.join(args.decomp, f"config/{ovl_name}/symbol_addrs.txt")
        ovl_private_syms = set()
        if os.path.exists(ovl_sym_file):
            for line in open(ovl_sym_file):
                m = re.match(r"\s*([A-Za-z0-9_]+)\s*=\s*0x([0-9A-Fa-f]+)\s*;", line)
                if m and vbase <= int(m.group(2), 16) < max(dend + 0x10000, 0x80200000 if vbase >= 0x80100000 else vbase + 0x1800):
                    ovl_private_syms.add(m.group(1))
        with open(redef_path, "w") as rf:
            for line in r_nm.stdout.splitlines():
                parts = line.split()
                if len(parts) == 3:
                    sym = parts[2]
                    if sym not in seen:
                        seen.add(sym)
                        rf.write(f"{sym} ovl_{ovl_name}_{sym}\n")
            for sym in sorted(ovl_private_syms):
                if sym not in seen:
                    seen.add(sym)
                    rf.write(f"{sym} ovl_{ovl_name}_{sym}\n")

        prefixed_objs = []
        for ro in raw_objs:
            po = ro.replace(".raw.o", ".o")
            if args.rebuild or not os.path.exists(po) or os.path.getmtime(po) < os.path.getmtime(ro) or os.path.getmtime(po) < os.path.getmtime(redef_path):
                run_checked([OBJCOPY, f"--redefine-syms={redef_path}", ro, po], f"objcopy/{ovl_name}")
            prefixed_objs.append(po)

        overlay_objs_all.extend(prefixed_objs)
        overlay_specs.append(f"{ovl_name}:{stage_no}:0x{dstart:08X}:0x{dend:08X}:{','.join(prefixed_objs)}")
        total_ovl_funcs += len(seen)
    print(f"  compiled {len(OVERLAYS)} stage overlays: {len(overlay_objs_all)} objs, {total_ovl_funcs} prefixed syms")

    # 3. Generate psx_syms.ld and psx_reloc_table.c
    psx_syms_ld = os.path.join(args.out_dir, "psx_syms.ld")
    psx_reloc_c = os.path.join(args.out_dir, "psx_reloc_table.c")
    print("[3/5] Generating PS1 RAM symbol map and relocation tables...")
    gen_cmd = [
        sys.executable, gen_tables,
        "--nm", NM,
        "--decomp", args.decomp,
        "--out-ld", psx_syms_ld,
        "--out-c", psx_reloc_c,
        "--objs", *decomp_objs,
    ]
    for sp in overlay_specs:
        gen_cmd += ["--overlay", sp]
    r_gen = run_checked(gen_cmd, "gen_psx_tables")
    print(r_gen.stdout.strip())

    # 4. Compile Picasso vertex shader and 3DS shim C/ASM files + generated relocation table
    vshader_src = os.path.join(port_dir, "src", "psx_vshader.v.pica")
    vshader_bin = os.path.join(args.out_dir, "psx_vshader.shbin")
    vshader_hdr = os.path.join(args.out_dir, "psx_vshader_shbin.h")
    run_checked([PICASSO, "-o", vshader_bin, vshader_src], "picasso/psx_vshader")
    sh_bytes = open(vshader_bin, "rb").read()
    with open(vshader_hdr, "w") as hf:
        hf.write("#pragma once\n#include <stdint.h>\n")
        hf.write(f"static const uint32_t psx_vshader_shbin_size = {len(sh_bytes)}u;\n")
        hf.write("static const uint8_t psx_vshader_shbin[] = {\n")
        for i in range(0, len(sh_bytes), 16):
            hf.write("  " + ",".join(f"0x{b:02X}" for b in sh_bytes[i:i+16]) + ",\n")
        hf.write("};\n")

    shim_srcs = sorted(glob.glob(os.path.join(port_dir, "src/*.c"))) + \
                sorted(glob.glob(os.path.join(port_dir, "src/*.S"))) + \
                [psx_reloc_c]

    print(f"[4/5] Compiling {len(shim_srcs)} 3DS runtime shim files...")
    shim_objs = []
    common_shim_flags = [
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-O2", "-D__3DS__", "-DM2CTX=1",
        f"-I{LIBCTRU_INC}",
        f"-I{args.out_dir}",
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

    # 5. Link into ELF and convert to .3dsx
    elf_path = os.path.join(args.out_dir, "Legends3DSDecomp.elf")
    dsx_path = os.path.join(args.out_dir, "Legends3DSDecomp.3dsx")
    print("[5/5] Linking Legends3DSDecomp.elf -> Legends3DSDecomp.3dsx...")
    link_cmd = [
        GCC, "-specs=3dsx.specs",
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        "-Wl,-Map," + os.path.join(args.out_dir, "Legends3DSDecomp.map"),
        *shim_objs,
        *decomp_objs,
        *overlay_objs_all,
        psx_syms_ld,
        f"-L{LIBCTRU_LIB}", "-lcitro3d", "-lctru", "-lm",
        "-o", elf_path,
    ]
    run_checked(link_cmd, "link")
    run_checked([TOOL_3DSX, elf_path, dsx_path], "3dsxtool")
    sz = os.path.getsize(dsx_path)
    print(f"SUCCESS: built {dsx_path} ({sz} bytes)")


if __name__ == "__main__":
    main()
