# Every outside source, fixed to one version.
XEX_SHA256=e94de720373d668a2bd592dfc74339bfbbc98cca993176fcd055b1449633bcd1
RUNTIME_REV=d2aa77de4d6923365c518ece2aba6a3afc2b9053   # github.com/yassinsolim/mw3-recomp
XENON_REV=ddd128bcca99fe8bfbb99bea583c972351fa6ace     # github.com/hedge-dev/XenonRecomp, the version mw3-recomp's patch is for
VULKAN_REV=7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc    # github.com/mihawk-99/PS5_Vulkan
SDK_REV=b83202be73e930050e00de0f1b4d9ec46c0391bf       # github.com/mihawk-99/PS5_PayloadSDK
MESA_REV=1ba9874f478657ccf6da72ce55f0260164cc0bd0      # github.com/mihawk-99/PS5_Mesa
VKHEADERS_REV=2fa203425eb4af9dfc6b03f97ef72b0b5bcb8350 # github.com/KhronosGroup/Vulkan-Headers
SDL_REV=147a8ee32dbf9ac02f3794964490687b6bbda1bc       # github.com/libsdl-org/SDL
# These two as mw3-recomp's own CMakeLists.txt files name them
FFMPEG_URL=https://github.com/has207/FFmpeg/archive/d980192e175e6ff95bcd287af77e16fcb6597974.tar.gz
FFMPEG_SHA256=9237b42a9d27579127ffdba6e952b8a9c0826495d0bcdbfa19e4a71e39fe8974
GSC_URL=https://github.com/xensik/gsc-tool/archive/6dc1aa3712b8b0bfda23afa304846383c18153d1.tar.gz
GSC_SHA256=e06dbdfe7f21d2cd85190aca635386673303870cd5e060f3725c7e14e9fa9f62
LLVM_URL=https://github.com/llvm/llvm-project/releases/download/llvmorg-20.1.8/llvm-project-20.1.8.src.tar.xz
LLVM_SHA256=6898f963c8e938981e6c4a302e83ec5beb4630147c7311183cf61069af16333d
ICONV_URL=https://ftp.gnu.org/gnu/libiconv/libiconv-1.18.tar.gz
ICONV_SHA256=3b08f5f4f9b4eb82f151a7040bfd6fe6c6fb922efe4b1659c66ea933276965e8
ZLIB_URL=https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
ZLIB_SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
# Names used by all steps. X: mw3-recomp, V: PS5_Vulkan, T: the PS5's libraries, C: the setup's compiler, K: what the setup needs on the PS5, G: made from your disc, B: the app
X=$W/src/mw3-recomp; V=$W/src/PS5_Vulkan; N=$V/tooling/native; SDK=$W/sdk; T=$SDK/target; C=$W/ps5-clang; TOOL=$W/tool/ps5-native-tool; CC=$SDK/bin/prospero-clang; K=$W/kit; G=$W/game; B=$W/app
export X V N SDK
