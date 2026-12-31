# How it is built

The scripts in `ps5/` are the ones the release was made with. They expect the author's folder layout (`/ps5`, `/deps`, `/b`, `/w`), so they show every step but do not run as they are on another computer. A one-command build is still to come.

1. Check out [mw3-recomp](https://github.com/yassinsolim/mw3-recomp) at `d2aa77d`, apply `patches/mw3-recomp.patch`, and let its own build convert your disc's `default.xex`.
2. `configure.sh`, `build.sh`, `merge.sh`: compile it for the PS5 with the payload SDK. `pgo/mw3.proftext` tells the compiler which parts of our own code run most; it holds only names and counts.
3. `link_split.sh`: link the app **without** the game's code. `split/` holds the seam between the two halves.
4. `kit.sh`: build `setup.bin`, which holds the converter, Clang 18 and the linker, so that each PS5 makes `game_code.so` from its own disc.
5. `pack.py <version>`: zip only the files on its list, after looking for pieces of the disc in them.

The PS5 compiler and graphics parts are built as in [project8-ps5](https://github.com/bloohunnits/project8-ps5).

Never commit anything from the disc, or built from it.
