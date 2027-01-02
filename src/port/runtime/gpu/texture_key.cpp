// The number a texture is known by (texture_replace.h). Apart from the rest, as the HD textures' maker (src/hd_maker) needs nothing else of it.
#include "texture_replace.h"

#include <algorithm>
#include <bit>
#include <cstring>

uint32_t gpu::replace::KeyedLevel(const TextureData& data)
{
    return data.levels.empty() ? 0
                               : std::min(data.minLevel, uint32_t(data.levels.size() - 1));
}

uint64_t gpu::replace::KeyOf(const TextureData& data, uint32_t format)
{
    if (!data.ok || data.levels.empty()) return 0;
    const uint32_t keyed = KeyedLevel(data);
    const TextureData::Level& level = data.levels[keyed];
    if (level.offset + level.size > data.bytes.size()) return 0;
    const uint8_t* bytes = data.bytes.data() + level.offset;

    // Four lanes, to keep the multiplies off one dependency chain, each
    // rotated after its multiply: a multiply alone carries a word's top bit
    // nowhere but the lane's top bit, where the same change in a later word
    // would cancel it.
    constexpr uint64_t kPrime = 0x100000001B3ull;
    uint64_t lane[4] = { 0xCBF29CE484222325ull, 0x84222325CBF29CE4ull,
                         0x9E3779B97F4A7C15ull, 0x7F4A7C159E3779B9ull };
    size_t at = 0;
    for (; at + 32 <= level.size; at += 32)
    {
        uint64_t words[4];
        std::memcpy(words, bytes + at, sizeof words);
        for (int i = 0; i < 4; i++) lane[i] = std::rotl((lane[i] ^ words[i]) * kPrime, 31);
    }
    for (; at < level.size; at++)
        lane[at & 3] = std::rotl((lane[at & 3] ^ bytes[at]) * kPrime, 31);

    uint64_t key = uint64_t(level.size) * 0x9E3779B97F4A7C15ull;
    for (const uint64_t word : { lane[0], lane[1], lane[2], lane[3], uint64_t(format),
                                 uint64_t(level.width), uint64_t(level.height),
                                 uint64_t(level.layers), uint64_t(data.levels.size() - keyed),
                                 uint64_t(data.volume) })
        key = std::rotl((key ^ word) * kPrime, 31);
    key ^= key >> 33;
    key *= 0xFF51AFD7ED558CCDull;
    key ^= key >> 33;
    key *= 0xC4CEB9FE1A85EC53ull;
    key ^= key >> 33;
    return key ? key : 1;
}
