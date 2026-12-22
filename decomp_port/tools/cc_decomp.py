#!/usr/bin/env python3
"""Compile a MegaManLegendsDecomp C source file for 3DS ARM32 (devkitARM) without
modifying the upstream decomp tree.

1. Preprocesses the C file with decomp_port/shim_include/ first in -I.
2. Rewrites PS1 literal pointer casts (scratchpad 0x1F80xxxx, main RAM 0x80xxxxxx,
   and kernel ToT 0x100) into offsets of g_psx_scratchpad / g_psx_ram / g_psx_kernel_tot.
3. Compiles the rewritten translation unit with arm-none-eabi-gcc.
"""
import argparse
import os
import re
import subprocess
import sys

# Match cast of literal PS1 scratchpad pointer: (TYPE *)0x1F80XXXX
RE_SCRATCH_CAST = re.compile(r'(\([^()\n;]*\*\s*\))\s*0x1[Ff]80([0-9A-Fa-f]{4})\b')
# Match cast of literal PS1 RAM pointer: (TYPE *)0x80XXXXXX (only 0x80010000..0x801FFFFF)
RE_RAM_CAST = re.compile(r'(\([^()\n;]*\*\s*\))\s*0x80([01][0-9A-Fa-f]{5})\b')
# Match cast of literal PS1 kernel ToT pointer: (TCB **)0x100 or (TCBH **)0x100
RE_TOT_CAST = re.compile(r'(\(\s*TCBH?\s*\*\*\s*\))\s*0x100\b')
# Match main.c's exception_handler prim buffer expression: (POLY_FT4 *)(0x801B8000 + ...)
RE_PRIM_EXPR = re.compile(r'\(POLY_FT4\s*\*\)\s*\(\s*0x801[Bb]8000\b')
# Match cd.c's CD_COMB_DATA start and finish so loaded model/map/key chunks relocate embedded PS1 pointers
RE_CD_DEST = re.compile(r'Cd_comb_work\.u\.data\.dest\s*=\s*\(uint8\s*\*\)\s*head->arg\[0\]\s*;')
RE_CD_DATA_DONE = re.compile(r'if\s*\(\s*--Cd_comb_work\.count\s*==\s*0\s*\)\s*\{\s*Cd_head_state\s*=\s*0\s*;\s*\}')
# Match MIPS break 1024 inline asm
RE_BREAK_ASM = re.compile(r'__asm__\s+volatile\s*\(\s*"break\s+1024"\s*\)')
# Avoid shadowing newlib POSIX open/close/read/write with PS1 memory card BIOS calls
RE_MC_CALL = re.compile(r'(?<!\.)(?<!->)\b(open|close|read|write|format)\s*\(')


def rewrite_psx_literals(src_text):
    def repl_scratch(m):
        cast, off = m.group(1), m.group(2)
        return f"({cast}(g_psx_scratchpad + 0x{off}))"

    def repl_ram(m):
        cast, off_hex = m.group(1), m.group(2)
        off = int(off_hex, 16)
        if off < 0x010000:
            return m.group(0)
        return f"({cast}(g_psx_ram + 0x{off_hex}))"

    out = RE_SCRATCH_CAST.sub(repl_scratch, src_text)
    out = RE_RAM_CAST.sub(repl_ram, out)
    out = RE_TOT_CAST.sub(r'(\1(g_psx_kernel_tot + 0x100))', out)
    out = RE_PRIM_EXPR.sub('(POLY_FT4 *)((uintptr_t)g_psx_ram + 0x1B8000', out)
    out = RE_CD_DEST.sub('psx_comb_data_begin((uint32_t)head->arg[0], (uint32_t)head->size); Cd_comb_work.u.data.dest = (uint8 *)psx_translate_ptr((uint32_t)head->arg[0]);', out)
    out = RE_CD_DATA_DONE.sub('if (--Cd_comb_work.count == 0) { psx_comb_data_finish(); Cd_head_state = 0; }', out)
    out = RE_BREAK_ASM.sub('psx_debug_break()', out)
    out = RE_MC_CALL.sub(r'psx_mc_\1(', out)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gcc", required=True)
    ap.add_argument("--decomp", required=True)
    ap.add_argument("--shim-inc", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--extra-inc", action="append", default=[])
    ap.add_argument("--define", action="append", default=[])
    ap.add_argument("--opt", default="-O1")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    pre_h = os.path.join(args.shim_inc, "decomp_pre.h")

    common_flags = [
        "-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft",
        args.opt, "-std=gnu89", "-w",
        "-Wno-implicit-function-declaration", "-Wno-implicit-int", "-Wno-int-conversion",
        "-DM2CTX=1", "-DNON_MATCHING=1", "-D__3DS__", "-DMML_DECOMP_PORT=1",
    ]
    for d in args.define:
        common_flags.append(f"-D{d}")

    inc_flags = [
        "-include", pre_h,
        f"-I{args.shim_inc}",
        f"-I{args.decomp}/include",
        f"-I{args.decomp}/include/psyq",
        f"-I{args.decomp}/include/rock_neo.exe",
        f"-I{args.decomp}/src",
    ]
    for ei in args.extra_inc:
        inc_flags.append(f"-I{ei}")

    # Step 1: preprocess
    pp_cmd = [args.gcc, "-E"] + common_flags + inc_flags + [args.src]
    pp = subprocess.run(pp_cmd, capture_output=True, text=True)
    if pp.returncode != 0:
        sys.stderr.write(pp.stderr)
        sys.exit(pp.returncode)

    # Step 2: rewrite PS1 literal casts
    rewritten = rewrite_psx_literals(pp.stdout)
    i_path = args.out + ".i"
    with open(i_path, "w") as f:
        f.write(rewritten)

    # Step 3: compile rewritten translation unit
    cc_cmd = [args.gcc, "-c", "-x", "cpp-output"] + common_flags + [i_path, "-o", args.out]
    cc = subprocess.run(cc_cmd, capture_output=True, text=True)
    if cc.returncode != 0:
        sys.stderr.write(cc.stderr)
        sys.exit(cc.returncode)


if __name__ == "__main__":
    main()
