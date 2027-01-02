// Survival's options and the pause of both (survival_options.h).
#include "survival_options.h"
#include "title.h"

#if defined(MW3_TITLE)
#include "console.h"
#include "env.h"
#include "first_run_safe_area.h"
#include "kernel/kernel.h"
#include "log.h"
#include "online/direct.h"
#include "shop_more.h"
#include "survival_team.h"
#include "weapon_stats.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

namespace
{
    using survival::Options;
    struct Field { const char* name; int Options::* value; std::array<int, 8> choices; int bits = 3; };   // sent as the place in the list: only ever add to an end
    constexpr Field kFields[] = {
        { "MW2_SURVIVAL_BETWEEN", &Options::between, { 30, 10, 15, 45, 60, 90, 120, 180 } },
        { "MW2_SURVIVAL_MONEY", &Options::money, { 0, 1000, 2500, 5000, 10000, 25000, 50000, 0 } },
        { "MW2_SURVIVAL_EARN", &Options::earn, { 1, 2, 3, 5, 1, 1, 1, 1 } },
        { "MW2_SURVIVAL_DOWN", &Options::down, { 0, 30, 60, 120, 180, 240, 0, 0 } },
        { "MW2_SURVIVAL_HURT", &Options::hurt, { 1, 0, 2, 1, 1, 1, 1, 1 } },
        { "MW2_SURVIVAL_PERKS", &Options::held, { 4, 1, 2, 3, 5, 6, 8, 11 } },
        { "MW2_SURVIVAL_MORE_PERKS", &Options::perks, { 1, 0, 1, 1, 1, 1, 1, 1 }, 1 },
        { "MW2_SURVIVAL_ARMOR", &Options::armor, { 1, 0, 1, 1, 1, 1, 1, 1 }, 1 },
        { "MW2_SURVIVAL_LAST", &Options::last, { 0, 1, 2, 0, 0, 0, 0, 0 }, 2 },
        { "MW2_SURVIVAL_HEALTH", &Options::health, { 0, 1, 2, 0, 0, 0, 0, 0 }, 2 },
        { "MW2_SURVIVAL_PURSE", &Options::purse, { 0, 1, 0, 0, 0, 0, 0, 0 }, 1 },
    };
    std::mutex g_lock;
    Options g_mine, g_match;
    survival_team::Sees g_sees[2];              // the host and the guest

    // The first five in the low 15 bits and 1 above them, the later ones from there.
    uint32_t Pack(const Options& o)
    {
        uint32_t out = 0x8000;
        int at = 0;
        for (const Field& f : kFields)
        {
            const auto it = std::find(f.choices.begin(), f.choices.end(), o.*f.value);
            out |= uint32_t(it == f.choices.end() ? 0 : it - f.choices.begin()) << at;
            at += f.bits;
            if (at == 15) at++;
        }
        return out;
    }
    Options Unpack(uint32_t in)
    {
        Options o;
        int at = 0;
        for (const Field& f : kFields) { o.*f.value = f.choices[in >> at & ((1u << f.bits) - 1)]; at += f.bits; if (at == 15) at++; }
        return o;
    }

    std::atomic<bool> g_stopped{ false };
}

// (dvar, number). Each of the host's frames lets a guest's match go on that stands still: not while both have paused.
GUEST_HOOK(T_Dvar_SetInt)
{
    if (!ctx.r4.u32 && g_stopped.load(std::memory_order_relaxed) && ctx.r3.u32 == PPC_LOAD_U32(T_DATA_ClPausedDvar)) return;
    GUEST_ORIG(T_Dvar_SetInt)(ctx, base);
}

void survival::Set(const char* name, int value)
{
    std::lock_guard held(g_lock);
    for (const Field& f : kFields) if (!std::strcmp(f.name, name)) g_mine.*f.value = value;
    online::direct::Options(Pack(g_mine));
}

bool survival::Mine(const char* name)
{
    return std::any_of(std::begin(kFields), std::end(kFields), [&](const Field& f) { return !std::strcmp(f.name, name); });
}

bool survival::Own(const char* name) { return !std::strcmp(name, "MW2_SURVIVAL_HEALTH") || !std::strcmp(name, "MW2_SURVIVAL_PURSE"); }

