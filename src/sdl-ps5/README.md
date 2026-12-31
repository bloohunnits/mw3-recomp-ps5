# SDL3 drivers for the PS5

From griches/PS5_SwitchWaker (https://github.com/griches/PS5_SwitchWaker), `ps5/sdl`, `ps5/src` and `ps5/patches`.

- `SDL_ps5audio.c`, `SDL_ps5joystick.c`, `SDL_ps5video.c`: Zlib licence, as their headers say.
- `platform.c`, `platform.h`: MIT licence, copyright (C) 2026 Mihawk (PS5 Vulkan Template).
- `sdl.patch`: registers the drivers in SDL 3. That repository is GPL-3.0 and the patch has no notice of its own.

Changes here: the video driver takes its size from `SDL_PS5_DISPLAY` only, 1920x1080 when unset.
The patch is applied to a copy of SDL in the build folder, so the SDL submodule stays unmodified.
