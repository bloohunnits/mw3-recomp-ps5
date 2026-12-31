#!/bin/bash
# In the container: every piece of the game's code with LLVM 18, the version the setup on the PS5 has. cc18.sh -> /b/gm18
V=/ps5/src/PS5_Vulkan; export PS5_PAYLOAD_SDK=/ps5/p8_port/sdk V; S=/ps5/mw3/src; mkdir -p /b/gm18; cd /b/gm18
export FLG="-march=znver2 -fPIC -ffunction-sections -fdata-sections -fvisibility=hidden -w -O3 -DNDEBUG -fwrapv -ffp-contract=off -fexceptions -fcxx-exceptions -frtti -fasynchronous-unwind-tables -g0 -DMW2_TRACE_INDIRECT=1 -DMW3_PS5=1 -DMW3_TITLE=1 -DMAP_NORESERVE=0 -I$S/ppc_mw3 -I$S/XenonRecomp/thirdparty/simde -I$S/XenonRecomp/thirdparty/simde/simde -isystem /ps5/mw3/ps5/ps5-shim -include $S/runtime/mmio_hook.h"
time ls $S/ppc_mw3/*.cpp | nice xargs -P4 -I{} sh -c 'o=$(basename {}).o; [ -f $o ] || sh $V/tooling/prospero-clang18 -x c++ -std=gnu++20 $FLG -c {} -o $o 2>$o.err || { echo "BAD {}"; head -3 $o.err; rm -f $o; }' | head -20
ls *.o | wc -l; du -sh .
