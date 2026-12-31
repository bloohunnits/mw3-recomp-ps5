# How it works

[Back to the main page](../README.md)

- `eboot.bin` is mw3-recomp's Xbox 360 layer: graphics, sound, controller, files, memory and network, made ready for the PS5. It holds none of the game's code.
- The game reads its files straight from your `.iso`. Nothing has to be unpacked.
- `setup.bin` holds a converter (XenonRecomp) and a full C++ compiler (LLVM 18). On the first start it checks your disc, turns the game's program into 143 pieces of C++, compiles
  them, and joins them into `game_code.so`.
- While it works, the setup shows the opening film and the Survival map pictures from your own disc. None of them are in the download.
- Later starts load `game_code.so` and play. If it is missing or from another version (`kit/version.txt`), `eboot.bin` starts the setup.
- Graphics go through Vulkan on the PS5's own graphics chip, with the open source Mesa driver.
- `src/app/mw3.proftext` tells the compiler which parts of the Xbox 360 layer run most, so it makes those fastest. It holds only names and counts of our own functions.

| Folder | What is in it |
|---|---|
| `src/app` | The PS5 side of the app: start-up, clock, picture, paths, logs |
| `src/split` | Loads `game_code.so` and connects it to the app |
| `src/setup` | The setup program: disc finder, loading screen, converter, compiler |
| `src/sdl-ps5` | Sound, controller and video for PS5 |
| `src/shim` | Small headers the PS5 kit does not have |
| `src/port` | Our own files inside mw3-recomp, in the same folders as there: settings page, friend codes and connection, PlayStation buttons, FPS display, picture timing |
| `patches` | Edits to mw3-recomp's own files and to LLVM's C++ library |
| `sce_sys` | The app's name, icon and pictures |
| `tools` | The build steps. `tools/versions.sh` fixes the version of every outside source |
