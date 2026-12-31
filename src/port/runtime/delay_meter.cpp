#include "delay_meter.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <vector>
#include "env.h"
#include "stutters.h"
#include "perf_overlay.h"

std::atomic<bool> delay_meter::g_on{ false };

namespace
{
    int64_t Now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    float Around(float degrees) { return std::remainder(degrees, 360.0f); }

    constexpr int kViewRegister = 3;            // the last row of the world's view and projection: the view's direction (found by a probe, MW3)
    struct Read { int64_t pad; float yaw, pitch; };
    struct Frame { uint64_t serial; int64_t pad, swap, flip, read; uint64_t cost[3]; };
    std::mutex g_lock;
    Read g_reads[128]; uint64_t g_readCount = 0;     // one a title frame
    int64_t g_pad = 0;                               // the main thread's own
    float g_unit[3] = {}; int g_votes = 0;           // the renderer's own: the direction most draws of this frame have
    float g_lastYaw = 0, g_offset = 0; int g_still = 0; bool g_known = false;   // the title keeps its angles from an offset set at the spawn
    std::deque<Frame> g_frames;                      // swapped, not yet on the screen
    std::deque<uint64_t> g_handed;                   // presented, not yet flipped, oldest first
    struct Flipped { int64_t argument; uint64_t serial; };
    std::deque<Flipped> g_flips;
    int64_t g_shown = -1, g_said = 0;
    std::vector<float> g_total, g_made, g_done, g_wait;  // pad to picture, and its parts, ms
    uint32_t g_blanks = 0, g_repeats = 0;
    // Each picture shown twice, explained by the frames around it (MW2_STUTTERS): when the main thread last read the pad before it,
    // its swap, its flip and the blank that showed it.
    struct Past { uint64_t serial; int64_t read, swap, flip, shown; uint64_t cost[3]; };
    Past g_past[8] = {}; uint32_t g_pastCount = 0; int g_explain = 0;
    void Explain()
    {
        char line[900]; int n = std::snprintf(line, sizeof line, "REPEAT");
        for (uint32_t i = 6; i >= 1; i--)
        {
            const Past &b = g_past[(g_pastCount - i - 1) % 8], &f = g_past[(g_pastCount - i) % 8];
            n += std::snprintf(line + n, sizeof line - n, " | %llu: start +%.1f made %.1f done %.1f wait %.1f [new %.1f again %.1f ring %.1f]", (unsigned long long)f.serial % 10000,
                               (f.read - b.read) / 1e6, (f.swap - f.read) / 1e6, (f.flip - f.swap) / 1e6, (f.shown - f.flip) / 1e6,
                               (f.cost[0] - b.cost[0]) / 1e6, (f.cost[1] - b.cost[1]) / 1e6, (f.cost[2] - b.cost[2]) / 1e6);
        }
        std::fprintf(stderr, "%s\n", line);
    }

    float Mean(const std::vector<float>& v) { float s = 0; for (float x : v) s += x; return v.empty() ? 0 : s / float(v.size()); }