void survival::LevelLoads()
{
    bool host = false;
    const uint64_t friendId = kernel::MatchedWith(host);
    const uint32_t theirs = friendId ? online::direct::OptionsOf(friendId) : 0;
    std::lock_guard held(g_lock);
    g_match = !friendId ? g_mine : !theirs ? Options{} : host ? g_mine : Unpack(theirs);
    const auto sees = [](const Options& o) { return survival_team::Sees{ o.health, o.purse != 0 }; };
    const Options guest = friendId && theirs ? host ? Unpack(theirs) : g_mine : Options{};
    g_sees[0] = sees(g_match);
    g_sees[1] = sees(guest);
    shop_more::For({ g_match.armor != 0, g_match.perks != 0, g_match.held });
    LOGI("survival: %s: %d s between rounds, %d money, x%d earned, %d s down, friends %s, %d perks held, %s perks, %s armor", !friendId ? "alone" : !theirs ? "with someone whose options are not known" : host ? "as the host" : "the host's",
         g_match.between, g_match.money, g_match.earn, g_match.down, g_match.hurt == 2 ? "hurt by explosives" : g_match.hurt ? "can be hurt" : "cannot be hurt",
         g_match.held, g_match.perks ? "more" : "the title's", g_match.armor ? "more" : "the title's");
}

// The time between rounds is a number in the title's own script: var_0 = 30, and var_1 = 5 after it.
void survival::Stock(const std::string& path, uint8_t* code, uint32_t size)
{
    if (path != "maps/_so_survival") return;
    std::lock_guard held(g_lock);
    uint8_t* found = nullptr;
    int many = 0;
    static constexpr uint8_t kAfter[] = { 0x46, 0, 0x04, 5, 0x46, 1 };   // kept in local 0; 5; kept in local 1
    for (uint32_t i = 0; i + 8 <= size; i++)
        if (code[i] == 0x04 && !std::memcmp(code + i + 2, kAfter, sizeof kAfter)) { found = code + i + 1; many++; }
    if (many != 1) { LOGW("survival: the time between rounds was found %d times, and stays", many); return; }
    if (*found != uint8_t(g_match.between)) LOGI("survival: %d s between rounds, were %d", g_match.between, *found);
    *found = uint8_t(g_match.between);
}

std::string_view survival::Script()
{
    static std::string text;
    std::lock_guard held(g_lock);
    if (kernel::LevelAsked().find("so_survival") == std::string::npos) return {};
    const auto number = [](int n) { return std::to_string(n); };
    text = "main()\n{\n    if ( !issubstr( getdvar( \"mapname\" ), \"so_survival\" ) )\n        return;\n\n" + shop_more::Main() + survival_team::Main(g_match.last) + R"(}

init()
{
    if ( !issubstr( getdvar( "mapname" ), "so_survival" ) )
        return;

    level thread begin();
    level thread fought();
}

begin()
{
    while ( !isdefined( level.players ) || level.players.size < 1 )
        wait 0.05;

    for ( i = 0; i < level.players.size; i++ )
    {
        level.players[i] thread player();
        level.players[i] thread guns( "port_guns" + i );
    }

    while ( !isdefined( level.armory ) || !isdefined( level.ks ) || !isdefined( level.ks.killstreaktypes ) || !isdefined( level.ks.killstreaktypes["specialty_stalker"] ) )
        wait 0.05;

)" + shop_more::Begin() + survival_team::Begin(g_match.last, g_sees[0], g_sees[1]) + R"(}

// Counts on while a wave is being fought (Fighting).
fought()
{
    level endon( "special_op_terminated" );
    count = 0;

    for (;;)
    {
        wait 1;

        if ( isdefined( level.survival_wave_intermission ) && level.survival_wave_intermission )
            continue;

        count++;
        setdvar( "port_fought", count );
    }
}

// What each carries, for the page that tells of it (weapon_stats.cpp).
guns( where )
{
    was = "";

    for (;;)
    {
        now = "";
        list = self getweaponslistprimaries();

        foreach ( one in list )
            now = now + one + " ";

        if ( now != was )
            setdvar( where, now );

        was = now;
        wait 1;
    }
}

player()
{
    self endon( "death" );

    while ( !isdefined( self.survival_credit ) || !isdefined( self.summary ) || !isdefined( self.summary["rankxp"] ) )
        wait 0.05;

    wait 0.2;
)";
    if (g_match.earn > 1) text += "    self thread earns();\n";
    if (g_match.down) text += "    self thread down();\n";
    if (g_match.money) text += "    self.survival_credit = self.survival_credit + " + number(g_match.money) + ";\n    self notify( \"credit_updated\" );\n";
    text += R"(}

earns()
{
    self endon( "death" );
    had = self.summary["rankxp"];

    for (;;)
    {
        self waittill( "xp_updated" );
        wait 0.05;
        more = self.summary["rankxp"] - had;
        had = self.summary["rankxp"];

        if ( more <= 0 )
            continue;

        self.survival_credit = self.survival_credit + more * )" + number(g_match.earn - 1) + R"(;
        self notify( "credit_updated" );
    }
}

down()
{
    for (;;)
    {
        if ( isdefined( self.laststand_info ) )
            self.laststand_info.bleedout_time_default = )" + number(g_match.down) + R"(;

        level waittill( "wave_ended" );
        wait 0.1;
    }
}
)";
    text += shop_more::Functions() + survival_team::Functions();
    return text;
}

