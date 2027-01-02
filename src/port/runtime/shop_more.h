#pragma once
#include <cstdint>
#include <string>

// More of Survival's shop: body armour in three strengths, and the perks of Black Ops II beside the title's own, several held at once. They
// are rows of the title's own table, pages and lists, made from the last row there, with the title's own pictures. What they do is in
// Script, which survival_options.cpp adds to its own, and for a hit in Damage.
namespace shop_more
{
    struct Choice { bool armor = true, perks = true; int held = 4; };
    void For(const Choice& match);                  // this match's
    std::string Main(), Begin(), Functions();       // the script's parts: before the level, once in it, and the rest

    uint32_t Text(uint8_t* base, uint32_t type, uint32_t name);      // the texts the title does not have, 0 for all others
    bool Mine(const uint8_t* base, uint32_t type, uint32_t name);
    void Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset);

    // What is left of a hit for the perks of who is hit and who hits: the bits of each one's perks, 0 for who is no player.
    bool Blast(uint32_t means);      // a grenade, a rocket or a charge
    int Damage(int much, uint32_t means, uint32_t hit, uint32_t by, bool self);
}
