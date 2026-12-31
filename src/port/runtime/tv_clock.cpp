#include "tv_clock.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include "env.h"

namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr int64_t kMs = 1'000'000;
    constexpr int kFrames = 64, kBehind = 4;   // a blank's frame is shown about this many blanks later
    int64_t Count(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count(); }

    std::mutex g_lock;
    struct { int64_t argument, at; } g_flips[16];
    uint32_t g_flipCount = 0;
    int64_t g_blank = 0, g_shown = -1;
    double g_period = 16'683'350.0;
    int64_t g_waits[kFrames]; uint32_t g_waitCount = 0;   // each with the moves made until then added, so they stay comparable
    int64_t g_moved = 0, g_movedBefore[kBehind] = {}; uint32_t g_blanks = 0;
    int64_t g_margin = 0; bool g_behind = false; int g_calm = 0, g_repeats = 0; int64_t g_lastRepeat = 0;

    // MW2_CATCH_UP=<tenths of a ms a frame> (40; 0 the way it was, up to 2 ms a frame from ten frames on): how fast the frames after a late one
    // get back to where they were before it. Until then every one is shown a refresh later than it has to be: 28 ms from the pad to the screen
    // where 20 is usual, for a second or two after each. MW2_CATCH_UP_AFTER=<frames> (4): how many are looked at first.
    int64_t CatchUp() { static const int64_t most = int64_t(env::Number("MW2_CATCH_UP", 40)) * kMs / 10; return most; }
    uint32_t CatchUpAfter() { static const uint32_t n = uint32_t(std::clamp<uint64_t>(env::Number("MW2_CATCH_UP_AFTER", 4), 1, 16)); return n; }

    std::atomic<int> g_level{ 0 };
    std::mutex g_turnLock;
    std::condition_variable g_turnWake;
    uint64_t g_turns = 0, g_taken = 0;

    int Level(Clock::time_point now)
    {
        static const char* plan = env::Text("MW2_LOW_DELAY");
        static const Clock::time_point start = now;
#if defined(MW3_PS5)
        if (!plan || !*plan) return 3;
#else
        if (!plan || !*plan) return 0;
#endif
        if (!std::strchr(plan, ':')) return *plan - '0';
        const double seconds = std::chrono::duration<double>(now - start).count();
        int on = 0; double at; int value, n;
        for (const char* p = plan; std::sscanf(p, "%lf:%d%n", &at, &value, &n) == 2;)
        {
            if (seconds >= at) on = value;
            p += n;
            if (*p != ',') break;
            p++;
        }
        return on;
    }
}

void tv_clock::Flip(int64_t argument)
{
    std::lock_guard lock(g_lock);
    g_flips[g_flipCount++ % 16] = { argument, Count(Clock::now()) };
}

