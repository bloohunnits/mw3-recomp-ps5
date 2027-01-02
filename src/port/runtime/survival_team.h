#pragma once
#include <string>

// Survival for two, beside what the title has: bars of health, what the teammate has, and a match that goes on when one bleeds out, as
// Black Ops II's Zombies does. Scripts only, which survival_options.cpp adds to its own; each is off unless asked for.
namespace survival_team
{
    // `health`: 1 a player's own bar, 2 the teammate's too. What each of the two sees is their own choice, so both machines make both.
    struct Sees { int health = 0; bool money = false; };
    // `last`: 0 the match ends when one bleeds out, 1 who bled out is back with the next wave, 2 and starts over with the first guns.
    std::string Main(int last);
    std::string Begin(int last, const Sees& host, const Sees& guest);
    std::string Functions();
}
