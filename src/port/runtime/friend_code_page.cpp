// The page of friend codes (friend_code_page.h).
#include "friend_code_page.h"
#include "console.h"
#include "env.h"
#include "log.h"
#include "native_panel.h"
#include "online/direct.h"
#include "online/service.h"
#include "ray_gun.h"
#include "toast.h"
#include "unlock_switch.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <map>
#include <mutex>
#include <string>

namespace
{
    namespace direct = online::direct;
    constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
    constexpr char kKeys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    constexpr int kAcross = 9, kLetters = int(sizeof kKeys) - 1;
    constexpr size_t kCode = 20, kShortCode = 16, kName = 15;

    enum class View { List, Code, Name, Invite };
    enum { kAdd, kNameRow, kNew, kFirstFriend };

    std::mutex g_lock;
    std::atomic<bool> g_open{ false };
    bool g_was = false, g_swallow = false, g_sure = false;
    View g_view = View::List;
    int g_focus = 0, g_key = 0;
    uint16_t g_held = 0;
    uint64_t g_version = 1;
    std::string g_typed, g_said, g_name, g_seen, g_from;
    uint64_t g_fromId = 0;
    std::map<uint64_t, bool> g_answered;   // the invitations shown, until they are gone
    std::chrono::steady_clock::time_point g_told{};

    // Playing with a friend by one press: a private Survival lobby is opened, and they are invited once it is there.
    uint64_t g_with = 0;
    std::string g_withName;
    bool g_hosted = false;
    std::chrono::steady_clock::time_point g_asked{};

    void Pop(const std::string& header, const std::string& line) { toast::Show(toast::Compose(header, line, {}, toast::HeightFor(toast::WindowHeight()))); }

    // How it stands with a friend: a word or two beside the name, and what to do about it below.
    struct Standing { std::string brief, first, second; bool gold = false; };
    Standing How(const direct::Known& one)
    {
        const std::string name = one.name.empty() ? "them" : one.name;
        const direct::Reach reach = direct::Reachable();
        if (one.here) return { "Online", "Press @ to play with " + name + ".", "It opens a Survival game and invites them.", true };
        if (one.release > 0) return { "Has a newer version", "You need the newer version of MW3 Recomp", "to play with " + name + ".", true };
        if (one.release < 0) return { "Has an older version", "Ask " + name + " to update MW3 Recomp.", "You both need the same version.", true };
        if (one.gun > 0) return { "Ray Gun: on for them only", name + " has the Ray Gun on. Yours is off.", "Make it the same in PS5 Settings, then restart the game.", true };
        if (one.gun < 0) return { "Ray Gun: on for you only", "You have the Ray Gun on. It is off for " + name + ".", "Make it the same in PS5 Settings, then restart the game.", true };
        if (one.unlocked > 0) return { "Everything unlocked: on for them only", name + " has Everything unlocked on. Yours is off.", "Make it the same in PS5 Settings, then restart the game.", true };
        if (one.unlocked < 0) return { "Everything unlocked: on for you only", "You have Everything unlocked on. It is off for " + name + ".", "Make it the same in PS5 Settings, then restart the game.", true };
        if (reach == direct::Reach::Home || reach == direct::Reach::Off) return { "You are offline", "Your PS5 can't reach the internet from the game.", "Check its connection, then open the game again." };
        if (!one.name.empty()) return { "Not playing", name + " is not in the game right now.", "They connect by themselves when they open it." };
        if (one.found && one.trying > 25)
            return { "Can't connect yet", "Found them, but a router seems to be in the way. Keep both games open.",
                     reach == direct::Reach::Open ? "If it stays: they type your code too, or turn on UPnP in their router." : "If it stays: turn on UPnP in one of your routers, then open the game again.", true };
        if (one.found) return { "Connecting...", "Found them. Connecting your consoles now.", "", true };
        if (one.trying < 40) return { "Looking for them...", "Ask them to open MW3 Recomp and leave it on.", "Finding each other can take half a minute." };
        if (reach == direct::Reach::Maybe) return { "No answer yet", "Is their game open? Then your router may be strict:", "ask them to type your code too." };
        return { "No answer yet", "Ask them to open MW3 Recomp. If it is open,", "check the code with them, or type each other's." };
    }

