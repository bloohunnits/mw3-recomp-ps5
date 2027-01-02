#pragma once
#include <cstdint>
#include <functional>
#include <string>

// The icons of the perks Survival does not have itself (shop_more.h): the multiplayer's own, in the style of those the shop shows, from
// the player's Modern Warfare 3 disc. Read from it once, at the first start, and kept beside the game (perk_icons.bin, or MW3_PERK_ICONS).
namespace perk_icons
{
    void Prepare(const std::string& game);          // before the title starts: reads them, or makes the file first, about two seconds
    // The material asked for by one of these names: ours, or one of the title's in its place. 0 for every other.
    uint32_t Material(uint8_t* base, uint32_t type, uint32_t name, const std::function<uint32_t(const char*)>& find);
    bool Mine(const uint8_t* base, uint32_t type, uint32_t name);
    void Keep(uint8_t* base);                       // in the level's list, once a frame
}
