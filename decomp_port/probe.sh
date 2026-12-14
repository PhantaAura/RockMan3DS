#!/bin/sh
# B7 probe: compile the decomp's ROCK_NEO.EXE C + the ST00 overlay (with its stage_common
# files) for ARM32 as LLVM bitcode, then list every symbol nothing defines (the shim surface).
# Usage: decomp_port/probe.sh [OUTDIR]   (needs only Apple clang; reads the decomp read-only)
set -u
D=${DECOMP:-$HOME/Desktop/3DSPORTS/MegaManLegendsDecomp}
O=${1:-${TMPDIR:-/tmp}/b7probe}; mkdir -p "$O/o"
printf '#define M2CTX 1\n#define INCLUDE_ASM(F,N)\n#define INCLUDE_RODATA(F,N)\n' > "$O/pre.h"
INC="-I$D/include -I$D/include/psyq -I$D/include/rock_neo.exe -I$D/include/r3_st00 -I$D/include/stage_common -I$D/src"
STCOM=$(grep -oE "name: stcom[0-9]+" "$D/config/r3_st00/r3_st00.yaml" | sort -u | sed "s|name: |$D/src/stage_common/|;s|$|.c|")
: > "$O/errors.txt"
for f in "$D"/src/rock_neo.exe/*.c "$D"/src/r3_st00/*.c $STCOM; do
  b=$(basename "$f" .c)
  # GTE inline asm is MIPS; drop its clobber lists so the ARM front end accepts it (bitcode only).
  clang --target=armv6k-none-eabi -E -w -include "$O/pre.h" $INC "$f" 2>/dev/null \
    | perl -0pe 's/:\s*(?:"\$[^"]*"\s*,?\s*)+\)/)/g' > "$O/o/$b.i"
  clang --target=armv6k-none-eabi -c -emit-llvm -O1 -w -Wno-error=implicit-function-declaration \
    "$O/o/$b.i" -o "$O/o/$b.bc" 2>>"$O/errors.txt" || echo "FAIL $b"
done
NM=$(xcrun -f llvm-nm)
$NM -u "$O"/o/*.bc | grep -v ':$' | awk '{print $NF}' | sort -u > "$O/und.txt"
$NM --defined-only "$O"/o/*.bc | grep -v ':$' | awk '{print $NF}' | sort -u > "$O/def.txt"
comm -23 "$O/und.txt" "$O/def.txt" > "$O/need.txt"
echo "objects: $(ls "$O"/o/*.bc | wc -l)  undefined: $(wc -l < "$O/need.txt")  D_ data: $(grep -c '^D_' "$O/need.txt")  func_: $(grep -c '^func_' "$O/need.txt")"
