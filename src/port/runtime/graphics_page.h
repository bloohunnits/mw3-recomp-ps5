#pragma once
// The settings: Y in the pause menu opens them, "PS5 Settings" in the Special Ops menu, and X on the first screen. What the player picks is kept in a file of NAME=value lines
// (MW2_GRAPHICS_FILE, or graphics.txt in the working folder) that is read over the environment at the next start.
#include "screen.h"

#include <cstdint>

namespace graphics_page
{
    // Before any switch is read.
    void Load();
    enum class From : uint8_t { Nowhere, Pause, Row, Prompt };
    // What the first controller holds, at every read of it, and where the title stands. True when the title is not to see it.
    bool Input(uint16_t buttons, From from, unsigned char* base);
    // The page, for a window of this height. False while it is shut.
    bool Picture(uint32_t windowHeight, screen::Image& image);
}
