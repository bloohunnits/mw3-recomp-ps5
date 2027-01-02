#pragma once
#include <cstdint>
#include <string>
#include <string_view>

struct PPCContext;

// What a player may change in Survival: the time between rounds, the money it starts with, how much of it a kill earns, how long a player
// who is down has, whether the two can hurt each other, how many perks
// each can hold, and whether the shop has more perks and armour (shop_more.h). Each machine plays the whole match itself, so with a friend both use the
// host's choices, which every Hello carries (online/direct.h); with someone whose choices are not known, both play the original.
// And the match stops while both players have the pause menu open.
namespace survival
{
    struct Options { int between = 30, money = 0, earn = 1, down = 0, hurt = 1, held = 1, perks = 0, armor = 0, last = 0, health = 0, purse = 0; bool operator==(const Options&) const = default; };

    // The player's own, from the settings page: a match has those of when it began.
    void Set(const char* name, int value);
    bool Mine(const char* name);
    bool Own(const char* name);                 // of those, what each player sees by their own choice

    // A wave is being fought (never for long after a match is gone). What would stop the picture, such as writing a save, waits for its end.
    bool Fighting();

    void LevelLoads();                          // chooses this match's
    std::string_view Script();                  // the port's script for them, empty when nothing needs one
    constexpr const char* kPath = "scripts/sp/survival_options";
    void Stock(const std::string& path, uint8_t* code, uint32_t size);   // one of the title's scripts, before it is loaded

    void Frame(PPCContext& ctx, uint8_t* base); // the pause of both, once a frame
}
