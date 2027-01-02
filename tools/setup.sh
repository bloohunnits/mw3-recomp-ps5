# The setup program that runs once on the PS5, and the rest of the files it needs there (kit/). Nothing in them comes from the disc.
# Every .cpp and .c file in src/setup is compiled. A new part that needs more adds its options here:
SETUP_INCLUDES="-I$W/src/ffmpeg-xma -I$W/film -DMW3_PS5=1 -I$X/hd_maker -I$W/src/Vulkan-Headers/include"     # -I and -D options, seen by every .cpp of the setup except compiler_files and linker
SETUP_LIBRARIES="$W/film/libavcodec/libavcodec.a $W/film/libavutil/libavutil.a"    # objects or .a files for the link
# The film decoder of the setup's screen: FFmpeg's Bink alone, from the source that the runtime's sound decoder uses
film() (
  set -e; export PS5_PAYLOAD_SDK=$SDK; rm -rf $W/film; mkdir -p $W/film; cd $W/film
  $W/src/ffmpeg-xma/configure --disable-everything --disable-programs --disable-doc --disable-avformat --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample --disable-network \
    --disable-autodetect --disable-x86asm --disable-inline-asm --disable-pthreads --disable-runtime-cpudetect --enable-decoder=bink --enable-static --disable-shared --enable-pic --disable-debug --enable-cross-compile --target-os=freebsd --arch=x86_64 \
    --cc=$CC --ar=$SDK/bin/llvm-ar --nm=$SDK/bin/llvm-nm --ranlib=$SDK/bin/llvm-ranlib --strip=$SDK/bin/llvm-strip --extra-cflags="-march=znver2 -w"
  make -j$JOBS libavcodec/libavcodec.a libavutil/libavutil.a
)
have film "$FFMPEG_SHA256 $SDK_REV" || { run film film; mark film "$FFMPEG_SHA256 $SDK_REV"; }
program() (
  set -e; export PS5_PAYLOAD_SDK=$SDK; mkdir -p $W/setup; cd $W/setup; S=$R/src/setup; rm -f *.o pie.elf
  COM="-target x86_64-unknown-freebsd9 -D__PROSPERO__=1 -D__SCE__=1 -fshort-wchar -fPIC -femulated-tls -fno-stack-protector -march=znver2 -nostdlibinc -O2 -w"
  for f in compiler_files linker; do /usr/lib/llvm-18/bin/clang++ $COM -nostdinc++ -isystem $T/include/c++/v1 -isystem $T/include -std=c++17 -fno-rtti -fno-exceptions -I$C/include -c $S/$f.cpp -o $f.o; done
  CXX="$SDK/bin/prospero-clang++ -std=gnu++20 -O2 -march=znver2 -fPIC -fexceptions -w"
  for f in $S/*.cpp; do f=$(basename $f .cpp); [ -f $f.o ] || $CXX $SETUP_INCLUDES -c $S/$f.cpp -o $f.o; done
  # the HD textures' maker (src/port/hd_maker), with the runtime's own reading of textures
  for f in hd_maker/{vk,hd_net,hd_make,blocks,rgbcx} runtime/gpu/{texture,texture_key}; do $CXX -O3 $SETUP_INCLUDES -c $X/$f.cpp -o hd_$(basename $f).o; done
  $CC -O3 -march=znver2 -fPIC -w -I$X/XenonRecomp/thirdparty/libmspack/libmspack/mspack -c $X/runtime/xbox_lzx.c -o hd_xbox_lzx.o
  for f in $S/*.c; do sh $V/tooling/prospero-clang18 -std=gnu17 -O2 -fPIC -march=znver2 -w -c $f -o $(basename $f .c).o; done
  converter $CXX -- $CC -O2 -march=znver2 -fPIC -w
  source $V/tools/radv-link.sh; radv_link_recipe $V $SDK $V/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a
  for n in fork link pathconf isatty mkstemp readlink setsid vfork realpath getcwd strsignal getpwnam_r statfs symlink wait4; do radv_link_flags+=("--defsym=$n=no_$n"); done
  for n in posix_madvise fstatfs umask getpwuid; do if $SDK/bin/llvm-nm --defined-only $T/lib/libps5platform.a 2>/dev/null | grep -q " T ps5_$n\$" && [[ ! " ${radv_link_flags[*]} " =~ "--defsym=$n=" ]]; then radv_link_flags+=("--defsym=$n=ps5_$n"); fi; done
  echo '{ local: statfs; symlink; wait4; strsignal; getpwnam_r; sysconf; sbrk; ffs; realpath; getcwd; isatty; fork; link; pathconf; mkstemp; readlink; setsid; vfork; };' > local.map
  /usr/bin/ld.lld-18 -m elf_x86_64 -pie -z max-page-size=0x4000 -mllvm -emulated-tls --hash-style=gnu "${radv_linker_script[@]}" --eh-frame-hdr --gc-sections "${radv_link_flags[@]}" \
    --version-script $N/app-symbols.map --exclude-libs=ALL --version-script local.map --no-dynamic-linker --error-limit=0 -e _start -o pie.elf $B/app_crt_trace.o *.o x/*.o $B/emutls_setup.o \
    --start-group $SETUP_LIBRARIES $C/lib/*.a $T/lib/libc++experimental.a $T/lib/libiconv.a --end-group $B/libSceAgc.so $B/libSceAgcDriver.so "${radv_link_inputs[@]}" --as-needed $T/lib/*.so
  no_missing_imports pie.elf; sign pie.elf setup.bin
)
run setup program
# What the setup shows and looks for, and the key: a new one makes a PS5 build the game again. Pictures and letters do not count for it.
rm -f $K/background.raw; cp $R/src/setup/font.raw $R/src/port/hd_maker/hd_net.raw $K/
cp $R/src/setup/{MW3.toml,shared_head.h} $X/XenonRecomp/XenonUtils/ppc_context.h $K/; echo $XEX_SHA256 > $K/disc.sha256
(cd $K; { ls | grep -v '\.raw$' | grep -v version.txt | sort | xargs sha256sum; echo builder 1; } | sha256sum | cut -c1-32 > version.txt)
