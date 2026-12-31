// The page of friend codes (friend_code_page.h).
#include "friend_code_page.h"
#include "env.h"
#include "log.h"
#include "native_panel.h"
#include "online/direct.h"
#include "online/service.h"
#include "toast.h"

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
        case direct::Added::NotACode: return Say(g_typed.size() < kShortCode ? "A code has 16 letters and digits" : "That is not a code. Check it letter by letter");
        case direct::Added::Own:      return Say("That is your own code. Type your friend's");
        case direct::Added::Already:  Say("Already added. Their address was updated"); break;
        case direct::Added::Yes:      Say("Added. They show up here when they are playing"); break;
        }
        g_view = View::List;
    }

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
        if (!(pressed & kA)) return;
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
            return Say(g_focus == kNew ? "Everyone who has your code now must get the new one. A again to do it" : "A again to remove them");
        }
        g_sure = false;
        if (g_focus == kNew) { direct::NewCode(); Say("You have a new code"); }
        else { direct::Remove(size_t(g_focus - kFirstFriend)); Say("Removed"); }
    }

    // What changes by itself: the code, once the router has answered, and who is here.
    std::string Now(const std::vector<direct::Known>& friends)
    {
        std::string now = direct::MyCode() + char('0' + int(direct::Reachable()));
        for (const auto& one : friends) now += one.name + (one.here ? '+' : one.release ? 'v' : '-');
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

static bool Take(uint16_t buttons, bool friends)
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
        const bool native = native_panel::Ready();
        if (friends && !g_was && !native) Tell();
        g_was = friends;
        if (g_swallow) { g_swallow = buttons != 0; return true; }
        if (!friends || !(pressed & (native ? kY : kX)) || !screen::Claim(screen::Which::Codes)) return false;
        if (g_name.empty()) g_name = online::Inputs().name ? *online::Inputs().name : online::Inputs().profileName;
        g_open = true;
        g_view = View::List;
        g_focus = 0;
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
        say("ADD FRIEND", -266, 22, 532, kWhite, 0.5f, Side::Middle, Font::Title);
        const std::string code = direct::MyCode();
        const direct::Reach reach = direct::Reachable();
        say("Your friend code", kLeftSide, 50, kWideText, kDim);
        say(!code.empty() ? code : reach == direct::Reach::Home ? "Still trying..." : "One moment...", kLeftSide, 72, kWideText, kGold, 0.55f);
        say(reach == direct::Reach::Open    ? "Give it to a friend, or enter theirs. One of you is enough."
            : reach == direct::Reach::Maybe ? "Your router is strict: give yours to your friend and enter theirs too."
            : reach == direct::Reach::Home  ? "Your internet address was not found yet. You can still enter a friend's code."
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
        constexpr int kSeen = 5;
        const int count = int(friends.size()), at = g_focus - kFirstFriend, first = std::clamp(at - kSeen + 1, 0, std::max(0, count - kSeen));
        if (!count) say("Nobody yet. Players in your home show up by themselves.", kLeftSide, top, kWideText, kDim, 0.33f);
        for (int i = first; i < std::min(count, first + kSeen); i++)
            row(friends[i].name.empty() ? "New friend" : friends[i].name, friends[i].here ? "Online" : friends[i].release ? (friends[i].release > 0 ? "Newer version, update yours" : "Older version, needs an update") : friends[i].name.empty() ? "Waiting for them" : "Away",
                i == at, friends[i].here || friends[i].release ? kGold : kDim);
        say(g_said, kLeftSide, 340, kWideText, kGold, 0.33f);
        button("Back", "@PLATFORM_BACK_BUTTON", 262);
        button(g_focus >= kFirstFriend ? "Remove" : "Select", "@PLATFORM_NAVBAR_BUTTON_FOCUSED_SELECTBUTTON", 192);
    }
    else
    {
        const bool code = g_view == View::Code;
        say(code ? "ENTER FRIEND CODE" : "YOUR NAME", -266, 22, 532, kWhite, 0.5f, Side::Middle, Font::Title);
        if (!code) say(g_typed + "_", -266, 66, 532, kGold, 0.6f, Side::Middle);
        const size_t slots = g_typed.size() > kShortCode ? kCode : kShortCode;   // the longer code, once more is typed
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

bool friend_code_page::Input(uint16_t buttons, bool friends)
{
    LookForInvites();
    const bool taken = Take(buttons, friends);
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
                       friends[i].here ? "Online" : friends[i].release ? (friends[i].release > 0 ? "Newer version, update yours" : "Older version, needs an update") : friends[i].name.empty() ? "Waiting for them" : "Away");
        }
        sheet.Text(Font::Small, 28, 398, screen::kAmber, g_said);
        sheet.Buttons(434, { { "A", g_focus >= kFirstFriend ? "Remove" : "Choose" }, { "B", "Back" } });
    }
    else
    {
        const bool code = g_view == View::Code;
        sheet.Frame(code ? "Type your friend's code" : "Your name");
        std::string shown;
        const size_t slots = !code ? kName : g_typed.size() > kShortCode ? kCode : kShortCode;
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
