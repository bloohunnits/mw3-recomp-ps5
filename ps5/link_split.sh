#!/bin/bash
[ -n "$LOCKED" ] || { export LOCKED=1; exec flock /b/build.lock bash "$0" "$@"; }   # one build at a time in this tree
# In the container, after build.sh: links, signs and lays out /b/app/PPSA99133 (without the game's files). From THUG 1's driver_app.sh.
set -euo pipefail
ID=${SPLIT_ID:-PPSA99134}; T=/ps5/mw3/ps5; V=/ps5/src/PS5_Vulkan; N=$V/tooling/native; SDK=/ps5/p8_port/sdk; export PS5_PAYLOAD_SDK=$SDK; CC=$SDK/bin/prospero-clang
mkdir -p /b/split /b/v; cd /b/split; rm -f pie.elf; ln -sfn $V/tooling /b/v/tooling; mkdir -p /b/v/build; TOOL=/b/split/ps5-native-tool
[ -x $TOOL ] || clang++ -std=c++20 -O2 $N/native_app_builder.cpp $N/self_container.cpp $N/elf_object.cpp $N/sce_module_writer.cpp -lz -o $TOOL
F="-march=znver2 -O2 -fPIC -ffunction-sections -fdata-sections -isystem $T/ps5-shim"
G="-DMW3_SPLIT_APP=1"; for c in main_ps5 paths_ps5 fast_clock tv_ps5 log_ps5; do $SDK/bin/prospero-clang++ -std=gnu++20 $F -D__BSD_VISIBLE=1 $G -c $T/$c.cpp -o $c.o; done
sed -E 's/define P8_TEXT_END 0x[0-9A-F]+/define P8_TEXT_END 0x8000000/' $T/kit/app_crt_trace.cpp > app_crt_trace.cpp
for c in app_crt_trace.cpp $N/app_cpp_runtime.cpp; do sh $V/tooling/prospero-clang18 -std=c++20 -O2 -fno-exceptions -fno-rtti -c $c -o $(basename $c .cpp).o; done
stub() { sh $V/tooling/prospero-clang18 -std=c11 -O2 -fPIC -c "$V/vendor/ps5/sdk/stubs/$2" -o $1.stub.o; $SDK/bin/prospero-lld --shared -soname $1.prx -o $1.so $1.stub.o; }
stub libSceAgc agc_canary_link_stub.c; stub libSceAgcDriver agc_driver_canary_link_stub.c
source $V/tools/radv-link.sh; radv_link_recipe /b/v $SDK /deps/native/radv-release/lib/libvulkan_radeon.ps5.a
W="clock_gettime sceVideoOutOpen sceVideoOutSubmitFlip fprintf vfprintf printf fwrite fputs fputc putc putchar puts open fopen freopen stat lstat mkdir rename unlink remove rmdir access opendir truncate statvfs"
for w in $W; do radv_link_flags+=(--wrap=$w); done
$CC -O2 -fPIC -c $T/not_on_ps5.c -o not_on_ps5.o; $CC -std=gnu11 -march=znver2 -O2 -fPIC -w -c $T/sdl3-ps5/platform.c -o platform_sdl.o
sed -E 's/(define EMUTLS_SKIP_DESTRUCTOR_ROUNDS) 0/\1 2/' /ps5/src/PS5_PayloadSDK/libc/emutls.c > emutls.c; grep -q 'ROUNDS 2' emutls.c; python3 $T/fast_tls.py emutls.c; $CC -O2 -fPIC -fvisibility=hidden -w -c emutls.c -o emutls.o
{ echo '{ local: ps5_log_start; ps5_log_drain; mw3_main; mw3_exit; mw3_dump_threads; mw3_thread_place; mw3_thread_sample; ps5_relative_root;'; for w in $W; do echo " __wrap_$w;"; done; for n in fnmatch isatty mkstemp pathconf readlink setsid vfork ${NOT:-}; do echo " $n;"; radv_link_flags+=("--defsym=$n=no_$n"); done; echo '};'; } > local.map
M=/dev/null; O=; [ ! -f /b/merged.list ] || { M=/b/merged.list; O=/b/merged.o; }
for o in $(grep -vxFf $M /b/list.txt); do case $o in */runtime/main.cpp.o) $SDK/bin/llvm-objcopy --redefine-sym main=mw3_main /b/out/$o mw3_main.o; O="$O mw3_main.o";; *) O="$O /b/out/$o";; esac; done
A=$(find /b/out /b/out/_deps -name "*.a" ! -name libppc_recomp.a | sort -u | tr "\n" " ")
python3 $T/split/split.py /b/split
for f in game_glue app_glue; do $CC -fPIC -c $f.s -o $f.o; done
for f in game_loader game_loader_ps5 connect; do $CC -std=gnu11 -O2 -fPIC -fvisibility=hidden -c $T/split/$f.c -o $f.o; done
O="$O app_glue.o game_loader.o game_loader_ps5.o connect.o"
if [ -z "${NOGAME:-}" ]; then rm -rf gm; mkdir gm; (cd gm; $SDK/bin/llvm-ar x /b/out/libppc_recomp.a)
/usr/bin/ld.lld-18 -m elf_x86_64 -shared -z max-page-size=0x4000 -z now --hash-style=both --no-gc-sections -T $T/split/game.ld -soname game_code.so --version-script=$T/split/game.map -o game_code.full.so game_glue.o gm/*.o > link-game.log 2>&1 || { sort link-game.log | uniq -c | sort -rn | head -20; exit 1; }
$SDK/bin/llvm-strip -s game_code.full.so -o game_code.so; ls -la game_code.so; fi
/usr/bin/ld.lld-18 -m elf_x86_64 -pie -z max-page-size=0x4000 -mllvm -emulated-tls --hash-style=gnu "${radv_linker_script[@]}" --eh-frame-hdr --gc-sections "${radv_link_flags[@]}" \
  --version-script $N/app-symbols.map --exclude-libs=ALL --version-script local.map --no-dynamic-linker --error-limit=0 -e _start -o pie.elf \
  app_crt_trace.o not_on_ps5.o emutls.o main_ps5.o paths_ps5.o fast_clock.o tv_ps5.o log_ps5.o platform_sdl.o $O --start-group $A $SDK/target/lib/libiconv.a --end-group libSceAgc.so libSceAgcDriver.so "${radv_link_inputs[@]}" --as-needed $SDK/target/lib/*.so > link.log 2>&1 || true
[ -f pie.elf ] || { grep -E "error|undefined" link.log | sort | uniq -c | sort -rn | head -70 | cut -c1-220; echo "LINK FAILED"; exit 1; }
echo "imports an app cannot get: $(comm -23 <($SDK/bin/llvm-nm -D --undefined-only pie.elf | awk '$1=="U"{sub(/@.*/,"",$2);print $2}' | sort -u) <(for l in $SDK/target/lib/*.so libSceAgc.so libSceAgcDriver.so; do case ${l##*/} in libkernel_sys.so|libScePosixForWebKit.so) continue;; esac; $SDK/bin/llvm-nm -D --defined-only $l 2>/dev/null | awk '{print $NF}'; done | sort -u) | tr '\n' ' ')"
$SDK/bin/llvm-nm -C pie.elf > pie.sym
$TOOL link --in pie.elf --out eboot.elf --stub-dir $SDK/target/lib --stub libSceAgc.so --stub libSceAgcDriver.so --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf | grep -v ^sha || true
echo "functions of the game in the app: $($SDK/bin/llvm-nm pie.elf | grep -c ' [TtWw] __imp__sub_' || true)"; mkdir -p $ID/sce_module; $TOOL self --sign --in eboot.elf --out $ID/eboot.bin --magic 0x1D3D154F | grep -v ^sha || true
cp $T/kit/libc.prx $ID/sce_module/; cp -r $T/app/sce_sys $ID/; $TOOL self --inspect --file $ID/eboot.bin | tail -2; ls -la $ID
