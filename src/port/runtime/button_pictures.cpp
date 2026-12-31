// PlayStation button pictures (button_pictures.h).
#include "button_pictures.h"
#include "env.h"
#include "gpu/texture_replace.h"
#include "log.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr uint64_t kFonts = 0xa0458bcd719167a1ull;   // of the disc's font picture, format 20 (DXT4_5), one level

    enum class Kind { Cross, Circle, Square, Triangle, L1, R1, L2, R2, Options, Touch };
    struct Spot { int x, y, w, h; Kind kind; };
    constexpr Spot kSpots[] = {
        { 3, 353, 38, 38, Kind::Cross }, { 49, 353, 38, 38, Kind::Cross }, { 95, 353, 38, 38, Kind::Circle }, { 141, 353, 38, 38, Kind::Circle },
        { 187, 353, 38, 38, Kind::Square }, { 233, 353, 38, 38, Kind::Square }, { 279, 353, 38, 38, Kind::Triangle }, { 325, 353, 38, 38, Kind::Triangle },
        { 320, 471, 30, 30, Kind::Cross }, { 390, 500, 30, 30, Kind::Cross }, { 321, 505, 28, 28, Kind::Circle }, { 425, 501, 28, 28, Kind::Circle },
        { 3, 509, 28, 28, Kind::Square }, { 355, 505, 28, 28, Kind::Square }, { 37, 509, 28, 28, Kind::Triangle }, { 71, 509, 28, 28, Kind::Triangle },
        { 105, 513, 28, 20, Kind::L1 }, { 139, 513, 28, 20, Kind::L1 }, { 173, 513, 28, 20, Kind::R1 }, { 207, 513, 28, 20, Kind::R1 },
        { 318, 538, 30, 29, Kind::L2 }, { 352, 538, 30, 29, Kind::L2 }, { 2, 542, 30, 29, Kind::R2 }, { 36, 542, 30, 29, Kind::R2 },
        { 239, 511, 31, 24, Kind::Options }, { 273, 511, 31, 24, Kind::Options }, { 387, 536, 31, 24, Kind::Touch }, { 421, 536, 31, 24, Kind::Touch },
    };

    struct Ink { float r, g, b; };

    float Line(float x, float y, float ax, float ay, float bx, float by)
    {
        const float dx = bx - ax, dy = by - ay, t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        return std::hypot(x - ax - t * dx, y - ay - t * dy);
    }
    // How far outside a rectangle with round corners, about the middle; below zero inside.
    float Round(float x, float y, float halfW, float halfH, float corner)
    {
        const float dx = std::fabs(x) - halfW + corner, dy = std::fabs(y) - halfH + corner;
        return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - corner;
    }
    // Strokes of "L", "R", "1" and "2" in a box 1 wide and 2 tall about its middle, y down.
    float Letter(char c, float x, float y)
    {
        switch (c)
        {
        case 'L': return std::min(Line(x, y, -0.45f, -1, -0.45f, 1), Line(x, y, -0.45f, 1, 0.5f, 1));
        case 'R':
        {
            const float bowl = x > 0.05f ? std::fabs(std::hypot(x - 0.05f, y + 0.48f) - 0.52f)
                                         : std::min(Line(x, y, -0.45f, -1, 0.05f, -1), Line(x, y, -0.45f, 0.04f, 0.05f, 0.04f));
            return std::min({ Line(x, y, -0.45f, -1, -0.45f, 1), bowl, Line(x, y, 0.05f, 0.04f, 0.55f, 1) });
        }
        case '1': return std::min(Line(x, y, 0.1f, -1, 0.1f, 1), Line(x, y, 0.1f, -1, -0.35f, -0.62f));
        default:
        {
            const float top = y < -0.45f || x > 0.2f ? std::fabs(std::hypot(x, y + 0.48f) - 0.52f) : 9.0f;
            return std::min({ top, Line(x, y, 0.42f, -0.18f, -0.5f, 1), Line(x, y, -0.5f, 1, 0.55f, 1) });
        }
        }
    }

    // The colour and cover of one point, in pixels from the box's corner.
    bool At(Kind kind, float px, float py, float w, float h, Ink& ink)
    {
        const float x = px - w / 2, y = py - h / 2;
        constexpr Ink kBody{ 38, 41, 48 }, kRim{ 128, 134, 145 }, kPale{ 236, 238, 240 };
        const auto shade = [&](Ink of) { const float lift = 1.18f - 0.36f * py / h; return Ink{ of.r * lift, of.g * lift, of.b * lift }; };
        if (kind <= Kind::Triangle)
        {
            const float r = std::min(w, h) / 2, d = std::hypot(x, y), u = x / r, v = y / r;
            if (d > r - 0.3f) return false;
            constexpr float kPen = 0.085f;
            bool on = false;
            Ink colour{};
            if (kind == Kind::Cross) { on = std::min(Line(u, v, -0.4f, -0.4f, 0.4f, 0.4f), Line(u, v, -0.4f, 0.4f, 0.4f, -0.4f)) < kPen; colour = { 132, 184, 248 }; }
            if (kind == Kind::Circle) { on = std::fabs(std::hypot(u, v) - 0.47f) < kPen; colour = { 255, 104, 98 }; }
            if (kind == Kind::Square) { on = std::fabs(Round(u, v, 0.42f, 0.42f, 0.03f)) < kPen; colour = { 244, 140, 208 }; }
            if (kind == Kind::Triangle)
            {
                on = std::min({ Line(u, v, 0, -0.54f, 0.5f, 0.32f), Line(u, v, 0.5f, 0.32f, -0.5f, 0.32f), Line(u, v, -0.5f, 0.32f, 0, -0.54f) }) < kPen;
                colour = { 84, 220, 168 };
            }
            ink = on ? colour : d > r - 0.3f - r * 0.09f ? kRim : shade(kBody);
            return true;
        }
        const bool trigger = kind == Kind::L2 || kind == Kind::R2, pill = kind == Kind::Options || kind == Kind::Touch;
        const float edge = Round(x, y, w / 2 - 0.3f, h / 2 - (trigger ? 1.5f : 0.3f), pill ? h * 0.3f : trigger ? 7.0f : 5.0f);
        if (edge > 0) return false;
        bool on = false;
        if (kind == Kind::Options)
            for (const float row : { -0.2f, 0.0f, 0.2f }) on |= Line(x, y, -w * 0.2f, row * h, w * 0.2f, row * h) < h * 0.045f;
        else if (kind == Kind::Touch) on = std::fabs(Round(x, y, w * 0.27f, h * 0.23f, 2.0f)) < h * 0.045f;
        else
        {
            const float size = 5.2f;   // half a letter's height
            on = std::min(Letter(kind == Kind::L1 || kind == Kind::L2 ? 'L' : 'R', (x + 5.0f) / size, y / size),
                          Letter(trigger ? '2' : '1', (x - 5.0f) / size, y / size)) * size < 1.15f;
        }
        ink = on ? kPale : edge > -1.3f ? kRim : shade(kBody);
        return true;
    }

    void Draw(uint8_t* rgba, size_t stride, int w, int h, Kind kind)
    {
        constexpr int kFine = 5;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                Ink sum{};
                int covered = 0;
                for (int k = 0; k < kFine * kFine; k++)
                {
                    Ink ink;
                    if (!At(kind, x + (k % kFine + 0.5f) / kFine, y + (k / kFine + 0.5f) / kFine, float(w), float(h), ink)) continue;
                    sum.r += ink.r; sum.g += ink.g; sum.b += ink.b;
                    covered++;
                }
                uint8_t* out = rgba + size_t(y) * stride + size_t(x) * 4;
                const float n = float(std::max(covered, 1));
                // Under a clear texel the rim's colour, so that the filter brings no dark fringe in.
                out[0] = covered ? uint8_t(std::min(sum.r / n, 255.0f)) : 128;
                out[1] = covered ? uint8_t(std::min(sum.g / n, 255.0f)) : 134;
                out[2] = covered ? uint8_t(std::min(sum.b / n, 255.0f)) : 145;
                out[3] = uint8_t(covered * 255 / (kFine * kFine));
            }
    }
}

