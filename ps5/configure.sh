#!/bin/bash
# In the container: patched SDL3, then the game configured for PS5 in /b/out.
set -e
source /ps5/p8_port/sdk/toolchain/prospero.sh; unset DESTDIR
R=/ps5/src/rexglue-thp8/thirdparty; P=/ps5/mw3/ps5; M=/ps5/mw3/build-mac/_deps; H=/ps5/src/plume-thp8/contrib/Vulkan-Headers/include
if [ ! -f /b/sdl3/.patched ]; then mkdir -p /b/sdl3; tar -C $R/sdl3 --exclude .git --exclude test -cf - . | tar -C /b/sdl3 -xf -; (cd /b/sdl3 && patch -p1 -s -i $R/sdl3-ps5/sdl.patch); touch /b/sdl3/.patched; fi
mkdir -p /b/stub; [ -f /b/stub/libvulkan.a ] || { echo 'void mw3_vk_stub(void){}' | $CC -x c -c - -o /tmp/s.o; $AR rcs /b/stub/libvulkan.a /tmp/s.o; }
C="-march=znver2 -isystem $P/ps5-shim"
$CMAKE -S /ps5/mw3/src -B /b/out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DMW3_PS5=ON \
 -DMW2_TITLE=mw3 -DMW3_RECOMP_ONLY=ON -DMW3_LINK_PROBE=ON -DMW2_LTO=OFF -DBUILD_TESTING=OFF -DMW2_USE_SDL=ON -DMW2_DIAGNOSTICS=ON \
 -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DFETCHCONTENT_SOURCE_DIR_SDL3=/b/sdl3 -DFETCHCONTENT_SOURCE_DIR_FFMPEG_XMA=$M/ffmpeg_xma-src -DFETCHCONTENT_SOURCE_DIR_GSC_TOOL=$M/gsc_tool-src \
 -DVulkan_INCLUDE_DIR=$H -DVulkan_LIBRARY=/b/stub/libvulkan.a \
 -DLIBC_HAS_ICONV_H=0 -DICONV_IN_LIBC=0 -DICONV_IN_LIBICONV=0 -DCMAKE_C_FLAGS="$C -D_setjmp=setjmp -D_longjmp=longjmp -D_DONT_USE_CTYPE_INLINE_ -DMAP_NORESERVE=0 -DElfW=__ElfN -include $P/ps5-shim/ps5_gaps.h" -DCMAKE_CXX_FLAGS="$C -fexceptions -DMAP_NORESERVE=0 -I$H" \
 -DPS5=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_HIDAPI=OFF -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_VULKAN=ON -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_HAPTIC=OFF -DSDL_SENSOR=OFF -DSDL_POWER=OFF -DSDL_TRAY=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_PS5_PORT_DIR=$P/sdl3-ps5 -DSDL_PS5_PLATFORM_DIR=$R/sdl3-ps5 "$@"
