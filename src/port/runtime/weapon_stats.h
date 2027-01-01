#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct PPCContext;

// The numbers the game itself keeps of its guns: under each gun's description in Survival's shop, and on a page of the settings for the
// guns in hand, which a script of the port's own names (survival_options.cpp).
namespace weapon_stats
{
    using Find = std::function<uint32_t(uint32_t type, uint32_t name)>;
    void Show(bool on);                                                        // in the shop
    bool Mine(const uint8_t* base, uint32_t type, uint32_t name);              // a text of ours
    uint32_t Text(uint8_t* base, uint32_t name, const Find& find);             // and what it says
    void Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset);   // the shop's table is to ask for ours

    void Frame(PPCContext& ctx, uint8_t* base, bool menu, int player);         // once a frame: the guns in hand, looked at while the menu is open
    std::vector<std::pair<std::string, std::string>> Lines();                  // a gun's name with "", then what and how much
}
