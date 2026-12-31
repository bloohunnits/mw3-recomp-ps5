#pragma once
// PlayStation button pictures in place of the Xbox ones (MW2_BUTTONS=1; the settings page, "Button pictures").
//
// The title draws a button as a character of its fonts, and all its fonts share one picture (512 x 1388). When that picture is read, the
// buttons in it are drawn over with our own, made here from shapes: nothing is taken from anywhere, and the letters stay the disc's. The picture is
// known by its content (gpu::replace::KeyOf), so another disc's fonts are left alone. The directions and the sticks are the same on both pads.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gpu { struct TextureData; struct TextureFetch; }

namespace buttons
{
    bool PlayStation();
    // Whether a texture of this size may be the fonts' picture: asked of every texture, so it is only a compare.
    inline bool Maybe(uint32_t width, uint32_t height) { return width == 512 && height == 1388; }
    // The fonts' picture with our buttons, or null when it is not that picture.
    std::shared_ptr<const gpu::TextureData> Fonts(const gpu::TextureData& read, const gpu::TextureFetch& fetch, bool gamma);
    // One button ("A", "B", "X", "Y") as an RGBA square for our own pages; empty for another name.
    std::vector<uint8_t> Picture(const std::string& xbox, uint32_t side);
    // What our own pages call a button that has no picture ("Start" is "Options").
    std::string Name(const std::string& xbox);
}