    void Say(std::string text) { g_said = std::move(text); g_version++; }

    void Shut(uint16_t buttons)
    {
        g_open = false;
        g_swallow = buttons != 0;
        g_version++;
        native_panel::Hide();
        screen::Release(screen::Which::Codes);
    }

    void Tell()
    {
        const auto now = std::chrono::steady_clock::now();
        const uint32_t window = toast::WindowHeight();
        if (!screen::Drawn() || now - g_told < std::chrono::seconds(6) || !window) return;
        g_told = now;
        screen::Image image;
        screen::Sheet sheet(image, std::max<uint32_t>(24, window * 5 / 100) & ~1u, 200, 40, 1);
        sheet.Fill(0, 0, 200, 40, screen::kBack);
        const float x = sheet.Text(screen::Font::Entry, 16, 4, screen::kAmber, "X");
        sheet.Text(screen::Font::Entry, x + 12, 4, screen::kWhite, "Add a friend");
        toast::Show({ std::move(image.pixels), image.width, image.height });
    }

    void Done()
    {
        if (g_view == View::Name)
        {
            while (!g_typed.empty() && g_typed.back() == ' ') g_typed.pop_back();
            if (g_typed.empty()) return Say("A name needs at least one letter");
            direct::SaveName(g_typed);
            g_name = g_typed;
            g_view = View::List;
            return Say("Friends see the new name the next time you open the game");
        }
        switch (direct::Add(g_typed))
        {
        case direct::Added::NotACode: return Say(g_typed.size() < kShortCode ? "A code has 16 or 20 letters and digits" : "That is not a code. Check it letter by letter");
        case direct::Added::Own:      return Say("That is your own code. Type your friend's");
        case direct::Added::Already:  Say("Already added. Their address was updated"); break;
        case direct::Added::Yes:      Say("Added. They show up here when they are playing"); break;
        }
        g_view = View::List;
    }

    // Most codes have 16 letters, some 20. When 16 are in and they are no code, it is the longer kind or there is a slip: room for the rest, and say so.
    bool Longer() { return g_typed.size() > kShortCode || (g_typed.size() == kShortCode && !direct::IsCode(g_typed)); }

    void Typing(uint16_t pressed)
    {
        const int rows = (kLetters + kAcross - 1) / kAcross;
        int x = g_key % kAcross, y = g_key / kAcross;
        if (pressed & kLeft) x = (x + kAcross - 1) % kAcross;
        if (pressed & kRight) x = (x + 1) % kAcross;
        if (pressed & kUp) y = (y + rows - 1) % rows;
        if (pressed & kDown) y = (y + 1) % rows;
        g_key = y * kAcross + x;
        if ((pressed & kA) && g_typed.size() < (g_view == View::Code ? kCode : kName))
        {
            const char c = kKeys[g_key];
            // A name is written the usual way: a capital first, then small letters.
            const bool first = g_typed.empty() || g_typed.back() == ' ';
            g_typed += g_view == View::Name && !first ? char(std::tolower(c)) : c;
            g_said.clear();
            if (g_view == View::Code && g_typed.size() == kShortCode) Say(Longer() ? "Is the code longer? Keep typing. If not, check each letter" : "That is a whole code. Press Done");
            if (g_view == View::Code && g_typed.size() == kCode) Say(direct::IsCode(g_typed) ? "That is a whole code. Press Done" : "One letter is wrong. Check them one by one");
        }
        if ((pressed & kX) && !g_typed.empty()) { g_typed.pop_back(); g_said.clear(); }
        g_version++;
        if (pressed & kStart) Done();
        else if (pressed & kB) { g_view = View::List; Say(""); }
    }

