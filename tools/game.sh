# Converts the game's program from your disc to C++ with the setup's own converter, and compiles it with the setup's own compiler and options. This code is made from the game: never share it.
mkdir -p $K $G
place() ( set -e; g++ -std=gnu++20 -O2 -w -I$R/src/setup $R/tools/place_here.cpp $R/src/setup/disc.cpp -o $G/place_here; rm -rf $G/disc; $G/place_here /disc.iso $XEX_SHA256 $G/disc )
if [ -f /disc/default.xex ]; then D=/disc; elif [ -f /disc.iso ]; then have disc $XEX_SHA256 || { run disc place; mark disc $XEX_SHA256; }; D=$G/disc; else echo "Docker cannot see your disc image. Put it in this project's disc folder, or share its folder in Docker's settings."; exit 1; fi
echo "$XEX_SHA256  $D/default.xex" | sha256sum -c --quiet || { echo "This is not the supported release (Xbox 360, USA and Europe). See docs/install.md."; exit 1; }

if [ ! -f $C/include/clang/Basic/Version.h ]; then   # the compiler the PS5 will use; its headers are needed here too
  [ -f $R/clang/ps5-clang.zip ] || { echo "clang/ps5-clang.zip is missing. See clang/README.txt."; exit 1; }
  rm -rf $C /tmp/pc; mkdir -p $C /tmp/pc; unzip -q $R/clang/ps5-clang.zip -d /tmp/pc
  z=$(find /tmp/pc -name '*.tar.zst' | head -1); if [ -n "$z" ]; then (cd $C && cmake -E tar xf "$z"); else cp -r /tmp/pc/. $C/; fi
  [ -d $C/include ] || { d=$(dirname "$(find $C -maxdepth 3 -type d -name include | head -1)"); mv $d/* $C/; }; rm -rf /tmp/pc
fi

XR=$W/src/XenonRecomp; XT=$XR/thirdparty; XI="-I$XR/XenonRecomp -I$XR/XenonUtils -I$XR/XenonAnalyse"; for d in fmt/include tomlplusplus/include xxHash simde simde/simde disasm tiny-AES-c TinySHA1 libmspack/libmspack/mspack .; do XI+=" -I$XT/$d"; done
# converter <C++ compiler and options> -- <C compiler and options>: XenonRecomp's objects in x/, its two programs as functions. Also used by setup.sh for the PS5.
converter() (
  set -e; local cxx= f; while [ "$1" != -- ]; do cxx+=" $1"; shift; done; shift; rm -rf x; mkdir x
  { echo "$cxx $XI -Dmain=analyse_main -c $XR/XenonAnalyse/main.cpp -o x/a_main.o"; echo "$cxx $XI -c $XR/XenonAnalyse/function.cpp -o x/a_function.o"
    echo "$cxx $XI -include $XR/XenonRecomp/pch.h -Dmain=recomp_main -c $XR/XenonRecomp/main.cpp -o x/r_main.o"
    for f in recompiler register_flow test_recompiler recompiler_config; do echo "$cxx $XI -include $XR/XenonRecomp/pch.h -c $XR/XenonRecomp/$f.cpp -o x/r_$f.o"; done
    for f in disasm xex image xdbf_wrapper xex_patcher memory_mapped_file; do echo "$cxx $XI -c $XR/XenonUtils/$f.cpp -o x/u_$f.o"; done; echo "$cxx $XI -c $XT/fmt/src/format.cc -o x/fmt.o"
    for f in disasm/disasm disasm/ppc-dis tiny-AES-c/aes xxHash/xxhash libmspack/libmspack/mspack/lzxd; do echo "$* $XI -c $XT/$f.c -o x/c_$(basename $f).o"; done; } | xargs -P$JOBS -d '\n' -n1 sh -c
)
convert() (
  set -e; mkdir -p $G/host; cd $G/host; converter clang++ -std=gnu++20 -O2 -w -- clang -O2 -w
  clang++ -std=gnu++20 -O2 -w $R/tools/convert_here.cpp $R/src/setup/convert.cpp $R/src/setup/shared.cpp x/*.o -o ../convert_here
  rm -rf $G/work; mkdir -p $G/work/gen; cp $D/default.xex $R/src/setup/MW3.toml $G/work/; $G/convert_here $G/work $XR/XenonUtils/ppc_context.h $R/src/setup/shared_head.h
  # where the runtime looks for it
  rm -rf $X/ppc_mw3 $X/mw3/tu0; mkdir -p $X/mw3/tu0; cp -r $G/work/gen $X/ppc_mw3; cp $D/default.xex $X/mw3/tu0/; cp $G/work/mw3_switch_tables.toml $X/config/
  export MW2_TITLE=mw3 MW2_VERSION=tu0; cd $X; python3 tools/xexdump.py mw3/tu0/default.xex mw3/tu0/default.pe; python3 tools/genshared.py; python3 tools/gen_kernel_stubs.py
  cmp ppc_mw3/ppc_recomp_shared.h $G/work/gen/ppc_recomp_shared.h   # the setup's way to make it and mw3-recomp's own agree
)
key=$({ cat $R/src/setup/{MW3.toml,convert.cpp,shared.cpp,shared_head.h} $R/tools/convert_here.cpp; echo $XENON_REV; sha256sum < $X/patches/xenonrecomp-mw2.patch; } | sha256sum | cut -c1-32)
have converted $key && [ -d $X/ppc_mw3 ] || { run convert convert; mark converted $key; }
( cd $X; MW2_TITLE=mw3 MW2_VERSION=tu0 python3 tools/gen_kernel_stubs.py > $LOG/stubs.log )   # follows the runtime, not the disc
echo "$(ls $G/work/gen/*.cpp | wc -l) parts"

# How the game's converted code is compiled, as plain compiler options, and every header it needs in one file.
# The names on the right are only names inside the kit, from the first builds. They count for kit/version.txt: changing one makes every player's PS5 build the game again.
NAMES="$X=/ps5/mw3/src $R/src/shim=/ps5/mw3/ps5/ps5-shim $SDK=/ps5/p8_port/sdk"
kit() (
  set -e; export PS5_PAYLOAD_SDK=$SDK; rm -rf $K /gen /tmp/f; mkdir -p $K /tmp/f; cp -r $G/work/gen /gen; cd /tmp/f
  export FLG="-march=znver2 -fPIC -ffunction-sections -fdata-sections -fvisibility=hidden -w -O3 -DNDEBUG -fwrapv -ffp-contract=off -fexceptions -fcxx-exceptions -frtti -fasynchronous-unwind-tables -g0 -DMW2_TRACE_INDIRECT=1 -DMW3_PS5=1 -DMW3_TITLE=1 -DMAP_NORESERVE=0"
  export INC="-I/gen -I$X/XenonRecomp/thirdparty/simde -I$X/XenonRecomp/thirdparty/simde/simde -isystem $R/src/shim -include $X/runtime/mmio_hook.h"
  touch /gen/X.cpp; sh $V/tooling/prospero-clang18 -### -x c++ -std=gnu++20 $FLG $INC -c /gen/X.cpp -o x.o 2>&1 | grep -- '"-cc1"' > line || true; rm /gen/X.cpp
  ls /gen/*.cpp | xargs -P$JOBS -I{} sh -c 'sh $V/tooling/prospero-clang18 -x c++ -std=gnu++20 $FLG $INC -M -MF /tmp/f/$(basename {}).d {}'
  python3 $R/tools/make_kit.py line /tmp/f $K $NAMES
  if tr -d '\0' < $K/headers.pack | grep -aqE 'sub_[0-9A-F]{8}'; then echo "error: code of the game is in headers.pack"; exit 1; fi
)
compile() (
  set -e; cd $G; g++ -std=gnu++20 -O1 -w -fno-rtti -I/usr/lib/llvm-18/include -I$R/src/setup $R/tools/compile_here.cpp $R/src/setup/compiler_files.cpp -o compile_here -L/usr/lib/llvm-18/lib -Wl,--start-group $(ls /usr/lib/llvm-18/lib/libclang{CodeGen,Frontend,Driver,Parse,Sema,Edit,Analysis,ASTMatchers,AST,Lex,Basic,Serialization,APINotes,Support}.a) -Wl,--end-group -lLLVM-18 -lpthread
  rm -rf objects; mkdir objects; ./compile_here $K $G/work/gen objects $JOBS
)
run kit kit
key="$key $(cat $K/args.txt $K/headers.pack $R/tools/compile_here.cpp $R/src/setup/compiler_files.* | sha256sum | cut -c1-16)"
have compiled "$key" || { run compile compile; mark compiled "$key"; }
