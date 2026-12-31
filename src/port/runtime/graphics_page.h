#pragma once
// The graphics settings over the pause menu: Y there opens them. What the player picks is kept in a file of NAME=value lines
// (MW2_GRAPHICS_FILE, or graphics.txt in the working folder) that is read over the environment at the next start.
#include "screen.h"

#include <cstdint>

namespace graphics_page
{
    // Before any switch is read.
    void Load();
    // What the first controller holds, at every read of it, and whether the title's pause menu is in front. True when the title is not to see it.
    bool Input(uint16_t buttons, bool paused);
    // The page, for a window of this height. False while it is shut.
    bool Picture(uint32_t windowHeight, screen::Image& image);
}
