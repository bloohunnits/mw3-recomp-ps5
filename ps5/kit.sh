#!/bin/bash
# In the container, after link_split.sh: kit/ and setup.bin, what a PS5 needs to make game_code.so from the player's own disc. Nothing here comes from the disc.
# /w: Project 8's builder volume, read only (the PS5 compiler as libraries). Out: /b/pack
set -euo pipefail
T=/ps5/mw3/ps5; X=/ps5/mw3/src/XenonRecomp; S=/ps5/mw3/src; export V=/ps5/src/PS5_Vulkan SDK=/ps5/p8_port/sdk; N=$V/tooling/native; C=/w/ps5-clang; B=/b/split; export PS5_PAYLOAD_SDK=$SDK; G=$SDK/target; K=/b/pack/kit; TOOL=$B/ps5-native-tool
rm -rf /b/pack /gen /inc /tmp/f; mkdir -p $K /gen /tmp/f /b/setup /inc; cp $S/ppc_mw3/*.{cpp,h} /gen/; rm /gen/stubs_generated.cpp
FLG="-march=znver2 -fPIC -ffunction-sections -fdata-sections -fvisibility=hidden -w -O3 -DNDEBUG -fwrapv -ffp-contract=off -fexceptions -fcxx-exceptions -frtti -fasynchronous-unwind-tables -g0 -DMW2_TRACE_INDIRECT=1 -DMW3_PS5=1 -DMW3_TITLE=1 -DMAP_NORESERVE=0"
INC="-I/gen -I$X/thirdparty/simde -I$X/thirdparty/simde/simde -isystem $T/ps5-shim -include $S/runtime/mmio_hook.h"; export FLG INC; cd /tmp/f
touch /gen/X.cpp; sh $V/tooling/prospero-clang18 -### -x c++ -std=gnu++20 $FLG $INC -c /gen/X.cpp -o x.o 2>&1 | grep -- '"-cc1"' > line || true; rm /gen/X.cpp
ls /gen/*.cpp | xargs -P4 -I{} sh -c 'sh $V/tooling/prospero-clang18 -x c++ -std=gnu++20 $FLG $INC -M -MF /tmp/f/$(basename {}).d {}'
python3 /ps5/project8-ps5/tools/make_kit.py line /tmp/f $K
cp $B/game_glue.o $T/split/game.ld $T/split/game.map $T/setup/MW3.toml $T/setup/shared_head.h $X/XenonUtils/ppc_context.h $K/; cp $T/setup/montserrat.raw $K/font.raw; cp $T/setup/art/background.raw $K/; cp $T/setup/art/icon0.png /b/pack/
sha256sum $S/mw3/tu0/default.xex | cut -c1-64 > $K/disc.sha256
(cd $K; { ls | grep -v '\.raw$' | grep -v version.txt | sort | xargs sha256sum; echo builder 1; } | sha256sum | cut -c1-32 > version.txt)
cd /b/setup; COM="-target x86_64-unknown-freebsd9 -D__PROSPERO__=1 -D__SCE__=1 -fshort-wchar -fPIC -femulated-tls -fno-stack-protector -march=znver2 -nostdlibinc -O2 -w"
for f in compiler_files linker; do [ $f.o -nt $T/setup/$f.cpp ] || /usr/lib/llvm-18/bin/clang++ $COM -nostdinc++ -isystem $G/include/c++/v1 -isystem $G/include -std=c++17 -fno-rtti -fno-exceptions -I$C/include -c $T/setup/$f.cpp -o $f.o & done
H="-I$X/XenonRecomp -I$X/XenonUtils -I$X/XenonAnalyse"; for d in fmt/include tomlplusplus/include xxHash simde simde/simde disasm tiny-AES-c TinySHA1 libmspack/libmspack/mspack .; do H+=" -I$X/thirdparty/$d"; done
CXX="$SDK/bin/prospero-clang++ -std=gnu++20 -O2 -march=znver2 -fPIC -fexceptions -w"; for f in setup disc loading convert shared; do $CXX -c $T/setup/$f.cpp -o $f.o; done; wait
mkdir -p x; $CXX $H -Dmain=analyse_main -c $X/XenonAnalyse/main.cpp -o x/a_main.o; $CXX $H -c $X/XenonAnalyse/function.cpp -o x/a_function.o
$CXX $H -include $X/XenonRecomp/pch.h -Dmain=recomp_main -c $X/XenonRecomp/main.cpp -o x/r_main.o; for f in recompiler register_flow test_recompiler recompiler_config; do $CXX $H -include $X/XenonRecomp/pch.h -c $X/XenonRecomp/$f.cpp -o x/r_$f.o & done
for f in disasm xex image xdbf_wrapper xex_patcher memory_mapped_file; do $CXX $H -c $X/XenonUtils/$f.cpp -o x/u_$f.o & done; $CXX $H -c $X/thirdparty/fmt/src/format.cc -o x/fmt.o; wait
for f in disasm/disasm disasm/ppc-dis tiny-AES-c/aes xxHash/xxhash libmspack/libmspack/mspack/lzxd; do $SDK/bin/prospero-clang -O2 -march=znver2 -fPIC -w $H -c $X/thirdparty/$f.c -o x/c_$(basename $f).o; done
for f in screen fast_heap missing paths; do sh $V/tooling/prospero-clang18 -std=gnu17 -O2 -fPIC -march=znver2 -w -c $T/setup/$f.c -o $f.o; done
source $V/tools/radv-link.sh; radv_link_recipe /b/v $SDK /deps/native/radv-release/lib/libvulkan_radeon.ps5.a
for n in fork link pathconf isatty mkstemp readlink setsid vfork realpath getcwd strsignal getpwnam_r statfs symlink wait4; do radv_link_flags+=("--defsym=$n=no_$n"); done
for n in posix_madvise fstatfs umask getpwuid; do if $SDK/bin/llvm-nm --defined-only $G/lib/libps5platform.a 2>/dev/null | grep -q " T ps5_$n\$" && [[ ! " ${radv_link_flags[*]} " =~ "--defsym=$n=" ]]; then radv_link_flags+=("--defsym=$n=ps5_$n"); fi; done
echo '{ local: statfs; symlink; wait4; strsignal; getpwnam_r; sysconf; sbrk; ffs; realpath; getcwd; isatty; fork; link; pathconf; mkstemp; readlink; setsid; vfork; };' > local.map
$SDK/bin/prospero-clang -O2 -fPIC -c /ps5/project8-ps5/src/not_on_ps5.c -o not_on_ps5.o
/usr/bin/ld.lld-18 -m elf_x86_64 -pie -z max-page-size=0x4000 -mllvm -emulated-tls --hash-style=gnu "${radv_linker_script[@]}" --eh-frame-hdr --gc-sections "${radv_link_flags[@]}" --version-script $N/app-symbols.map --exclude-libs=ALL --version-script local.map \
  --no-dynamic-linker --error-limit=0 -e _start -o pie.elf $B/app_crt_trace.o setup.o disc.o loading.o convert.o shared.o x/*.o screen.o compiler_files.o linker.o fast_heap.o missing.o paths.o not_on_ps5.o /w/app/emutls.o \
  --start-group $C/lib/*.a $G/lib/libc++experimental.a $G/lib/libiconv.a --end-group $B/libSceAgc.so $B/libSceAgcDriver.so "${radv_link_inputs[@]}" --as-needed $G/lib/*.so > link.log 2>&1 || { grep -E "error|undefined" link.log | sort | uniq -c | sort -rn | head -30 | cut -c1-200; echo "SETUP LINK FAILED"; exit 1; }
echo "imports an app cannot get: $(comm -23 <($SDK/bin/llvm-nm -D --undefined-only pie.elf | awk '$1=="U"{sub(/@.*/,"",$2);print $2}' | sort -u) <(for l in $G/lib/*.so $B/libSceAgc.so $B/libSceAgcDriver.so; do case ${l##*/} in libkernel_sys.so|libScePosixForWebKit.so) continue;; esac; $SDK/bin/llvm-nm -D --defined-only $l 2>/dev/null | awk '{print $NF}'; done | sort -u) | tr '\n' ' ')"
$TOOL link --in pie.elf --out setup.elf --stub-dir $G/lib --stub $B/libSceAgc.so --stub $B/libSceAgcDriver.so --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf | grep -v ^sha || true
$TOOL self --sign --in setup.elf --out /b/pack/setup.bin --magic 0x1D3D154F | grep -v ^sha || true; $TOOL self --inspect --file /b/pack/setup.bin | grep integrity; ls -la /b/pack $K