// Friendly fire off: a player's hit on the other is no hit; for explosives only, one of a grenade, a rocket or a charge still is. (The title's own scale for it, g_friendlyfireDamageScale, leaves 1 of any hit.)
// What our own scripts do (the Ray Gun's ball and blast, Electric Cherry: the player both by what and by whom, no means) is the same wherever it lands.
static thread_local bool t_whole = false;
GUEST_HOOK(T_HitPlaceFactor)
{
    if (t_whole) { ctx.f1.f64 = 1.0; return; }
    GUEST_ORIG(T_HitPlaceFactor)(ctx, base);
}
GUEST_HOOK(T_G_Damage)
{
    const auto player = [&](uint32_t at) { return at && PPC_LOAD_U32(at + 268); };
    if (g_match.hurt != 1 && ctx.r3.u32 != ctx.r5.u32 && player(ctx.r3.u32) && player(ctx.r5.u32) && !(g_match.hurt == 2 && shop_more::Blast(ctx.r10.u32))) { ctx.r3.u64 = 0; return; }
    const auto perks = [&](uint32_t at) { return player(at) ? uint32_t(PPC_LOAD_U32(PPC_LOAD_U32(at + 268) + T_PLAYER_PERKS)) : 0u; };
    const int much = shop_more::Damage(ctx.r8.s32, ctx.r10.u32, perks(ctx.r3.u32), player(ctx.r3.u32) ? 0 : perks(ctx.r5.u32), ctx.r3.u32 == ctx.r5.u32);
    static const bool trace = env::Flag("MW2_TRACE_HITS");
    if (trace) LOGI("hit: %X by %X of %X, %d -> %d, flags %X, means %u, perks %X and %X", ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r8.s32, much, ctx.r9.u32, ctx.r10.u32, perks(ctx.r3.u32), perks(ctx.r5.u32));
    if (much <= 0 && ctx.r8.s32 > 0) { ctx.r3.u64 = 0; return; }
    ctx.r8.s64 = much;
    const bool before = t_whole;
    t_whole = ctx.r10.u32 == 0 && ctx.r4.u32 == ctx.r5.u32 && player(ctx.r5.u32);
    GUEST_ORIG(T_G_Damage)(ctx, base);
    t_whole = before;
}

// Whether a step of the match is under way for the next picture, which the picture then waits for. A guest's waits for the host in turn,
// who stands still too: the picture, and the menu with it, goes on without the step, which is there when they play on.
GUEST_HOOK(T_MatchStepUnderWay)
{
    GUEST_ORIG(T_MatchStepUnderWay)(ctx, base);
    if (!ctx.r3.u32 || !g_stopped.load(std::memory_order_relaxed)) return;
    PPCContext own = ctx;
    own.r1.u64 = ctx.r1.u32 - 0x100;
    GUEST_FUNC(T_MatchStepDone)(own, base);
    if (!own.r3.u32) ctx.r3.u64 = 0;
}

