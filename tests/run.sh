#!/bin/sh
# Simulation tests. Run from the project root. Needs clang, python3 and 32-bit libc (gcc-multilib).
set -e
M=mm-decomp; B=build/tests; mkdir -p $B
CF="-m32 -fno-pic -O1 -g -fno-builtin -D_LANGUAGE_C -DNON_MATCHING -nostdinc -Iinclude -Iinclude/dummy_headers -I$M/include -I$M/src -I$M/extracted/n64-us -idirafter include/libc -idirafter $M/include/libc -DF3DEX_GBI_2 -DF3DEX_GBI_PL -DGBI_DOWHILE -w -ffunction-sections -fdata-sections"
python3 tests/gen.py $M $B/vanilla.c
{ cat $M/src/overlays/actors/ovl_En_Test4/z_en_test4.c; echo 'void test_reset_loaded(void) { sIsLoaded = false; }'; } > $B/test4.c
clang $CF -I$M/src/overlays/actors/ovl_En_Test4 -c $B/test4.c -o $B/test4.o
clang $CF -c $B/vanilla.c -o $B/vanilla.o
clang $CF -c src/realtime.c -o $B/realtime.o
clang $CF -c tests/sim.c -o $B/sim.o
clang -m32 -no-pie -Wl,--gc-sections $B/*.o -o $B/sim
$B/sim
