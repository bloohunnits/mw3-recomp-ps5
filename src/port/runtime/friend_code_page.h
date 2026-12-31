#pragma once
// Adding friends to play with (online/direct.h): over the title's own Friends page, where X opens it. The player's code to give
// away, a place to type a friend's, the player's name, and who has been added. Who is playing, inviting and joining stay with
// the title's page.
#include "screen.h"

#include <cstdint>

namespace friend_code_page
{
    // What the first controller holds, at every read of it, and whether the title's Friends page is in front. True when the title is not to see it.
    // `row`: the Special Ops menu's "Play with a friend" is chosen.
    bool Input(uint16_t buttons, bool friends, bool row);
    // Opens it from a row of the title's own menus, at the friends. On the title's thread; nothing where the page is not one of its menus.
    void Open();
    // The page, for a window of this height. False while it is shut.
    bool Picture(uint32_t windowHeight, screen::Image& image);
}
