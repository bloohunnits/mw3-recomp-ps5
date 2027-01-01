#pragma once
// Playing with people the player knows, straight from one machine to the other: no server, no account. Friends are met by a
// code: where the player who made it can be reached, and a secret. One of the two types the other's code, once. After that
// both keep each other in friends.txt beside the saves, and meet whenever both are playing.
//
// What a friend's machine can do is what any player in a match can do. What anyone else can do is nothing: a packet that is
// not proved with the secret is dropped before the game sees it (direct.cpp).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace online::direct
{
    enum class Reach
    {
        Off,       // this transport is not running
        Looking,   // asking the router and, if that fails, a public address service
        Open,      // the router has opened the port: any friend gets through
        Maybe,     // the address is known, the router would not open the port: works when it lets answers in, or when the friend's is open
        Home,      // no address outside the home was found: this network only
    };
    Reach Reachable();

    // The code to give a friend, XXXX-XXXX-XXXX-XXXX, or four times five letters (direct.cpp); empty while there is no address to put in it.
    std::string MyCode();
    bool IsCode(const std::string& typed);      // whole, and no letter wrong: before it is added
    // A friend's code, as typed (any case, with or without hyphens). False: it is no code, or the player's own.
    enum class Added { Yes, NotACode, Own, Already };
    Added Add(std::string_view typed);

    struct Known
    {
        uint64_t id;        // 0 until they have answered once
        std::string name;   // empty until then
        bool here;          // connected now
        bool gaveCode;      // the player typed their code; else they typed the player's
        bool found = false;   // not connected, but an address of theirs was found: they are playing, and a router is in the way
        int trying = 0;       // seconds this has been tried for, in this run
        int release = 0;    // 1: they run a later version, -1: an earlier one; they cannot play together
        int unlocked = 0;   // the same of Everything unlocked
        int gun = 0;        // 1: they have the Ray Gun and the player does not, -1: the other way round; they cannot play together
    };
    std::vector<Known> Friends();
    // What both must have alike, as the game keeps its own count of it: the Ray Gun, and whether everything is unlocked (the match opens its shops by the rank). Said in every Hello, and one who has it otherwise is not
    // let in, as the match would come apart. Known once the game runs.
    void Rules(bool gun, bool unlocked);
    // Survival's options (survival_options.h), never 0, and whether the pause menu is open: said in every Hello, and at once when changed.
    // By who the friend is: 0 while they are not here or run a version that does not say.
    void Options(uint32_t packed);    // 24 bits
    uint32_t OptionsOf(uint64_t id);
    void Paused(bool paused, bool stopped);   // the menu is open; this copy's match stands still
    int PausedToo(uint64_t id);               // the same of the friend: 1, and 2 more
    void Remove(size_t index);   // of Friends(); they cannot come back without a code
    // The name friends see, kept beside the saves; empty when the player chose none.
    std::string SavedName();
    void SaveName(const std::string& name);
    // Another secret, and with it everyone who came by the old code is a stranger again.
    void NewCode();
}
