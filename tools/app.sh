# The app, without any code of the game: mw3-recomp's runtime, our PS5 code and the graphics driver. Also kit/game_glue.o, which joins it to the code your PS5 makes.
mkdir -p $B; O=$W/runtime
configure() (
  set -e; source $SDK/toolchain/prospero.sh; unset DESTDIR; cd $B; H=$W/src/Vulkan-Headers/include; mkdir -p stub
  echo 'void mw3_vk_stub(void){}' > stub/s.c; $CC -c stub/s.c -o stub/s.o; $AR rcs stub/libvulkan.a stub/s.o   # the driver is linked in, no loader
  # what real play does, recorded: names and counts of our own functions. The file is named by what is in it, so a new recording compiles again.
  P=$B/profile-$(md5sum < $R/src/app/mw3.proftext | cut -c1-10).profdata; [ -f $P ] || /usr/lib/llvm-20/bin/llvm-profdata merge -o $P $R/src/app/mw3.proftext
  F="-march=znver2 -isystem $R/src/shim"
  $CMAKE -S $X -B $O -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DMW3_PS5=ON -DMW3_PROFILE=$P \
   -DMW2_TITLE=mw3 -DMW3_RECOMP_ONLY=ON -DMW3_LINK_PROBE=ON -DMW2_LTO=OFF -DBUILD_TESTING=OFF -DMW2_USE_SDL=ON -DMW2_DIAGNOSTICS=ON \
   -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DFETCHCONTENT_SOURCE_DIR_SDL3=$W/src/SDL -DFETCHCONTENT_SOURCE_DIR_FFMPEG_XMA=$W/src/ffmpeg-xma -DFETCHCONTENT_SOURCE_DIR_GSC_TOOL=$W/src/gsc-tool \
   -DVulkan_INCLUDE_DIR=$H -DVulkan_LIBRARY=$B/stub/libvulkan.a -DLIBC_HAS_ICONV_H=0 -DICONV_IN_LIBC=0 -DICONV_IN_LIBICONV=0 \
   -DCMAKE_C_FLAGS="$F -D_setjmp=setjmp -D_longjmp=longjmp -D_DONT_USE_CTYPE_INLINE_ -DMAP_NORESERVE=0 -DElfW=__ElfN -include $R/src/shim/ps5_gaps.h" -DCMAKE_CXX_FLAGS="$F -fexceptions -DMAP_NORESERVE=0 -I$H" \
   -DPS5=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_HIDAPI=OFF -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_VULKAN=ON -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_HAPTIC=OFF -DSDL_SENSOR=OFF -DSDL_POWER=OFF -DSDL_TRAY=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF \
   -DSDL_PS5_PORT_DIR=$R/src/sdl-ps5 -DSDL_PS5_PLATFORM_DIR=$R/src/sdl-ps5
  python3 -c "import json;print('\n'.join(sorted({x['output'] for x in json.load(open('$O/compile_commands.json')) if 'CMakeFiles/mw2.dir' in x['output']})))" > $B/runtime.txt; test -s $B/runtime.txt
)
runtime() ( set -e; source $SDK/toolchain/prospero.sh; unset DESTDIR; ninja -C $O -j$JOBS $(cat $B/runtime.txt) gsc_engine ffmpeg_xma SDL3-static )
# The files a frame is drawn by, optimised as one, so the calls between them are inlined. LLVM 18's linker cannot read LLVM 20's half-compiled files, so it happens here.
merged() (
  set -e; source $SDK/toolchain/prospero.sh; unset DESTDIR; mkdir -p $B/bc; cd $B; python3 $R/tools/merge.py $O $B/bc $JOBS
  /usr/lib/llvm-20/bin/llvm-link $(cat bc/list) -o bc/all.bc; $CXX -march=znver2 -O3 -fPIE -fexceptions -ffunction-sections -c bc/all.bc -o merged.o
)
run configure configure; run runtime runtime; run merged merged
app() (
  set -e; export PS5_PAYLOAD_SDK=$SDK; cd $B; S=$R/src/app; F="-march=znver2 -O2 -fPIC -ffunction-sections -fdata-sections -isystem $R/src/shim"; rm -f pie.elf
  # the runtime's objects: the merged one in place of its parts, and its main under another name
  { echo $B/merged.o; for o in $(grep -vxFf bc/objs runtime.txt); do case $o in */runtime/main.cpp.o) $SDK/bin/llvm-objcopy --redefine-sym main=mw3_main $O/$o mw3_main.o; echo $B/mw3_main.o;; *) echo $O/$o;; esac; done; } > objects.txt
  find $O -name '*.a' ! -name libppc_recomp.a | sort > libraries.txt; ls $G/objects/*.o > game.txt; sed "s#^#$O/#" runtime.txt > names.txt
  python3 $R/tools/split.py $B $SDK/bin/llvm-nm game.txt names.txt $X; for f in game_glue app_glue; do $CC -fPIC -c $f.s -o $f.o; done; cp game_glue.o $K/
  for f in game_loader game_loader_ps5 connect; do $CC -std=gnu11 -O2 -fPIC -fvisibility=hidden -c $R/src/split/$f.c -o $f.o; done
  for c in main_ps5 paths_ps5 fast_clock tv_ps5 log_ps5; do $SDK/bin/prospero-clang++ -std=gnu++20 $F -D__BSD_VISIBLE=1 -DMW3_SPLIT_APP=1 -I$X -c $S/$c.cpp -o $c.o; done
  $CC -std=gnu11 -march=znver2 -O2 -fPIC -w -c $R/src/sdl-ps5/platform.c -o platform_sdl.o; $CC -O2 -fPIC -c $S/not_on_ps5.c -o not_on_ps5.o
  for c in $S/app_crt_trace $N/app_cpp_runtime; do sh $V/tooling/prospero-clang18 -std=c++20 -O2 -fno-exceptions -fno-rtti -c $c.cpp -o $(basename $c).o; done
  sed -E 's/(define EMUTLS_SKIP_DESTRUCTOR_ROUNDS) 0/\1 2/' $W/src/PS5_PayloadSDK/libc/emutls.c > emutls.c; grep -q 'ROUNDS 2' emutls.c; $CC -O2 -fPIC -fvisibility=hidden -w -c emutls.c -o emutls_setup.o; python3 $S/fast_tls.py emutls.c; $CC -O2 -fPIC -fvisibility=hidden -w -c emutls.c -o emutls.o
  stub() { sh $V/tooling/prospero-clang18 -std=c11 -O2 -fPIC -c "$V/vendor/ps5/sdk/stubs/$2" -o $1.stub.o; $SDK/bin/prospero-lld --shared -soname $1.prx -o $1.so $1.stub.o; }; stub libSceAgc agc_canary_link_stub.c; stub libSceAgcDriver agc_driver_canary_link_stub.c
  source $V/tools/radv-link.sh; radv_link_recipe $V $SDK $V/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a
  # our own versions stand in front of these: the picture's clock, the log, and paths that are not whole
  OURS="clock_gettime sceVideoOutOpen sceVideoOutSubmitFlip fprintf vfprintf printf fwrite fputs fputc putc putchar puts open fopen freopen stat lstat mkdir rename unlink remove rmdir access opendir truncate statvfs"
  { echo '{ local: ps5_log_start; ps5_log_drain; mw3_main; mw3_exit; mw3_dump_threads; mw3_thread_place; mw3_thread_sample; ps5_relative_root;'; for n in $OURS; do echo " __wrap_$n;"; done; for n in fnmatch isatty mkstemp pathconf readlink setsid vfork; do echo " $n;"; done; echo '};'; } > local.map
  for n in $OURS; do radv_link_flags+=(--wrap=$n); done; for n in fnmatch isatty mkstemp pathconf readlink setsid vfork; do radv_link_flags+=("--defsym=$n=no_$n"); done
  # LLVM 18's linker: 20's turns the driver's optional commands into imports, 18's leaves them empty as the driver expects
  /usr/bin/ld.lld-18 -m elf_x86_64 -pie -z max-page-size=0x4000 -mllvm -emulated-tls --hash-style=gnu "${radv_linker_script[@]}" --eh-frame-hdr --gc-sections "${radv_link_flags[@]}" \
    --version-script $N/app-symbols.map --exclude-libs=ALL --version-script local.map --no-dynamic-linker --error-limit=0 -e _start -o pie.elf app_crt_trace.o not_on_ps5.o emutls.o main_ps5.o paths_ps5.o fast_clock.o tv_ps5.o log_ps5.o platform_sdl.o \
    $(cat objects.txt) app_glue.o game_loader.o game_loader_ps5.o connect.o --start-group $(cat libraries.txt) $T/lib/libiconv.a --end-group libSceAgc.so libSceAgcDriver.so "${radv_link_inputs[@]}" --as-needed $T/lib/*.so
  no_missing_imports pie.elf; if $SDK/bin/llvm-nm -a pie.elf | grep -qE ' __imp__sub_[0-9A-F]{8}$'; then echo "error: code of the game is in the app"; exit 1; fi
  sign pie.elf eboot.bin
)
# Imports that only modules an app cannot load would give: they would be address 0 on the console, so there must be none.
no_missing_imports() {
  local none; none=$(comm -23 <($SDK/bin/llvm-nm -D --undefined-only $1 | awk '$1=="U"{sub(/@.*/,"",$2);print $2}' | sort -u) <(for l in $T/lib/*.so $B/libSceAgc.so $B/libSceAgcDriver.so; do case ${l##*/} in (libkernel_sys.so|libScePosixForWebKit.so) continue;; esac; $SDK/bin/llvm-nm -D --defined-only $l 2>/dev/null | awk '{print $NF}'; done | sort -u))
  [ -z "$none" ] || { echo "error: the PS5 does not give apps these functions: $none"; return 1; }
}
sign() { $TOOL link --in $1 --out $1.app --stub-dir $T/lib --stub $B/libSceAgc.so --stub $B/libSceAgcDriver.so --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf; $TOOL self --sign --in $1.app --out $2 --magic 0x1D3D154F; $TOOL self --inspect --file $2 | grep 'integrity: valid'; }
run app app
# The setup's last step, here: the game's code joined as your PS5 will do it, and everything it asks for is in the app. game_code.so stays in the work folder.
join() (
  set -e; cd $G; cp $R/src/split/game.ld $R/src/split/game.map $K/
  /usr/bin/ld.lld-18 -m elf_x86_64 -shared -s -z max-page-size=0x4000 -z now --hash-style=both --no-gc-sections -T $K/game.ld -soname game_code.so --version-script=$K/game.map -o game_code.so $K/game_glue.o objects/*.o
  none=$(comm -23 <($SDK/bin/llvm-nm -D --undefined-only game_code.so | awk '{print $NF}' | sort -u) <(sed -n 's/^\.Ln[0-9]*: \.asciz "\(.*\)"$/\1/p' $B/app_glue.s | sort -u)); [ -z "$none" ] || { echo "error: the app does not offer: $none"; exit 1; }
)
run join join