    void Listing(uint16_t pressed, uint16_t buttons)
    {
        const auto friends = direct::Friends();
        const int lines = kFirstFriend + int(friends.size());
        g_focus = std::min(g_focus, lines - 1);
        if (pressed & (kUp | kDown)) { g_focus = (g_focus + ((pressed & kDown) ? 1 : lines - 1)) % lines; g_sure = false; Say(""); }
        if (pressed & (kB | kStart | kBack)) return Shut(buttons);
        const bool person = g_focus >= kFirstFriend;
        if (person && (pressed & kA))
        {
            const auto& one = friends[size_t(g_focus - kFirstFriend)];
            if (!one.here) return Say("");   // why not stands below already
            g_with = one.id;
            g_withName = one.name;
            g_hosted = false;
            g_asked = std::chrono::steady_clock::now();
            Shut(buttons);
            native_panel::Leave();
            return;
        }
        if (!(pressed & (person ? kX : kA))) return;
        if (g_focus == kAdd || g_focus == kNameRow)
        {
            g_view = g_focus == kAdd ? View::Code : View::Name;
            g_typed = g_focus == kAdd ? "" : g_name;
            g_key = 0;
            return Say("");
        }
        if (!g_sure)
        {
            g_sure = true;
            return Say(g_focus == kNew ? "Everyone who has your code now must get the new one. Press again to do it" : "Press again to remove them");
        }
        g_sure = false;
        if (g_focus == kNew) { direct::NewCode(); Say("You have a new code"); }
        else { direct::Remove(size_t(g_focus - kFirstFriend)); Say("Removed"); }
    }

    // What changes by itself: the code, once the router has answered, and who is here.
    std::string Now(const std::vector<direct::Known>& friends)
    {
        std::string now = direct::MyCode() + char('0' + int(direct::Reachable()));
        for (const auto& one : friends) now += one.name + How(one).brief;
        return now;
    }
}

// An invitation that came: shown as one of the title's popups when it is at its menus, or as soon as it is back at them.
static void LookForInvites()
{
    static uint32_t reads = 0;
    if (++reads % 16 || !native_panel::Ready()) return;
    auto* service = online::Get();
    std::vector<online::Service::Here> here;
    if (!service || !service->PlayersHere(here)) return;
    std::lock_guard lock(g_lock);
    for (auto it = g_answered.begin(); it != g_answered.end();)
        it = std::any_of(here.begin(), here.end(), [&](const auto& one) { return one.id == it->first && one.invites; }) ? std::next(it) : g_answered.erase(it);
    if (g_open && g_view == View::Invite)
    {
        if (!std::any_of(here.begin(), here.end(), [](const auto& one) { return one.id == g_fromId && one.invites; })) Shut(0);   // taken back, or gone
        return;
    }
    if (g_open || !native_panel::InMenus()) return;
    for (const auto& one : here)
    {
        if (!one.invites || g_answered.count(one.id) || !screen::Claim(screen::Which::Codes)) continue;
        g_from = one.name;
        g_fromId = one.id;
        g_answered[one.id] = true;
        g_open = true;
        g_view = View::Invite;
        g_sure = false;
        Say("");
        return;
    }
}

// A friend who comes while the player is at the menus is told of, and the friend chosen to play with gets the lobby and the invitation.
static void Together()
{
    static uint32_t reads = 0;
    if (++reads % 16) return;
    static std::map<uint64_t, bool> was;
    const auto friends = direct::Friends();
    std::lock_guard lock(g_lock);
    for (const auto& one : friends)
    {
        if (!one.id) continue;
        if (one.here && !was[one.id] && !g_open && !g_with && native_panel::InMenus()) Pop(one.name + " is online", "Special Ops, Play with a friend");
        was[one.id] = one.here;
        // Said once, as soon as it is known: the two would play two different games.
        static std::map<uint64_t, int> told;
        const int differs = one.gun ? one.gun : one.unlocked * 2;
        if (differs && told[one.id] != differs && !g_with && native_panel::InMenus())
            Pop("You can't play with " + one.name + " yet", differs == 1 ? "Their Ray Gun is on, yours is off" : differs == -1 ? "Your Ray Gun is on, theirs is off" : differs > 0 ? "They have Everything unlocked, you do not" : "You have Everything unlocked, they do not"), told[one.id] = differs;
        if (one.here) told[one.id] = 0;
    }
    auto* service = online::Get();
    if (!g_with || !service) return;
    const auto now = std::chrono::steady_clock::now();
    std::vector<online::Service::Here> here;
    service->PlayersHere(here);
    const auto them = std::find_if(here.begin(), here.end(), [](const auto& one) { return one.id == g_with; });
    if (now - g_asked > std::chrono::seconds(25))
    {
        Pop("Could not invite " + g_withName, "Try again, or use Private Match");
        g_with = 0;
    }
    else if (them == here.end()) return;
    else if (!g_hosted && them->joinable && service->JoinPeer(g_with)) { Pop("Joining " + g_withName, "They have a game open"); g_with = 0; }
    else if (!g_hosted && !service->InviteFriend(g_with))
    {
        // What the title's Private Match and Survival do, one after the other.
        g_hosted = true;
        LOGI("friends: a lobby is opened for %s", g_withName.c_str());
        for (const char* one : { "set arcademode 0", "set arcademode_full 0", "set start 0", "set solo_play 0", "set ui_last_opened_group 0", "set ui_skip_level_select 0", "set ui_online_coop 1",
                                 "set coop_matching_type_search 0", "set so_survival 1", "set specops_map_groupnum 1", "set specops_map_itemnum 0", "set so_ophud_player0 0", "set so_ophud_player1 0",
                                 "xrequirelivesignin", "stopPrivateListen", "coopStopSearch", "set arcademode_lives 2", "set arcademode_combined_score 0", "set splitscreen 0", "set mblur_enable 0",
                                 "startPrivateListen", "set coop_mapName so_survival_mp_paris", "set coop_localUserChoiceMapName so_survival_mp_paris" })
            console::RunNow(one);
    }
    else if (!g_hosted || service->InviteFriend(g_with))
    {
        Pop("Invited " + g_withName, "Choose Start Op when they are here");
        g_with = 0;
    }
}