void tv_clock::Blank(int64_t shown)
{
    const int64_t now = Count(Clock::now());
    std::lock_guard lock(g_lock);
    if (const int64_t d = now - g_blank; d > 16'000'000 && d < 17'400'000) g_period += (double(d) - g_period) / 100;
    g_blank = now;
    if (shown == g_shown)
    {
        // The waits before it are of frames a refresh less behind: kept, they say the ones after are cut too fine, and what was caught
        // up is given away again over the next second.
        if (CatchUp()) { g_waitCount = 0; g_behind = true; }
        // A picture twice: more room for a while, where it is the second in ten seconds. One alone is a burst of something new, and a
        // stall of several the title loading or building: no margin covers those.
        if (++g_repeats == 1 && g_calm > 30)
        {
            if (g_lastRepeat && now - g_lastRepeat < 10'000 * kMs) g_margin = std::min<int64_t>(g_margin + kMs / 2, 7 * kMs);
            g_lastRepeat = now;
            g_calm = 0;
            g_behind = true;
        }
        return;
    }
    g_repeats = 0;
    // MW2_DELAY_MARGIN=<tenths of a ms> (45): how long before its refresh a frame of the usual length is ready. Frames that come 3 to 4 ms
    // later than those are common on Dome, 6 or more are not.
    static const int64_t least = [] { const char* t = env::Text("MW2_DELAY_MARGIN"); return (t && *t ? std::atoi(t) : 45) * kMs / 10; }();
    g_margin = std::max(g_margin, least);
    if (++g_calm > 600 && g_margin > least) { g_margin -= kMs / 2; g_calm = 300; }
    g_shown = shown;
    for (const auto& f : g_flips)
        if (f.at && f.argument == shown)
        {
            const int64_t moved = g_movedBefore[g_blanks % kBehind];
            g_waits[g_waitCount++ % kFrames] = now - f.at + moved;
            break;
        }
}

bool tv_clock::Next(Time last, Time now, Time& next)
{
    const int on = Level(now);
    std::lock_guard lock(g_lock);
    static int was = 0;
    if (on != was)
    {
        was = on;
        g_waitCount = 0;
        std::fprintf(stderr, "TVCLOCK level %d\n", on);
    }
    const bool runs = on && Count(now) - g_blank < 200 * kMs;
    g_level.store(runs ? on : 0, std::memory_order_relaxed);
    { std::lock_guard turn(g_turnLock); g_turns++; }
    g_turnWake.notify_all();
    if (!runs) { g_waitCount = 0; return false; }
    int64_t move = 0;
    if (g_waitCount >= kFrames)
    {
        int64_t sorted[kFrames];
        std::copy(std::begin(g_waits), std::end(g_waits), sorted);
        std::nth_element(sorted, sorted + 2, sorted + kFrames);
        // The third shortest wait of the last 64, as it would be now; a later blank makes it shorter.
        const int64_t spare = sorted[2] - g_moved - g_margin;
        move = spare > 0 ? std::min<int64_t>(spare / 8, spare > 8 * kMs ? kMs / 2 : kMs / 4) : std::max<int64_t>(spare / 8, -kMs / 2);
    }
    // A late frame leaves the ones after it a whole refresh behind: gone within a few frames, not a second or two.
    constexpr uint32_t kLately = 10;
    if (CatchUp())
    {
        const uint32_t since = g_waitCount, after = CatchUpAfter();
        if (g_behind && since >= after)
        {
            // The shortest of the last few since, so that a frame that will be late again is not made later.
            int64_t shortest = INT64_MAX;
            for (uint32_t i = 1; i <= std::min(since, 8u); i++) shortest = std::min(shortest, g_waits[(g_waitCount - i) % kFrames]);
            const int64_t spare = shortest - g_moved - g_margin;
            if (spare > kMs) move = std::min(spare / 2 + kMs / 4, CatchUp());
            else if (since >= after + 8) g_behind = false;
        }
    }
    else if (g_waitCount >= kLately && Count(now) - g_lastRepeat > 180 * kMs)   // ten frames since
    {
        int64_t shortest = INT64_MAX;
        for (uint32_t i = 1; i <= kLately; i++) shortest = std::min(shortest, g_waits[(g_waitCount - i) % kFrames]);
        if (const int64_t spare = shortest - g_moved - g_margin; g_behind && spare > kMs) move = std::min<int64_t>(spare / 4 + kMs / 4, 2 * kMs);
        else if (g_behind && Count(now) - g_lastRepeat > 200 * kMs) g_behind = false;
    }
    g_moved += move;
    g_movedBefore[g_blanks++ % kBehind] = g_moved;
    next = last + std::chrono::nanoseconds(int64_t(g_period) + move);
    static int64_t said = 0;
    if (Count(now) - said > 2000 * kMs)
    {
        said = Count(now);
        std::fprintf(stderr, "TVCLOCK period %.1f us moved %.2f ms margin %.1f\n", g_period / 1000, double(g_moved) / 1e6, double(g_margin) / 1e6);
    }
    return true;
}

bool tv_clock::HandsOverAtOnce() { return g_level.load(std::memory_order_relaxed) >= 2; }
bool tv_clock::SendsEarly() { return g_level.load(std::memory_order_relaxed) >= 3; }
bool tv_clock::LetsGo() { return g_level.load(std::memory_order_relaxed) >= 1; }

void tv_clock::WaitForTurn()
{
    std::unique_lock lock(g_turnLock);
    if (HandsOverAtOnce())
        g_turnWake.wait_for(lock, std::chrono::milliseconds(50), [] { return g_turns != g_taken; });
    g_taken = g_turns;
}
