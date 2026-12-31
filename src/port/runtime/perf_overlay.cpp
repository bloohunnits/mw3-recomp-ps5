// MW2_SHOW_FPS's counting and its picture (perf_overlay.h): a 5x7 font of the
// letters it says, scaled by whole numbers, in a dark box over the graph.
#include "perf_overlay.h"
#include "env.h"
#include "render_size.h"
#include "report.h"
#include "scene_share.h"
#ifdef MW2_HAVE_VULKAN
#include "gpu/vulkan/gpu_time.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr std::chrono::milliseconds kWindow{ 1000 }, kRefresh{ 500 }, kLog{ 2000 }, kFresh{ 100 };
    constexpr std::chrono::seconds kGiven{ 5 };
    constexpr uint32_t kGraph = 180;                // new frames in the graph
    constexpr uint32_t kLines = 8, kColumns = 56;
    // In the font's own pixels.
    constexpr uint32_t kPad = 4, kAdvance = 6, kLine = 10, kTall = 7, kGraphTall = 29;

    // Rows top to bottom, bit 4 the leftmost.
    struct Glyph { char letter; uint8_t rows[kTall]; };
    constexpr Glyph kFont[] = {
        { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } },
        { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
        { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } },
        { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
        { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } },
        { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
        { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } },
        { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
        { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } },
        { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
        { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
        { '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } },
        { 'D', { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C } },
        { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
        { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } },
        { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
        { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
        { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
        { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } },
        { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
        { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
        { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
        { 'a', { 0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F } },
        { 'd', { 0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F } },
        { 'e', { 0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E } },
        { 'f', { 0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08 } },
        { 'g', { 0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x0E } },
        { 'h', { 0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11 } },
        { 'i', { 0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E } },
        { 'l', { 0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
        { 'm', { 0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15 } },
        { 'n', { 0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11 } },
        { 'o', { 0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E } },
        { 'p', { 0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10 } },
        { 'r', { 0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10 } },
        { 's', { 0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E } },
        { 't', { 0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06 } },
        { 'u', { 0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D } },
        { 'w', { 0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A } },
        { 'x', { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11 } },
        { 'y', { 0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E } },
    };

    // RGB, stored as the picture's BGRA.
    struct Colour { uint8_t r, g, b, a; };
    constexpr Colour kBox{ 8, 10, 16, 190 }, kWhite{ 235, 238, 245, 255 }, kGood{ 120, 230, 150, 255 },
                     kFair{ 250, 210, 90, 255 }, kBad{ 255, 110, 100, 255 }, kMark{ 255, 255, 255, 120 };

    // From other threads.
    std::mutex g_lock;
    struct Renderer
    {
        uint64_t frames = 0, draws = 0, workNs = 0;
        bool world = false;
        uint32_t percent = 0;
    } g_renderer;
    struct Given
    {
        float total = -1, made = 0, done = 0, waiting = 0;
        Clock::time_point delayAt{};
        unsigned repeats = 0, blanks = 0;
        Clock::time_point tvAt{};
    } g_given;

    // The presenter's thread's own from here. When the last frames came, a
    // ring that holds more than a second of them at any rate shown here.
    Clock::time_point g_frames[512];
    uint64_t g_count = 0;   // all frames so far
    uint32_t g_imageWidth = 0, g_tvWidth = 0, g_tvHeight = 0;
    Clock::time_point g_refreshAt{}, g_logAt{};
    // Where the last text stood, for what is counted since.
    uint64_t g_countAt = 0, g_busyAt = 0;
    Renderer g_rendererAt;

    char g_text[kLines][kColumns + 1]{};
    uint32_t g_textLines = 0;
    Colour g_rateColour = kWhite;
    float g_bars[kGraph]{};   // ms, the newest last; 0 where there is none yet
    uint64_t g_made = 0;      // refreshes so far

    std::vector<uint8_t> g_pixels;
    perf_overlay::Picture g_picture;
    uint32_t g_scale = 0;
    uint64_t g_drawn = 0;     // the refresh in the pixels

    float Milliseconds(Clock::duration d) { return std::chrono::duration<float, std::milli>(d).count(); }

    __attribute__((format(printf, 1, 2))) void Line(const char* format, ...)
    {
        if (g_textLines >= kLines) return;
        va_list values;
        va_start(values, format);
        std::vsnprintf(g_text[g_textLines++], kColumns + 1, format, values);
        va_end(values);
    }

    void Refresh(Clock::time_point now)
    {
        constexpr uint64_t kRing = std::size(g_frames);
        const uint64_t have = std::min(g_count, kRing);
        const auto frameAt = [&](uint64_t back) { return g_frames[(g_count - 1 - back) % kRing]; };
        // Counted up to the newest frame while frames come; up to now once they stop.
        const Clock::duration quiet = now - frameAt(0);
        const Clock::time_point end = quiet < kFresh ? frameAt(0) : now;

        unsigned frames = 0, gaps = 0;
        float sum = 0, worst = quiet < kFresh ? 0 : Milliseconds(quiet);
        for (uint64_t back = 0; back < have && frameAt(back) > end - kWindow; back++)
        {
            frames++;
            if (back + 1 >= have) break;
            const float gap = Milliseconds(frameAt(back) - frameAt(back + 1));
            sum += gap;
            worst = std::max(worst, gap);
            gaps++;
        }
        // By the time between them: a second holds 60 or 61 of the same steady frames.
        if (gaps && quiet < kFresh) frames = unsigned(std::lround(gaps * 1000.0f / sum));
        unsigned bars = 0, slow = 0;
        std::fill(std::begin(g_bars), std::end(g_bars), 0.0f);
        for (; bars < kGraph && bars + 1 < have; bars++)
        {
            const float gap = Milliseconds(frameAt(bars) - frameAt(bars + 1));
            g_bars[kGraph - 1 - bars] = gap;
            slow += gap >= 26;
        }

        Renderer renderer;
        Given given;
        {
            std::lock_guard lock(g_lock);
            renderer = g_renderer;
            given = g_given;
        }
        const uint64_t shown = g_count - g_countAt;
#ifdef MW2_HAVE_VULKAN
        const uint64_t busy = vk::gpu_time::Busy();
#else
        const uint64_t busy = 0;
#endif
        const uint64_t drawn = renderer.frames - g_rendererAt.frames;

        g_textLines = 0;
        std::memset(g_text, 0, sizeof g_text);
        g_rateColour = frames >= 57 ? kGood : frames >= 40 ? kFair : kBad;
        Line("%u FPS", std::min(frames, 9999u));
        if (gaps) Line("Frame %.1f ms   worst %.0f ms", std::min(sum / float(gaps), 9999.0f), std::min(worst, 9999.0f));
        // A share of what is counted since the last text: none for the first one.
        if (g_made && shown && busy > g_busyAt)
            Line("GPU %.1f ms   slow frames %u of %u", double(busy - g_busyAt) / 1e6 / double(shown), slow, bars);
        else if (bars) Line("Slow frames %u of %u", slow, bars);
        if (g_made && drawn && renderer.workNs > g_rendererAt.workNs && renderer.draws >= g_rendererAt.draws)
            Line("Render thread %.1f ms   draws %llu",
                 double(renderer.workNs - g_rendererAt.workNs) / 1e6 / double(drawn),
                 (unsigned long long)((renderer.draws - g_rendererAt.draws + drawn / 2) / drawn));
        Line("New shaders %llu", (unsigned long long)report::PipelinesBuilt());

        // The scene's size only while the world is being drawn: a menu draws none.
        char scene[32] = "";
        if (drawn && renderer.world && g_imageWidth)
        {
            const render::Size size = render::SceneAsked(), frame = render::Frame();
            const uint32_t scale = std::max(1u, g_imageWidth / std::max(1u, frame.width));
            const uint32_t level = renderer.percent ? scene_share::LevelFor(renderer.percent) : 0;
            std::snprintf(scene, sizeof scene, "Drawing %ux%u   ", scene_share::Part(size.width, level) * scale,
                          scene_share::Part(size.height, level) * scale);
        }
        Line("%sTV %ux%u", scene, g_tvWidth, g_tvHeight);
        if (given.blanks && now - given.tvAt < kGiven) Line("TV repeats %u of %u", given.repeats, given.blanks);
        if (given.total >= 0 && now - given.delayAt < kGiven)
            Line("Delay %.0f ms   made %.0f + done %.0f + waiting %.0f", std::min(given.total, 9999.0f),
                 std::min(given.made, 9999.0f), std::min(given.done, 9999.0f), std::min(given.waiting, 9999.0f));

        g_countAt = g_count;
        g_busyAt = busy;
        g_rendererAt = renderer;
        g_made++;

        if (now < g_logAt) return;
        g_logAt = now + kLog;
        char all[kLines * (kColumns + 3) + 1];
        size_t at = 0;
        for (uint32_t i = 0; i < g_textLines; i++)
            at += size_t(std::snprintf(all + at, sizeof all - at, "%s%s", i ? " | " : "", g_text[i]));
        std::fprintf(stderr, "HUD %s\n", all);
    }

    void Fill(uint32_t left, uint32_t top, uint32_t width, uint32_t height, Colour colour)
    {
        const uint8_t pixel[4] = { colour.b, colour.g, colour.r, colour.a };
        for (uint32_t y = top; y < std::min(top + height, g_picture.height); y++)
            for (uint32_t x = left; x < std::min(left + width, g_picture.width); x++)
                std::memcpy(&g_pixels[(size_t(y) * g_picture.width + x) * 4], pixel, 4);
    }

    void Text(const char* text, uint32_t left, uint32_t top, uint32_t scale, Colour colour)
    {
        for (uint32_t column = 0; text[column]; column++)
            for (const Glyph& glyph : kFont)
            {
                if (glyph.letter != text[column]) continue;
                for (uint32_t y = 0; y < kTall; y++)
                    for (uint32_t x = 0; x < 5; x++)
                        if (glyph.rows[y] & (0x10 >> x))
                            Fill(left + (column * kAdvance + x) * scale, top + y * scale, scale, scale, colour);
                break;
            }
    }

    // The small letters' scale, the big number's, and a graph bar's width.
    uint32_t Big(uint32_t s) { return s * 7 / 4; }
    uint32_t Bar(uint32_t s) { return std::max(1u, s * 3 / 2); }

    void Draw()
    {
        const uint32_t s = g_scale, big = Big(s), bar = Bar(s);
        uint32_t wide = kGraph * bar;
        for (uint32_t i = 0; i < g_textLines; i++)
            wide = std::max(wide, uint32_t(std::strlen(g_text[i])) * kAdvance * (i ? s : big));
        g_picture.boxWidth = std::min(wide + 2 * kPad * s, g_picture.width);
        g_picture.boxHeight = std::min(kLine * big + ((g_textLines - 1) * kLine + kGraphTall + 2 * kPad) * s,
                                       g_picture.height);

        std::fill(g_pixels.begin(), g_pixels.end(), uint8_t(0));
        Fill(0, 0, g_picture.boxWidth, g_picture.boxHeight, kBox);
        const uint32_t left = kPad * s;
        uint32_t top = kPad * s;
        Text(g_text[0], left, top, big, g_rateColour);
        top += kLine * big;
        for (uint32_t i = 1; i < g_textLines; i++, top += kLine * s) Text(g_text[i], left, top, s, kWhite);

        // 50 ms tall; the line marks 16.7 ms, 60 frames a second.
        const uint32_t tall = kGraphTall * s;
        for (uint32_t i = 0; i < kGraph; i++)
        {
            const float ms = g_bars[i];
            if (ms <= 0) continue;
            const uint32_t height = std::max(1u, uint32_t(std::min(ms, 50.0f) / 50.0f * float(tall)));
            Fill(left + i * bar, top + tall - height, bar, height, ms < 18 ? kGood : ms < 26 ? kFair : kBad);
        }
        Fill(left, top + tall - uint32_t(16.7f / 50.0f * float(tall)), kGraph * bar, std::max(1u, s / 2), kMark);
    }
}

static std::atomic<int> g_on{ -1 };   // -1: the switch is not read yet

bool perf_overlay::On()
{
    int on = g_on.load(std::memory_order_relaxed);
    if (on >= 0) return on != 0;
    Set(env::Flag("MW2_SHOW_FPS"));
    return g_on.load(std::memory_order_relaxed) != 0;
}

void perf_overlay::Set(bool on)
{
    if (on) report::KeepTimes();
    g_on.store(on ? 1 : 0, std::memory_order_relaxed);
}

void perf_overlay::SetDelay(float total, float made, float done, float waiting)
{
    std::lock_guard lock(g_lock);
    g_given.total = total;
    g_given.made = made;
    g_given.done = done;
    g_given.waiting = waiting;
    g_given.delayAt = Clock::now();
}

void perf_overlay::SetTv(unsigned repeats, unsigned blanks)
{
    std::lock_guard lock(g_lock);
    g_given.repeats = repeats;
    g_given.blanks = blanks;
    g_given.tvAt = Clock::now();
}

void perf_overlay::RendererFrame(uint64_t draws, uint64_t workNs, bool world, uint32_t percent)
{
    std::lock_guard lock(g_lock);
    g_renderer.frames++;
    g_renderer.draws = draws;
    g_renderer.workNs = workNs;
    g_renderer.world = world;
    g_renderer.percent = percent;
}

void perf_overlay::NewFrame(uint32_t imageWidth, uint32_t tvWidth, uint32_t tvHeight)
{
    const Clock::time_point now = Clock::now();
    // The first text once there is a second to count.
    if (!g_count) g_refreshAt = now + kWindow;
    g_frames[g_count++ % std::size(g_frames)] = now;
    g_imageWidth = imageWidth;
    g_tvWidth = tvWidth;
    g_tvHeight = tvHeight;
}

perf_overlay::Picture perf_overlay::Current(uint32_t windowHeight)
{
    const Clock::time_point now = Clock::now();
    if (g_count && now >= g_refreshAt)
    {
        g_refreshAt = now + kRefresh;
        Refresh(now);
    }
    if (!g_made) return {};
    // 4 at 2160 lines, 2 at 1080 and under.
    const uint32_t scale = std::max(2u, (windowHeight + 270) / 540);
    if (scale != g_scale || g_drawn != g_made)
    {
        if (scale != g_scale)
        {
            g_scale = scale;
            g_picture.width = std::max(kColumns * kAdvance * scale, kGraph * Bar(scale)) + 2 * kPad * scale;
            g_picture.height = kLine * Big(scale) + ((kLines - 1) * kLine + kGraphTall + 2 * kPad) * scale;
            g_pixels.resize(size_t(g_picture.width) * g_picture.height * 4);
            g_picture.pixels = g_pixels.data();
        }
        Draw();
        g_drawn = g_made;
        g_picture.version++;
        // MW2_SHOW_FPS=2: the 60th picture into a file as well, to look at without the television.
        if (g_picture.version == 60 && env::Number("MW2_SHOW_FPS", 0) == 2)
            if (FILE* f = std::fopen(
#if defined(MW3_PS5)
                    "/app0/hud.bgra"
#else
                    "hud.bgra"
#endif
                    , "wb"))
            {
                const uint32_t size[2] = { g_picture.width, g_picture.height };
                std::fwrite(size, 4, 2, f);
                std::fwrite(g_pixels.data(), 1, g_pixels.size(), f);
                std::fclose(f);
            }
    }
    return g_picture;
}