static bool Take(uint16_t buttons, bool friends, bool row)
{
    std::lock_guard lock(g_lock);
    uint16_t pressed = buttons & ~g_held;
    // A direction held goes on by itself, as on any keyboard.
    static std::chrono::steady_clock::time_point next;
    if (const auto now = std::chrono::steady_clock::now(); pressed) next = now + std::chrono::milliseconds(350);
    else if (g_open && (buttons & (kUp | kDown | kLeft | kRight)) && now >= next)
    {
        next = now + std::chrono::milliseconds(90);
        pressed = buttons & (kUp | kDown | kLeft | kRight);
    }
    g_held = buttons;
    if (!g_open)
    {
        friends = friends && direct::Reachable() != direct::Reach::Off;
        row = row && native_panel::Ready();
        const bool native = native_panel::Ready();
        if (friends && !g_was && !native) Tell();
        g_was = friends;
        if (g_swallow) { g_swallow = buttons != 0; return true; }
        if (!(row ? pressed & kA : friends && (pressed & (native ? kY : kX))) || !screen::Claim(screen::Which::Codes)) return false;
        if (g_name.empty()) g_name = online::Inputs().name ? *online::Inputs().name : online::Inputs().profileName;
        g_open = true;
        g_view = View::List;
        g_focus = row && !direct::Friends().empty() ? int(kFirstFriend) : 0;
        g_sure = false;
        Say("");
        LOGI("friends: the page of codes opens");
        return true;
    }
    if (native_panel::Ready() ? native_panel::Lost() : !friends) { Shut(buttons); return true; }   // the title went elsewhere: into a game that was joined
    if (!pressed) return true;
    if (g_view == View::Invite)
    {
        if (pressed & (kA | kB)) Shut(buttons);
        if (!(pressed & kA)) return true;
        if (auto* service = online::Get()) service->AcceptLast();
        return true;
    }
    if (g_view == View::List) Listing(pressed, buttons);
    else Typing(pressed);
    return true;
}

