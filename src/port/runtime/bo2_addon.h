#pragma once
// The Black Ops II add-on: a player who has that game too adds its disc image, and the app makes raygun.pack from it, on their own
// console and for them alone: the Ray Gun with its moves, sounds and effects (ray_gun_pack.h). Nothing of the game is in the app: only
// where on the disc each part lies (bo2_recipe.inc). The pistol it is fitted to comes from the player's Modern Warfare 3 disc.
#include <string>
#include <vector>

namespace bo2_addon
{
    bool Is(const std::string& iso);        // a disc image of Black Ops II, Xbox 360
    // The first one that lies in these folders, or empty.
    std::string Find(const std::vector<std::string>& folders);
    // Writes `pack`, whole or not at all. Empty when it did, else a sentence for the player. `mw3`: that disc's image, or a folder of its files.
    std::string Make(const std::string& bo2Iso, const std::string& mw3, const std::string& pack);
    // From the player's own Modern Warfare 3 disc: these materials' pictures, one after the other, or nothing (perk_icons.cpp).
    std::vector<uint8_t> Icons(const std::string& mw3, const std::vector<std::string>& names, uint32_t size, uint32_t bytes);
}
