# Credits and licenses

The build downloads each project below from its own page, at the version in `tools/versions.sh`. They keep their own licenses.

| Project | Part | License |
|---|---|---|
| [yassinsolim/mw3-recomp](https://github.com/yassinsolim/mw3-recomp) by yassinsolim, PaulCombal, GuruMachanica and contributors | The Xbox 360 layer. `patches/mw3-recomp.patch` changes it, `src/port` adds to it | GPL-3.0: `licenses/mw3-recomp-NOTICE.txt` |
| [hedge-dev/XenonRecomp](https://github.com/hedge-dev/XenonRecomp) | The converter, also inside the setup | MIT, its disassembler (from GNU binutils) GPL-2.0-or-later |
| [mihawk-99/PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) | Vulkan on PS5, the link recipe and the packaging tool. `src/app/app_crt_trace.cpp` and `tools/app.sh` are based on it (copyright BlackBearReloaded and Mihawk-99) | GPL-3.0-or-later |
| [mihawk-99/PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) | The graphics driver (Mesa RADV) | Mostly MIT, see its `licenses` folder |
| [mihawk-99/PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK), from [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) | PS5 SDK for homebrew. No Sony SDK file is used | GPL-3.0-or-later |
| [libsdl-org/SDL](https://github.com/libsdl-org/SDL) 3 | Sound, controller and window | Zlib |
| [FFmpeg](https://ffmpeg.org), [has207's branch](https://github.com/has207/FFmpeg) | Decodes the game's sound, and in the setup the films on your disc (Bink) | LGPL-2.1-or-later |
| [xensik/gsc-tool](https://github.com/xensik/gsc-tool) | Reads the game's scripts | GPL-3.0 |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Vulkan | Apache-2.0 or MIT |
| fmt, toml++, simde, xxHash, tiny-AES-c, TinySHA1, libmspack | Parts of the converter | See `licenses/third-party`. libmspack is LGPL-2.1 |
| [LLVM](https://github.com/llvm/llvm-project) libc++, [libiconv](https://www.gnu.org/software/libiconv/), [zlib](https://github.com/madler/zlib) | Runtime libraries | Apache-2.0 with LLVM exception, LGPL-2.1, Zlib |

Parts of these are in this project's own files:

- [MochiBuilder](https://github.com/MochiKernel/MochiBuilder), GPL-3.0, changed for this game: `src/split/game_loader*`, `src/split/game.ld`, and in `src/setup` the compiler and linker calls, `fast_heap`, `missing`, `screen` and the text part of `loading`.
- [dread-ps5](https://github.com/ayanemran/dread-ps5), GPL-3.0: how the compiler and linker run inside a PS5 app (`src/setup/compiler_files.cpp`, `src/setup/linker.cpp`).
- [project8-ps5](https://github.com/bloohunnits/project8-ps5), GPL-3.0: the setup, the split and the build steps started from it.
- [PS5_SwitchWaker](https://github.com/griches/PS5_SwitchWaker): `src/sdl-ps5`. Drivers Zlib, `platform.c/.h` MIT, `sdl.patch` GPL-3.0.
- [stb_truetype](https://github.com/nothings/stb), as changed by [Dear ImGui](https://github.com/ocornut/imgui), MIT or public domain: in `src/port/third_party/stb`.
- [libmspack](https://www.cabextract.org.uk/libmspack/) by Stuart Caie, LGPL-2.1, changed for the Xbox 360's packing: `src/port/runtime/xbox_lzx.c`. Its text is in `licenses/third-party/libmspack.txt`.
- [4x-PBRify_RPLKSRd_V3](https://github.com/Kim2091/Kim2091-Models/releases/tag/4x-PBRify_RPLKSRd_V3) by Kim2091, CC0-1.0: the network that makes the HD textures, trained on free material only. `src/port/hd_maker/hd_net.raw` is its weights as 16-bit numbers, made by `weights.py`. Its design is RealPLKSR.
- [bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo) by Richard Geldreich, MIT or public domain: `src/port/hd_maker/rgbcx*`, which packs the HD textures.
- [OpenAssetTools](https://github.com/Laupetin/OpenAssetTools), GPL-3.0: how Black Ops 2's level files are laid out, for `src/port/runtime/bo2_addon.cpp`.
- AMD FidelityFX FSR 1, MIT: the sharpening in mw3-recomp. Notice in `licenses/third-party/FSR1.txt`.
- Font, SIL Open Font License 1.1: [Barlow](https://github.com/jpt/barlow) (from mw3-recomp; `src/setup/font.raw` holds its small letters as pictures). The wide letters are our own, drawn by `tools/letters.py`.
- The icon, banner and home screen pictures are edits of the Modern Warfare 3 box art, which belongs to Activision. They are not under this project's license. The PlayStation button pictures are drawn by `src/port/runtime/button_pictures.cpp`.

Carried inside the ready-made app: [ps5-clang](https://github.com/MochiKernel/ps5-clang), GPL-3.0, with LLVM, Clang and LLD 18 (Apache-2.0 with LLVM exception).

The license texts of the libraries in the app are in `licenses`, and in the folder `legal` of the download. The source of the GPL and LGPL parts is this project plus the pages above, at the
exact versions in `tools/versions.sh`; `build.sh` puts them together.

## Legal

This project and its download have no files from either disc and no code made from the games. For the Black Ops 2 add-on it has only a list of where things are on that disc. Your PS5 makes those from your disc, only for you. Do not share `game_code.so`, `raygun.pack`, `hd-textures`, `disc`, or anything
else made from your disc.

The code here is under the [GPL, version 3](LICENSE), like the project it changes. Files that name another license keep it.

Call of Duty and Modern Warfare are trademarks of Activision. PlayStation is a trademark of Sony. Xbox is a trademark of Microsoft. This project is not affiliated with or endorsed by any of them.
