#!/usr/bin/env python3
"""Generate PS1 symbol linker script (psx_syms.ld) and runtime relocation tables
(psx_reloc_table.c) for ROCK_NEO.EXE + any compiled stage overlays.
"""
import argparse
import csv
import os
import re
import subprocess


def parse_symbol_addrs(path):
    syms = {}
    if not os.path.exists(path):
        return syms
    with open(path) as f:
        for line in f:
            m = re.match(r"\s*([A-Za-z0-9_]+)\s*=\s*0x([0-9A-Fa-f]+)\s*;", line)
            if not m:
                continue
            name, addr = m.group(1), int(m.group(2), 16)
            syms[name] = (addr, "type:func" in line, "absolute:True" in line)
    return syms


def parse_functions_csv(path, program):
    out = {}
    with open(path) as f:
        for r in csv.DictReader(f):
            if r["Program"] != program:
                continue
            m = re.match(r"func_([0-9A-Fa-f]{8})", r["Function"])
            if not m:
                continue
            addr = int(m.group(1), 16)
            name = r["Name"].strip() or r["Function"].strip()
            out[name] = addr
            out[r["Function"].strip()] = addr
    return out


def scan_objects(nm_bin, objs):
    def_funcs = set()
    def_data = set()
    und_all = set()
    if not objs:
        return def_funcs, def_data, und_all

    r_def = subprocess.run([nm_bin, "--defined-only", "-g"] + objs, capture_output=True, text=True, check=True)
    for line in r_def.stdout.splitlines():
        parts = line.split()
        if len(parts) == 3:
            _, typ, name = parts
            if typ in ("T", "W"):
                def_funcs.add(name)
            elif typ in ("D", "B", "C", "R", "S", "G", "V"):
                def_data.add(name)

    r_und = subprocess.run([nm_bin, "-u"] + objs, capture_output=True, text=True, check=True)
    for line in r_und.stdout.splitlines():
        s = line.strip()
        if not s or s.endswith(":"):
            continue
        und_all.add(s.split()[-1])

    still_und = und_all - def_funcs - def_data
    return def_funcs, def_data, still_und


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nm", required=True)
    ap.add_argument("--decomp", required=True)
    ap.add_argument("--out-ld", required=True)
    ap.add_argument("--out-c", required=True)
    ap.add_argument("--objs", nargs="+", required=True)
    ap.add_argument("--overlay", action="append", default=[],
                    help="Overlay spec: name:stage_no:data_start_hex:data_end_hex:obj1,obj2,...")
    args = ap.parse_args()

    sym_addrs = parse_symbol_addrs(os.path.join(args.decomp, "config/rock_neo.exe/symbol_addrs.txt"))
    fn_csv = parse_functions_csv(os.path.join(args.decomp, "functions.csv"), "rock_neo.exe")

    def_funcs, def_data, still_und = scan_objects(args.nm, args.objs)

    # Parse overlays and collect their undefined symbols too
    overlays = []
    palette_tables = {}
    all_ovl_und = set()
    ovl_data_provides = {}  # prefixed_sym -> psx_addr
    for spec in args.overlay:
        name, stage_s, dstart_s, dend_s, objs_s = spec.split(":", 4)
        stage_no = int(stage_s)
        dstart = int(dstart_s, 16)
        dend = int(dend_s, 16)
        ovl_objs = [o for o in objs_s.split(",") if o]
        ovl_fn_csv = parse_functions_csv(os.path.join(args.decomp, "functions.csv"), f"{name}.bin")
        ovl_sym_addrs = parse_symbol_addrs(os.path.join(args.decomp, f"config/{name}/symbol_addrs.txt"))
        o_def_f, o_def_d, o_und = scan_objects(args.nm, ovl_objs)
        all_ovl_und |= (o_und - def_funcs - def_data)

        prefix = f"ovl_{name}_"
        for sym in o_und:
            if sym.startswith(prefix):
                orig = sym[len(prefix):]
                if orig in ovl_sym_addrs:
                    saddr, is_func, _ = ovl_sym_addrs[orig]
                    if not is_func and 0x80100000 <= saddr < 0x80200000:
                        ovl_data_provides[sym] = saddr

        ovl_func_map = {}
        for sym in sorted(o_def_f):
            orig = sym[len(prefix):] if sym.startswith(prefix) else sym
            addr = None
            if orig in ovl_fn_csv:
                addr = ovl_fn_csv[orig]
            elif orig in ovl_sym_addrs and ovl_sym_addrs[orig][1]:
                addr = ovl_sym_addrs[orig][0]
            else:
                m = re.match(r"^func_80([01][0-9A-Fa-f]{5})$", orig)
                if m:
                    addr = 0x80000000 + int(m.group(1), 16)
            if addr is not None:
                ovl_func_map[addr] = sym
        table = ovl_sym_addrs.get("stcom02_D_0000")
        if table:
            if not dstart <= table[0] - 0x1B8 < table[0] <= dend - 27 * 4:
                raise ValueError(f"Unexpected palette script layout in {name}")
            palette_tables[name] = table[0]
        overlays.append((name, stage_no, dstart, dend, ovl_func_map))

    # Build ROCK_NEO function map
    func_entries = {}
    for name in sorted(def_funcs):
        lookup = "main" if name == "psx_game_main" else name
        addr = None
        if lookup in fn_csv:
            addr = fn_csv[lookup]
        elif lookup in sym_addrs and sym_addrs[lookup][1]:
            addr = sym_addrs[lookup][0]
        else:
            m = re.match(r"^func_80([01][0-9A-Fa-f]{5})$", lookup)
            if m:
                addr = 0x80000000 + int(m.group(1), 16)
        if addr is not None:
            func_entries[addr] = name

    # 1. Generate linker PROVIDE entries for all undefined PS1 RAM symbols (ROCK_NEO + overlays)
    combined_und = still_und | all_ovl_und
    ld_lines = ["/* Auto-generated by gen_psx_tables.py */\n"]
    mapped_data = 0
    unmapped_und = []
    for name in sorted(combined_und):
        addr = None
        if name in ovl_data_provides:
            addr = ovl_data_provides[name]
        else:
            m = re.match(r"^D_80([01][0-9A-Fa-f]{5})$", name)
            if m:
                addr = 0x80000000 + int(m.group(1), 16)
                # Special case: an overlay referencing a ROCK_NEO function via D_800xxxxx (e.g., D_80013420)
                if addr in func_entries:
                    ld_lines.append(f"PROVIDE({name} = {func_entries[addr]});\n")
                    mapped_data += 1
                    continue
            elif name in sym_addrs:
                saddr, is_func, is_abs = sym_addrs[name]
                if not is_func and 0x80010000 <= saddr < 0x80200000:
                    addr = saddr
        if addr is not None:
            off = addr - 0x80000000
            ld_lines.append(f"PROVIDE({name} = g_psx_ram + 0x{off:06X});\n")
            mapped_data += 1
        else:
            unmapped_und.append(name)

    os.makedirs(os.path.dirname(os.path.abspath(args.out_ld)), exist_ok=True)
    with open(args.out_ld, "w") as f:
        f.writelines(ld_lines)

    # 2. C-defined .sdata/.sbss variables in ROCK_NEO
    cvar_entries = {}
    for name in sorted(def_data):
        addr = None
        m = re.match(r"^D_80([01][0-9A-Fa-f]{5})$", name)
        if m:
            addr = 0x80000000 + int(m.group(1), 16)
        elif name in sym_addrs and not sym_addrs[name][1]:
            saddr = sym_addrs[name][0]
            if 0x80010000 <= saddr < 0x80200000:
                addr = saddr
        if addr is not None:
            cvar_entries[addr] = name

    # 3. Emit psx_reloc_table.c
    c_lines = [
        "/* Auto-generated by gen_psx_tables.py */\n",
        "#include <stdint.h>\n",
        "#include <stddef.h>\n\n",
        "typedef struct { uint32_t psx_addr; void *arm_ptr; } PsxRelocEntry;\n",
        "typedef struct {\n",
        "    const char *name;\n",
        "    int stage_no;\n",
        "    uint32_t data_vram_start;\n",
        "    uint32_t data_vram_end;\n",
        "    const PsxRelocEntry *func_map;\n",
        "    size_t func_map_count;\n",
        "    uint32_t palette_table;\n",
        "} PsxOverlayDesc;\n\n",
    ]
    for addr, cname in sorted(func_entries.items()):
        c_lines.append(f"extern void {cname}(void);\n")
    for addr, cname in sorted(cvar_entries.items()):
        c_lines.append(f"extern char {cname}[];\n")
    for name, _, _, _, omap in overlays:
        for addr, cname in sorted(omap.items()):
            c_lines.append(f"extern void {cname}(void);\n")

    c_lines.append("\nconst PsxRelocEntry g_rock_neo_func_map[] = {\n")
    for addr, cname in sorted(func_entries.items()):
        c_lines.append(f"    {{ 0x{addr:08X}u, (void *)(uintptr_t)&{cname} }},\n")
    c_lines.append("};\n")
    c_lines.append(f"const size_t g_rock_neo_func_map_count = {len(func_entries)}u;\n\n")

    c_lines.append("const PsxRelocEntry g_rock_neo_cvar_map[] = {\n")
    for addr, cname in sorted(cvar_entries.items()):
        c_lines.append(f"    {{ 0x{addr:08X}u, (void *)(uintptr_t)&{cname} }},\n")
    c_lines.append("};\n")
    c_lines.append(f"const size_t g_rock_neo_cvar_map_count = {len(cvar_entries)}u;\n\n")

    for name, _, _, _, omap in overlays:
        c_lines.append(f"static const PsxRelocEntry g_ovl_{name}_funcs[] = {{\n")
        for addr, cname in sorted(omap.items()):
            c_lines.append(f"    {{ 0x{addr:08X}u, (void *)(uintptr_t)&{cname} }},\n")
        c_lines.append("};\n\n")

    c_lines.append("const PsxOverlayDesc g_psx_overlays[] = {\n")
    for name, stage_no, dstart, dend, omap in overlays:
        c_lines.append(f'    {{ "{name}", {stage_no}, 0x{dstart:08X}u, 0x{dend:08X}u, g_ovl_{name}_funcs, {len(omap)}u, 0x{palette_tables.get(name, 0):08X}u }},\n')
    c_lines.append("};\n")
    c_lines.append(f"const size_t g_psx_overlay_count = {len(overlays)}u;\n")

    os.makedirs(os.path.dirname(os.path.abspath(args.out_c)), exist_ok=True)
    with open(args.out_c, "w") as f:
        f.writelines(c_lines)

    print(f"gen_psx_tables: mapped {mapped_data} RAM syms, {len(func_entries)} ROCK_NEO funcs, {len(cvar_entries)} C vars, {len(overlays)} overlays; external={len(unmapped_und)}")


if __name__ == "__main__":
    main()
