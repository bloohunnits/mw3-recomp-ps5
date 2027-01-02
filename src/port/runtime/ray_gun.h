#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

struct PPCContext;

namespace gpu { struct TextureData; struct TextureFetch; }

// The Ray Gun, Black Ops II's, in Survival: a gun more, made from the MP412, which stays as it is. Its name, price, magazine and pace
// are here, and its row in the shop, and what a shot does in a script of the port's own (mods.cpp runs it as it does a mod's). Only when
// the player has added their Black Ops II disc (bo2_addon.h) and turned it on, by its row on the settings page or MW2_RAY_GUN=1;
// otherwise the game is without it.
namespace ray_gun
{
    constexpr const char* kPath = "scripts/sp/ray_gun";

    bool On();
    bool Again(PPCContext& ctx, uint8_t* base);     // the pack read again and the gun made over, for working on it
    std::string_view Script();      // empty when it is off

    // The title's asset database: the texts, moves and sounds it does not have (0 for all others), and what it answered.
    uint32_t Text(uint8_t* base, uint32_t type, uint32_t name);
    void Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset);
    // Asked for the gun, the title is asked for the pistol instead (its name, or 0), and the gun is made from the answer.
    uint32_t Pistol(uint8_t* base, uint32_t type, uint32_t name);
    uint32_t Gun(uint8_t* base, uint32_t pistol, const std::function<uint32_t(uint32_t type, uint32_t name)>& find);
    bool Pictured(const uint8_t* base, uint32_t type, uint32_t name);      // its picture in the shop, a material
    uint32_t Material(uint8_t* base, const std::function<uint32_t(uint32_t, uint32_t)>& find);
    bool Mine(uint8_t* base, uint32_t type, uint32_t name);

    // The two guns share their pictures' places. A draw of the Ray Gun's triangles has kMark put in the fetch constants' last dword, a bit
    // no title sets and nothing reads, so its pictures are images of their own.
    constexpr uint32_t kMark = 4;
    bool Drawn(uint32_t indices);
    // The picture of the gun's own model for one of the pistol's, when there is such a model; `skin` is its number. Of a marked fetch alone.
    std::shared_ptr<const gpu::TextureData> Picture(const gpu::TextureData& data, const gpu::TextureFetch& fetch, uint64_t& skin);

}
