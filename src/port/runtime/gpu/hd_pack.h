#pragma once
#include <cstdint>

// Sharper pictures for the title's textures: all in one file (`hd.pack` in the game folder, or MW2_HD_PACK=<file>), made ahead of time by
// textools/pack.py, or those the app made on the player's console (MW2_HD_MADE=<folder>, src/hd_maker), as many as there are yet. Found by the key of the texture's bytes (gpu::replace::KeyOf). A folder of replacements
// (texture_replace.h) is read by the drawing thread when a texture is first bound; these never are: the texture is drawn as the
// title has it, a thread of its own reads the picture straight into upload memory, and the cache puts it in the texture's place
// a few at a frame's start (texture_cache.cpp, HdFrame).
namespace gpu::hd
{
    struct Picture
    {
        uint64_t key, offset;   // of the blocks in the file, every level after the one above it
        uint32_t bytes, format, width, height, levels, spare;
    };

    enum class Made { None, Part, Whole };
    // How much of them there is, and in hundredths.
    Made State();
    int Percent();
    // Whether there is a pack. The first call opens it.
    bool Have();
    // Whether it is shown: MW2_HD_TEXTURES, and the graphics page while the game runs.
    bool Shown();
    void Show(bool on);
    // The picture for a texture's key; one for every step a streamed texture is drawn in. Null when there is none.
    const Picture* Find(uint64_t key);
    // On any thread.
    bool Read(const Picture& picture, uint8_t* into);
}