// The page as one of the title's menus: its frame, fonts, colours and buttons.
static void ShowNative()
{
    std::lock_guard lock(g_lock);
    static uint64_t shown = 0;
    static bool open = false;
    if (!g_open || !native_panel::Ready()) { open = false; return; }
    const auto friends = direct::Friends();
    if (std::string now = Now(friends); now != g_seen) { g_seen = std::move(now); g_version++; }
    if (open && shown == g_version) return;
    open = true;
    shown = g_version;
    using namespace native_panel;
    constexpr uint32_t kWhite = 0xFFFFFFFF, kDim = 0xB9C0B9FF, kGold = 0xFFC040FF, kInk = 0x101410FF, kBar = 0x8F9F86FF, kStripe = 0xFFFFFF0A, kKey = 0xFFFFFF14;
    constexpr float kLeftSide = -254, kWideText = 508;
    Page page;
    const auto say = [&](std::string text, float x, float y, float width, uint32_t colour, float size = 0.375f, Side side = Side::Left, Font font = Font::Text) {
        page.words.push_back({ std::move(text), x, y, width, size, font, side, colour });
    };
    const auto button = [&](const char* words, const char* glyph, float right) {
        say(words, right - 170, 368, 146, kWhite, 0.375f, Side::Right);
        say(glyph, right - 22, 368, 20, kWhite, 0.306f, Side::Middle);
    };
    if (g_view == View::Invite)
    {
        page.half = 150; page.top = 165; page.bottom = 285;
        say("GAME INVITE", -150, 167, 300, kWhite, 0.5f, Side::Middle, Font::Title);
        say(g_from, -150, 199, 300, kGold, 0.5f, Side::Middle);
        say("wants you in their game", -150, 224, 300, kWhite, 0.375f, Side::Middle);
        say("Accept", -34, 263, 60, kWhite, 0.375f, Side::Right); say("@PLATFORM_NAVBAR_BUTTON_FOCUSED_SELECTBUTTON", 28, 263, 20, kWhite, 0.306f, Side::Middle);
        say("Decline", 52, 263, 66, kWhite, 0.375f, Side::Right); say("@PLATFORM_BACK_BUTTON", 122, 263, 20, kWhite, 0.306f, Side::Middle);
    }
    else if (g_view == View::List)
    {
        say("PLAY WITH A FRIEND", -266, 22, 532, kWhite, 0.5f, Side::Middle, Font::Title);
        const std::string code = direct::MyCode();
        const direct::Reach reach = direct::Reachable();
        say("Your friend code", kLeftSide, 50, kWideText, kDim);
        say(!code.empty() ? code : reach == direct::Reach::Off ? "Off" : reach == direct::Reach::Home ? "Still trying..." : "One moment...", kLeftSide, 72, kWideText, kGold, 0.55f);
        say(reach == direct::Reach::Open    ? "Give it to a friend, or enter theirs. One of you is enough."
            : reach == direct::Reach::Maybe ? "Give it to a friend, or enter theirs. Your router is strict, so it can take a minute."
            : reach == direct::Reach::Home  ? "Your PS5 can't reach the internet from the game. Check its connection."
            : reach == direct::Reach::Off   ? "Turned off. You can turn on Play with friends in PS5 Settings."
                                            : "Finding your address",
            kLeftSide, 96, kWideText, kDim, 0.33f);
        float top = 124;
        const auto row = [&](std::string left, std::string right, bool chosen, uint32_t rightColour) {
            page.fills.push_back({ -266, top, 532, 22, chosen ? kBar : kStripe });
            say(std::move(left), kLeftSide, top + 1, 250, chosen ? kInk : kWhite);
            say(std::move(right), 0, top + 1, 254, chosen ? kInk : rightColour, 0.375f, Side::Right);
            top += 24;
        };
        row("Enter a friend's code", "", g_focus == kAdd, kDim);
        row("Your name", g_name, g_focus == kNameRow, kDim);
        row("Get a new code", "", g_focus == kNew, kDim);
        top += 6;
        say("Friends", kLeftSide, top, kWideText, kDim);
        top += 22;
        constexpr int kSeen = 4;
        const int count = int(friends.size()), at = g_focus - kFirstFriend, first = std::clamp(at - kSeen + 1, 0, std::max(0, count - kSeen));
        if (!count) say("Nobody yet. Players in your home show up by themselves.", kLeftSide, top, kWideText, kDim, 0.33f);
        for (int i = first; i < std::min(count, first + kSeen); i++)
        {
            const Standing how = How(friends[i]);
            row(friends[i].name.empty() ? "New friend" : friends[i].name, how.brief, i == at, how.gold ? kGold : kDim);
        }
        if (g_said.empty() && at >= 0 && at < count)
        {
            Standing how = How(friends[at]);
            if (const size_t glyph = how.first.find('@'); glyph != std::string::npos) how.first.replace(glyph, 1, "\x01");
            say(how.first, kLeftSide, 326, kWideText, kGold, 0.33f);
            say(how.second, kLeftSide, 343, kWideText, kGold, 0.33f);
        }
        say(g_said, kLeftSide, 340, kWideText, kGold, 0.33f);
        button("Back", "@PLATFORM_BACK_BUTTON", 262);
        if (at < 0 || (at < count && friends[at].here)) button(at < 0 ? "Select" : "Play", "@PLATFORM_NAVBAR_BUTTON_FOCUSED_SELECTBUTTON", 192);
        if (at >= 0) button("Remove", "\x03", at < count && friends[at].here ? 122 : 192);
    }
    else
    {
        const bool code = g_view == View::Code;
        say(code ? "ENTER FRIEND CODE" : "YOUR NAME", -266, 22, 532, kWhite, 0.5f, Side::Middle, Font::Title);
        if (!code) say(g_typed + "_", -266, 66, 532, kGold, 0.6f, Side::Middle);
        const size_t slots = Longer() ? kCode : kShortCode;
        for (size_t i = 0; code && i < slots; i++)
        {
            const float x = (slots == kCode ? -254.0f : -206.0f) + float(i) * 23.5f + float(i / (slots / 4)) * 12;
            page.fills.push_back({ x, 62, 21.5f, 30, i == g_typed.size() ? 0xFFC04050 : kKey });
            if (i < g_typed.size()) say(std::string(1, g_typed[i]), x, 67, 21.5f, kGold, 0.5f, Side::Middle);
        }
        constexpr float kStep = 54, kHigh = 46, kFirst = -kStep * kAcross / 2;
        for (int i = 0; i < kLetters; i++)
        {
            const float x = kFirst + float(i % kAcross) * kStep, y = 112 + float(i / kAcross) * kHigh;
            const bool chosen = i == g_key;
            page.fills.push_back({ x + 2, y, kStep - 4, kHigh - 4, chosen ? kBar : kKey });
            say(std::string(1, kKeys[i]), x + 2, y + 11, kStep - 4, chosen ? kInk : kWhite, 0.45f, Side::Middle);
        }
        say(g_said, -266, 312, 532, kGold, 0.375f, Side::Middle);
        button("Back", "@PLATFORM_BACK_BUTTON", 262);
        button("Done", "\x0e", 192);
        button("Delete", "\x03", 122);
        button("Type", "@PLATFORM_NAVBAR_BUTTON_FOCUSED_SELECTBUTTON", 44);
    }
    native_panel::Show(std::move(page));
}

