#!/bin/bash
# The setup's converter on the Mac, against src/ppc_mw3. test_mac.sh <work folder>
cd ~/dev/ps5/mw3; S=$1; X=src/XenonRecomp; T=$X/thirdparty; D=$(dirname "$(find $T/disasm -name disasm.h | head -1)"); mkdir -p $S/one/gen $S/o; cp src/mw3/tu0/default.xex ps5/setup/MW3.toml $S/one/
I="-I$T/tiny-AES-c -I$T/TinySHA1 -I$T/libmspack/libmspack/mspack -I$T/disasm -I$T -I$X/XenonRecomp -I$X/XenonUtils -I$X/XenonAnalyse -I$T/fmt/include -I$T/tomlplusplus/include -I$T/xxHash -I$T/simde -I$D -I$T/simde/simde"; C="nice clang++ -std=c++20 -O2 -w $I"
$C -Dmain=analyse_main -c $X/XenonAnalyse/main.cpp -o $S/o/a.o & $C -Dmain=recomp_main -include $X/XenonRecomp/pch.h -c $X/XenonRecomp/main.cpp -o $S/o/m.o &
for f in recompiler register_flow test_recompiler recompiler_config; do $C -include $X/XenonRecomp/pch.h -c $X/XenonRecomp/$f.cpp -o $S/o/$f.o; done & wait
[ -f $S/o/xxhash.o ] || nice clang -O2 -w -c $T/xxHash/xxhash.c -o $S/o/xxhash.o
$C ps5/setup/convert.cpp ps5/setup/shared.cpp $S/t.cpp $S/o/*.o $X/build/XenonAnalyse/libLibXenonAnalyse.a $X/build/XenonUtils/libXenonUtils.a $(find $X/build -name libdisasm.a -o -name libfmt.a) -o $S/t 2>&1 | head -12
time $S/t $S/one $PWD/$X/XenonUtils/ppc_context.h ps5/setup/shared_head.h | tail -2; diff -rq $S/one/gen src/ppc_mw3 | head; ls $S/one/gen | wc -l