    void OnScreen(uint64_t serial, int64_t now)      // under the lock
    {
        while (!g_frames.empty() && g_frames.front().serial < serial) g_frames.pop_front();
        if (g_frames.empty() || g_frames.front().serial != serial) return;
        const Frame f = g_frames.front(); g_frames.pop_front();
        g_past[g_pastCount++ % 8] = { f.serial, f.read, f.swap, f.flip, now, { f.cost[0], f.cost[1], f.cost[2] } };
        if (g_explain && --g_explain == 0) Explain();
        if (!f.pad) return;
        g_total.push_back(float(now - f.pad) / 1e6f);
        g_made.push_back(float(f.swap - f.pad) / 1e6f);
        g_done.push_back(f.flip ? float(f.flip - f.swap) / 1e6f : 0);
        g_wait.push_back(f.flip ? float(now - f.flip) / 1e6f : 0);
    }
    void Say(int64_t now)                            // under the lock
    {
        if (now - g_said < 2'000'000'000) return;
        g_said = now;
        if (g_blanks) perf_overlay::SetTv(g_repeats, g_blanks);
        if (g_total.size() >= 5)
        {
            std::vector<float> sorted = g_total; std::sort(sorted.begin(), sorted.end());
            std::fprintf(stderr, "DELAY %.1f ms (95%% %.1f, frames %zu) = made %.1f + finished %.1f + waiting %.1f; blanks %u repeats %u\n",
                         Mean(g_total), sorted[sorted.size() * 95 / 100], sorted.size(), Mean(g_made), Mean(g_done), Mean(g_wait), g_blanks, g_repeats);
            perf_overlay::SetDelay(Mean(g_total), Mean(g_made), Mean(g_done), Mean(g_wait));
        }
        g_total.clear(); g_made.clear(); g_done.clear(); g_wait.clear(); g_blanks = g_repeats = 0;
    }
}

void delay_meter::Start() { g_on = env::Flag("MW2_DELAY_METER"); }
void delay_meter::PadRead() { g_pad = Now(); }
void delay_meter::View(float yaw, float pitch)
{
    std::lock_guard lock(g_lock);
    g_reads[g_readCount++ % 128] = { g_pad, yaw, pitch };
}
void delay_meter::Draw(const float* constants)
{
    const float* v = constants + kViewRegister * 4;
    const float length = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (!(length > 0.999f && length < 1.001f)) return;
    if (v[0] == g_unit[0] && v[1] == g_unit[1] && v[2] == g_unit[2]) g_votes++;
    else if (--g_votes <= 0) { g_unit[0] = v[0]; g_unit[1] = v[1]; g_unit[2] = v[2]; g_votes = 1; }
}
void delay_meter::Swap(uint64_t serial)
{
    const int64_t now = Now();
    const bool seen = g_votes > 20;
    const float yaw = std::atan2(g_unit[1], g_unit[0]) * 57.29578f, pitch = -std::asin(std::clamp(g_unit[2], -1.0f, 1.0f)) * 57.29578f;
    g_votes = 0;
    std::lock_guard lock(g_lock);
    int64_t pad = 0;
    if (seen && g_readCount > 40)
    {
        const float turned = std::fabs(Around(yaw - g_lastYaw));
        g_still = turned < 0.002f ? g_still + 1 : 0;
        g_lastYaw = yaw;
        const Read& newest = g_reads[(g_readCount - 1) % 128];
        if (g_still > 20)                            // nothing turns on either side: this is how far apart the two angles are
        {
            bool rests = true;
            for (int i = 2; i < 20; i++) rests &= g_reads[(g_readCount - i) % 128].yaw == newest.yaw;
            if (rests) { g_offset = Around(yaw - newest.yaw); g_known = true; }
        }
        if (g_known && turned > 0.25f)
        {
            float best = 0.06f;
            for (int i = 1; i < 30; i++)
            {
                const Read& r = g_reads[(g_readCount - i) % 128];
                const float off = std::fabs(Around(r.yaw + g_offset - yaw)) + std::fabs(r.pitch - pitch) * 0.1f;
                if (off < best) { best = off; pad = r.pad; }
            }
        }
    }
    g_frames.push_back({ serial, pad, now, 0, g_readCount ? g_reads[(g_readCount - 1) % 128].pad : 0,
        { stutters::Total(stutters::kNewTextures), stutters::Total(stutters::kRefreshedTextures), stutters::Total(stutters::kRingBatches) } });
    if (g_frames.size() > 64) g_frames.pop_front();
}
void delay_meter::Presented(uint64_t serial)
{
    std::lock_guard lock(g_lock);
#if defined(MW3_PS5)
    g_handed.push_back(serial);
    if (g_handed.size() > 64) g_handed.pop_front();
#else
    const int64_t now = Now(); OnScreen(serial, now); Say(now);   // no display to ask: up to the hand-over
#endif
}
void delay_meter::Flip(int64_t argument)
{
    std::lock_guard lock(g_lock);
    if (g_handed.empty()) return;
    const uint64_t serial = g_handed.front(); g_handed.pop_front();
    for (Frame& f : g_frames) if (f.serial == serial && !f.flip) f.flip = Now();
    g_flips.push_back({ argument, serial });
    if (g_flips.size() > 64) g_flips.pop_front();
}
void delay_meter::Blank(int64_t shown)
{
    const int64_t now = Now();
    std::lock_guard lock(g_lock);
    g_blanks++;
    static const bool explain = env::Flag("MW2_STUTTERS");
    if (shown == g_shown) { g_repeats++; if (explain && !g_explain && g_pastCount > 16) g_explain = 3; }
    else for (const Flipped& f : g_flips) if (f.argument == shown) { OnScreen(f.serial, now); break; }
    g_shown = shown;
    Say(now);
}