void friend_code_page::Open()
{
    std::lock_guard lock(g_lock);
    if (g_open || !native_panel::Ready() || direct::Reachable() == direct::Reach::Off || !screen::Claim(screen::Which::Codes)) return;
    if (g_name.empty()) g_name = online::Inputs().name ? *online::Inputs().name : online::Inputs().profileName;
    g_open = true;
    g_view = View::List;
    g_focus = direct::Friends().empty() ? int(kAdd) : int(kFirstFriend);
    g_sure = false;
    Say("");
}

bool friend_code_page::Input(uint16_t buttons, bool friends, bool row)
{
    static const bool gun = (direct::Rules(ray_gun::On(), unlock::Enabled()), true);
    (void)gun;
    LookForInvites();
    Together();
    const bool taken = Take(buttons, friends, row);
    ShowNative();
    // A run without a window, for a test, keeps the page's pictures all the same.
    static const bool unseen = env::Text("MW2_DUMP_FRAMES") && env::Text("MW2_WINDOW") && !env::Flag("MW2_WINDOW");
    static screen::Image kept;
    if (unseen && g_open && !native_panel::Ready()) Picture(1080, kept);
    return taken;
}

bool friend_code_page::Picture(uint32_t windowHeight, screen::Image& image)
{
    if (!screen::Drawn() || !g_open.load(std::memory_order_relaxed) || native_panel::Ready()) return false;
    std::lock_guard lock(g_lock);
    if (!g_open) return false;
    const auto friends = direct::Friends();
    if (std::string now = Now(friends); now != g_seen) { g_seen = std::move(now); g_version++; }
    constexpr float kWide = 620, kTall = 470;
    const uint32_t height = std::max<uint32_t>(300, windowHeight * 70 / 100) & ~1u;
    if (image.version == g_version && image.height == height) return true;
    using screen::Font;
    screen::Sheet sheet(image, height, kWide, kTall, g_version);
    const auto row = [&](float top, bool chosen) {
        if (!chosen) return screen::kDim;
        sheet.Fill(2, top, kWide - 2, top + 32, screen::kBar);
        sheet.Fill(2, top, 8, top + 32, screen::kAmber);
        return screen::kWhite;
    };
    if (g_view == View::List)
    {
        sheet.Frame("Play with friends");
        const std::string code = direct::MyCode();
        const direct::Reach reach = direct::Reachable();
        sheet.Text(Font::Small, 28, 64, screen::kDim, "Your code. Give it only to people you trust: it holds your internet address");
        sheet.Text(Font::Heading, 28, 82, screen::kAmber, !code.empty() ? code : reach == direct::Reach::Home ? "No code yet, still trying" : "One moment...");
        if (reach == direct::Reach::Open || reach == direct::Reach::Maybe)
            sheet.Text(Font::Small, 28, 122, screen::kDim,
                       reach == direct::Reach::Open ? "Ready. Only one of you has to type the other's code" : "Your router is strict: both of you type each other's code");
        else if (code.empty() && reach == direct::Reach::Home)
            sheet.Text(Font::Small, 28, 122, screen::kDim, "Your internet address was not found. You can still type a friend's code");
        float top = 148;
        sheet.Text(Font::Entry, 28, top + 1, row(top, g_focus == kAdd), "Type a friend's code");
        top += 34;
        const screen::Colour named = row(top, g_focus == kNameRow);
        sheet.Text(Font::Entry, 28, top + 1, named, "Your name");
        sheet.Text(Font::Entry, 330, top + 1, named, g_name);
        top += 34;
        sheet.Text(Font::Entry, 28, top + 1, row(top, g_focus == kNew), "Make a new code");
        top += 42;
        sheet.Fill(28, top - 5, kWide - 28, top - 4, screen::kEdge);
        constexpr int kSeen = 4;
        const int count = int(friends.size()), at = g_focus - kFirstFriend;
        const int first = std::clamp(at - kSeen + 1, 0, std::max(0, count - kSeen));
        if (!count) sheet.Text(Font::Small, 28, top + 6, screen::kDim, "Nobody added yet. Players in your home show up by themselves");
        for (int i = first; i < std::min(count, first + kSeen); i++, top += 34)
        {
            const screen::Colour colour = row(top, i == at);
            sheet.Text(Font::Entry, 28, top + 1, colour, friends[i].name.empty() ? "New friend" : friends[i].name);
            sheet.Text(Font::Entry, 330, top + 1, friends[i].here ? screen::kAmber : colour,
                       How(friends[i]).brief);
        }
        sheet.Text(Font::Small, 28, 398, screen::kAmber, g_said);
        sheet.Buttons(434, { { "A", g_focus >= kFirstFriend ? "Remove" : "Choose" }, { "B", "Back" } });
    }
    else
    {
        const bool code = g_view == View::Code;
        sheet.Frame(code ? "Type your friend's code" : "Your name");
        std::string shown;
        const size_t slots = !code ? kName : Longer() ? kCode : kShortCode;
        for (size_t i = 0; i < slots; i++)
        {
            if (code && i && i % (slots / 4) == 0) shown += '-';
            shown += i < g_typed.size() ? g_typed[i] : code ? '_' : ' ';
        }
        if (!code) shown = g_typed + "_";
        sheet.Text(Font::Heading, 28, 76, screen::kAmber, shown);
        constexpr float kKey = 62, kHigh = 52, kLeftOf = 31, kTop = 142;
        for (int i = 0; i < kLetters; i++)
        {
            const float x = kLeftOf + float(i % kAcross) * kKey, y = kTop + float(i / kAcross) * kHigh;
            const bool chosen = i == g_key;
            sheet.Fill(x, y, x + kKey - 6, y + kHigh - 6, chosen ? screen::kAmber : screen::kBar);
            const std::string letter(1, kKeys[i]);
            sheet.Text(Font::Entry, x + (kKey - 6 - sheet.Width(Font::Entry, letter)) / 2, y + 8, chosen ? screen::kBack : screen::kWhite, letter);
        }
        sheet.Text(Font::Small, 28, 374, screen::kAmber, g_said);
        sheet.Buttons(434, { { "A", "Type" }, { "X", "Delete" }, { "Start", "Done" }, { "B", "Back" } });
    }
    screen::Dump("codes", image);
    return true;
}
