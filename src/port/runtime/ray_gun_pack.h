#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace gpu { struct TextureData; }

// The Ray Gun as Black Ops II has it -- model, moves, sounds, flash, trail and blast -- for who made it from a disc of their own:
// raygun.pack in the game's folder, or MW2_RAY_GUN_PACK, which bo2_addon.h makes. Without the file there is no Ray Gun.
//
// The file is the gun already laid out as this title lays its own things out: a block of records, a block for the graphics and sound
// chips, and a list of what each word needs once both lie in memory. So the title's own code draws, moves and plays it.
namespace ray_gun::pack
{
    // The title's own lookup of an asset: its type and its name in the title's memory, to where it is or 0.
    using Find = std::function<uint32_t(uint32_t type, uint32_t name)>;

    bool Have();
    bool Again();                                       // reads the file again; the next Bring has it
    std::shared_ptr<const gpu::TextureData> Picture(uint32_t which);     // the metal's colour, relief, shine
    constexpr uint32_t kSideWide = 300, kSideHigh = 152;                 // as the title's own
    const std::vector<uint8_t>& Side();                                  // the gun from its left as the shop shows the others: RGBA, empty before Bring

    // Into the title's memory, once; what it borrows from the title (names' numbers, techniques, curves) each time anew. `pistol`: the
    // weapon the gun is made from, whose moves know every name it needs. False, and said in the log, when something is not as expected.
    bool Bring(uint8_t* base, uint32_t pistol, const Find& find);

    constexpr char kBolt[] = "raygun_bolt";
    uint32_t Bolt(uint8_t* base);                       // the model of what flies
    uint32_t At(uint32_t type, std::string_view name);                  // a thing of the pack by its name; 0 when there is none
    uint32_t Hand(uint8_t* base, uint32_t model);                       // a copy of the pistol's model made the gun
    uint32_t World(uint8_t* base, uint32_t model);
    void Keep(uint8_t* base);                   // its materials in the level's list, once a frame
    void Weapon(uint8_t* base, uint32_t record, uint32_t definition);   // the copied weapon given the gun's moves, sounds, effects, numbers
    bool Faces(uint32_t indices);                                       // whether these are the metal's triangles
}

// A material of our own among the title's: at one of its free places, and in the renderer's list by a number the title does not reach
// (4000 to 4094; the Ray Gun's are from 4000, the perks' icons from 4070).
namespace game_material
{
    std::vector<uint32_t> Places(uint8_t* base, uint32_t count);
    void Put(uint8_t* base, uint32_t at, const uint8_t* record, uint32_t sort);
    bool Listed(uint8_t* base, uint32_t at, uint32_t sort);       // the title lays the list anew with a level
}