// A match of two goes on under the pause menu, as the other player is in it. When both have it open nobody is, and both stop, each for
// itself. The guest's copy waits inside a frame for the host's next, and its menu with it, so the guest stops first, while the host's
// still come, and the host when the guest says so, which it does once its own frames have come round for a while without a wait; the few frames between are kept (the title has room for 20) and played when they go
// on. The menu alone counts, not the shop, whose purchases need the match.
static std::atomic<int64_t> g_fought{ 0 };      // when the script's count last went on
static int64_t Milliseconds() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool survival::Fighting() { const int64_t at = g_fought.load(std::memory_order_relaxed); return at && Milliseconds() - at < 3000; }
static void LookIfFought(uint8_t* base)
{
    static uint32_t frames = 0, found = 0;
    static std::string was;
    if (frames++ % 20) return;
    const auto text = [&](uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u ? reinterpret_cast<const char*>(base + at) : ""; };
    const auto is = [&](uint32_t at) { return !std::strcmp(text(PPC_LOAD_U32(at)), "port_fought"); };
    if (!found || !is(found))
    {
        found = 0;
        if (frames % 200 != 1) return;
        for (uint32_t i = 0; i < 4096 && !found; i++) if (is(T_DATA_Dvars + i * 0x44)) found = T_DATA_Dvars + i * 0x44;
        if (!found) return;
    }
    const std::string now = text(PPC_LOAD_U32(found + 8));
    if (now != was && !was.empty()) g_fought = Milliseconds();
    was = now;
}

void survival::Frame(PPCContext& ctx, uint8_t* base)
{
    static const bool off = env::Text("MW2_PAUSE_BOTH") && !env::Flag("MW2_PAUSE_BOTH");
    static std::chrono::steady_clock::time_point since{};
    static int rounds = 0;
    LookIfFought(base);
    kernel::ProfilesKept(Fighting());
    const bool menu = safe_area::Paused(base);
    if (bool mine = true; menu) { const bool alone = !kernel::MatchedWith(mine); weapon_stats::Frame(ctx, base, true, alone || mine ? 0 : 1); }
    else weapon_stats::Frame(ctx, base, false, 0);
    if (off) return;
    if (!menu && !g_stopped) { online::direct::Paused(false, false); return; }
    bool host = false;
    const uint64_t friendId = menu ? kernel::MatchedWith(host) : 0;
    const int theirs = friendId ? online::direct::PausedToo(friendId) : 0;
    const bool stop = (theirs & 1) && (g_stopped || !host || (theirs & 2));
    if (stop != g_stopped)
    {
        g_stopped = stop;
        since = std::chrono::steady_clock::now(); rounds = 0;
        LOGI("survival: %s", stop ? "both players have paused: the match stops" : "the match goes on");
        // Nobody is given up for being quiet meanwhile; a friend who leaves is known by their Hellos, and the title's own limit is back then.
        if (stop) console::RunNow("set " T_COOP_TIMEOUT_DVAR " 2000000000");
        else console::RunNow(("set " T_COOP_TIMEOUT_DVAR " " + std::to_string(std::clamp<uint64_t>(env::Number("MW2_COOP_TIMEOUT_MS", 15000), 1000, 65535))).c_str());
        PPCContext own = ctx;
        own.r1.u64 = ctx.r1.u32 - 0x100;
        own.r3.u64 = PPC_LOAD_U32(T_DATA_ClPausedDvar);
        own.r4.u64 = stop;
        GUEST_FUNC(T_Dvar_SetInt)(own, base);
    }
    const bool settled = g_stopped && ++rounds > 12 && std::chrono::steady_clock::now() - since > std::chrono::milliseconds(300);
    online::direct::Paused(menu, settled);
}
#else
void survival::Set(const char*, int) {}
bool survival::Mine(const char*) { return false; }
bool survival::Own(const char*) { return false; }
bool survival::Fighting() { return false; }
void survival::LevelLoads() {}
std::string_view survival::Script() { return {}; }
void survival::Stock(const std::string&, uint8_t*, uint32_t) {}
void survival::Frame(PPCContext&, uint8_t*) {}
#endif