bool buttons::PlayStation()
{
    static const bool on = env::Flag("MW2_BUTTONS");
    return on;
}

std::shared_ptr<const gpu::TextureData> buttons::Fonts(const gpu::TextureData& read, const gpu::TextureFetch& fetch, bool gamma)
{
    if (!PlayStation() || gpu::replace::KeyOf(read, fetch.Format()) != kFonts) return nullptr;
    auto picture = gpu::replace::Painted(read, fetch, gamma, [](uint8_t* rgba, uint32_t width) {
        for (const Spot& spot : kSpots)
            Draw(rgba + (size_t(spot.y) * width + size_t(spot.x)) * 4, size_t(width) * 4, spot.w, spot.h, spot.kind);
    });
    LOGI("buttons: the fonts' picture %s", picture ? "has PlayStation buttons" : "could not be read, and stays as it is");
    return picture;
}

std::vector<uint8_t> buttons::Picture(const std::string& xbox, uint32_t side)
{
    const size_t which = xbox.size() == 1 ? std::string("ABXY").find(xbox[0]) : std::string::npos;
    if (!PlayStation() || which == std::string::npos) return {};
    std::vector<uint8_t> rgba(size_t(side) * side * 4);
    Draw(rgba.data(), size_t(side) * 4, int(side), int(side), Kind(which));
    return rgba;
}

std::string buttons::Name(const std::string& xbox)
{
    return PlayStation() && xbox == "Start" ? "Options" : xbox;
}
