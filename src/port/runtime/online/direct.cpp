// The transport of direct.h: UDP between friends, and between players of one home network as lan.cpp has it.
//
// A player is known by the account number (service.h, Inputs), not by an address: an address changes with the router, and a
// friend who moves is followed. Packets, all numbers big-endian:
//   head     "M3F" + kind, the sender's account (8)
//   Hello    release (4), which secret (4), sender's number for this run (8), the number last heard from the other (8), name (32), proof (16)
//   Data     counter (8), the packet, proof (12)
//   Home     the packet; for the home network, to everyone on it
//
// A Hello is proved with the friendship's key (the code's secret, stretched, lobby_code.h). When it holds this run's own number
// it was made now and not kept from an earlier day, and the two numbers give the key of the session, with which every Data
// packet is proved. A counter seen before, or far behind, is a packet sent again by somebody else and is dropped. Data is taken
// from whatever address it comes from once proved, and answers go there, so both routers may change their minds.
//
// To be reached from outside, the port is opened by the router itself when it can (UPnP, NAT-PMP), as every console does. When it
// cannot, a public address service (STUN) says what the address looks like from outside; two friends who both have each other
// in their list then open the way by both sending (each Hello goes out every second). For that both must know the other's
// address, and the one whose code was typed does not: they meet in a public address book (finder.h), which also follows a
// friend whose address changed.
#include "direct.h"
#include "dns_query.h"
#include "finder.h"
#include "../env.h"
#include "../kernel/kernel.h"
#include "../log.h"
#include "lobby_code.h"
#include "transport.h"
#include "udp.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <thread>

#ifndef _WIN32
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/tcp.h>
#include <sys/time.h>
#endif

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    using online::lobby::Key;
    using online::lobby::Proof;
    namespace direct = online::direct;

    constexpr uint8_t kHello = 1, kData = 2, kHome = 3;
    constexpr size_t kHead = 12, kNameSize = 32, kHelloSize = kHead + 4 + 4 + 8 + 8 + kNameSize + 16, kDataProof = 12;
    constexpr size_t kLargest = 2048;
    constexpr auto kGone = 20s;          // a friend unheard for this long is away
    constexpr uint64_t kIds = 0xFFFFFFFFFFFFull, kSecrets = (1ull << 43) - 1, kOldSecrets = (1ull << 44) - 1;   // what a new one is, and what one may be
    std::atomic<int> g_paused{ 0 }, g_hurry{ 0 };   // the bits 8 and 16 of the same byte; Hellos to say at once, as something changed
    std::atomic<uint32_t> g_options{ 0 };            // the two bytes before it, and the one before those
    std::atomic<int> g_rules{ 0 };       // 1: known, 2: the Ray Gun, 4: everything unlocked; the last byte of a Hello's name
    constexpr char kLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    constexpr size_t kMostFriends = 64, kMostWaiting = 4096;

    void Put(uint8_t* at, uint64_t value, int bytes) { for (int i = bytes; i--; value >>= 8) at[i] = uint8_t(value); }
    uint64_t Take(const uint8_t* at, int bytes) { uint64_t v = 0; for (int i = 0; i < bytes; i++) v = v << 8 | at[i]; return v; }
    uint64_t Random() { std::random_device r; return uint64_t(r()) << 32 | r(); }

    std::string Text(const sockaddr_in& a)
    {
        char text[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &a.sin_addr, text, sizeof text);
        return std::string(text) + ":" + std::to_string(ntohs(a.sin_port));
    }
    sockaddr_in Address(uint32_t host, uint16_t port)
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(host);
        a.sin_port = htons(port);
        return a;
    }
    bool ReadAddress(const std::string& text, sockaddr_in& out)
    {
        const size_t colon = text.find(':');
        if (colon == std::string::npos) return false;
        out = Address(0, uint16_t(std::atoi(text.c_str() + colon + 1)));
        return inet_pton(AF_INET, text.substr(0, colon).c_str(), &out.sin_addr) == 1 && out.sin_port;
    }
    bool SameAddress(const sockaddr_in& a, const sockaddr_in& b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }
    // Not reachable from the internet: home networks, a provider's shared address (100.64/10), the machine itself.
    bool Private(uint32_t a)
    {
        return a >> 24 == 10 || a >> 24 == 127 || a >> 24 == 0 || a >> 20 == 0xAC1 || a >> 16 == 0xC0A8 || a >> 16 == 0xA9FE || a >> 22 == (0x64400000u >> 22);
    }

    // --- the code, five bits a letter. Short, for the port nearly everyone has: address (32), secret (43), and a letter that shows any one
    // letter mistyped and any two neighbours swapped. Long, for another port or a secret from before there was a short one: address (32),
    // port (16), secret (44), check (8).
    constexpr uint16_t kUsualPort = 3075, kPorts[] = { 3275, 3175, 3076, 3075 };   // those the router is asked for (UPnP), and a second copy's

    uint8_t Check(uint32_t host, uint16_t port, uint64_t secret)
    {
        uint8_t all[14];
        Put(all, host, 4); Put(all + 4, port, 2); Put(all + 6, secret, 8);
        return online::lobby::Prove(Key{}, { { all, sizeof all } })[0];
    }
    // The letters as a polynomial over GF(32), at its generator; from 1, so that a code of nothing is none.
    uint8_t Sum(const std::vector<uint8_t>& letters, size_t count)
    {
        uint8_t sum = 1;
        for (size_t i = 0; i < count; i++) { sum = uint8_t(sum << 1 ^ (sum & 16 ? 0x25 : 0)); sum ^= letters[i]; }
        return uint8_t(sum << 1 ^ (sum & 16 ? 0x25 : 0));
    }
    std::string Write(uint32_t host, uint16_t port, uint64_t secret)
    {
        std::vector<uint8_t> letters;
        uint32_t waiting = 0;
        int bits = 0;
        const auto add = [&](uint64_t v, int count) { while (count--) { waiting = waiting << 1 | (v >> count & 1); if (++bits % 5 == 0) letters.push_back(waiting & 31); } };
        const bool brief = !(secret & ~kSecrets);   // another port is not said: kPorts are knocked at, and the finder knows any other
        add(host, 32);
        if (brief) { add(secret, 43); letters.push_back(Sum(letters, 15)); }
        else { add(port, 16); add(secret, 44); add(Check(host, port, secret), 8); }
        std::string code;
        for (size_t i = 0; i < letters.size(); i++) { if (i && i % (letters.size() / 4) == 0) code += '-'; code += kLetters[letters[i]]; }
        return code;
    }
    bool Read(std::string_view typed, uint32_t& host, uint16_t& port, uint64_t& secret)
    {
        std::vector<uint8_t> letters;
        for (char c : typed)
        {
            if (c == ' ' || c == '-') continue;
            if (c >= 'a' && c <= 'z') c = char(c - 32);
            if (c == 'O') c = '0';
            if (c == 'I' || c == 'L') c = '1';
            const char* at = c ? std::strchr(kLetters, c) : nullptr;
            if (!at || letters.size() >= 20) return false;
            letters.push_back(uint8_t(at - kLetters));
        }
        size_t n = 0;
        const auto take = [&](int count) { uint64_t v = 0; for (; count--; n++) v = v << 1 | (letters[n / 5] >> (4 - n % 5) & 1); return v; };
        if (letters.size() == 16)
        {
            host = uint32_t(take(32)); port = kUsualPort; secret = take(43);
            return letters[15] == Sum(letters, 15) && host;
        }
        if (letters.size() != 20) return false;
        host = uint32_t(take(32)); port = uint16_t(take(16)); secret = take(44);
        return take(8) == Check(host, port, secret) && host && port;
    }

    // --- who is known

    struct Link
    {
        uint64_t secret = 0;
        bool typed = false;             // the player typed their code; else the secret is the player's own
        uint64_t id = 0;
        std::string name;
        std::vector<sockaddr_in> at;    // where to knock: last heard first
        Key key{};
        uint32_t tag = 0;               // which secret, for a Hello's reader
        std::vector<sockaddr_in> met;   // where the finder saw somebody with this secret, in this run
        Clock::time_point since = Clock::now();

        // this run
        uint64_t theirs = 0;            // the number they gave for their run, proved fresh
        uint64_t heardNumber = 0;       // the last one heard, fresh or not: said back to them
        Key session{};
        bool up = false;
        uint32_t options = 0;           // direct.h's, 0 for a version that does not say
        int paused = 0;
        int unlocked = 0, gun = 0;      // direct.h's, 0 for a version that does not say
        int release = 0;                // 1: they have a later version of this program, -1: an earlier one; not let in, as the title would not say why it fails
        sockaddr_in now{};
        Clock::time_point heard{}, said{}, answered{};
        uint64_t sent = 0, newest = 0, window = 0;

        void Keyed()
        {
            char text[32];
            std::snprintf(text, sizeof text, "friend %011llx", static_cast<unsigned long long>(secret));
            key = online::lobby::KeyOf(text);
            tag = uint32_t(Take(online::lobby::Prove(key, { { "tag", 3 } }).data(), 4));
        }
        online::Finder::Hash Meeting() const
        {
            const Proof p = online::lobby::Prove(key, { { "meet", 4 } });
            online::Finder::Hash h;
            std::copy_n(p.begin(), h.size(), h.begin());
            return h;
        }
        void At(const sockaddr_in& a)
        {
            at.erase(std::remove_if(at.begin(), at.end(), [&](const sockaddr_in& b) { return SameAddress(a, b); }), at.end());
            at.insert(at.begin(), a);
            if (at.size() > 4) at.resize(4);
        }
    };

    std::filesystem::path File() { return kernel::SaveRoot() / "friends.txt"; }

    // --- the router

    struct Adapter { uint32_t address, mask; };
    std::vector<Adapter> Adapters()
    {
        std::vector<Adapter> found;
#ifndef _WIN32
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0) return found;
        for (ifaddrs* a = list; a; a = a->ifa_next)
        {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & IFF_UP) || (a->ifa_flags & IFF_LOOPBACK)) continue;
            const uint32_t mask = a->ifa_netmask ? ntohl(reinterpret_cast<sockaddr_in*>(a->ifa_netmask)->sin_addr.s_addr) : 0xFFFFFF00u;
            found.push_back({ ntohl(reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr.s_addr), mask });
        }
        freeifaddrs(list);
#endif
        return found;
    }

    // Ends early when the run does.
    using Stop = const std::atomic<bool>&;
    // One question over UDP, asked three times; what `take` makes of an answer ends it.
    template <class Take_>
    bool Question(Stop stop, const sockaddr_in& to, const void* ask, size_t size, Take_ take)
    {
        const udp::Socket s = udp::OpenSocket(0, false);
        if (s == udp::kNoSocket) return false;
        bool got = false;
        for (int attempt = 0; attempt < 3 && !got && !stop; attempt++)
        {
            udp::SendDatagram(s, ask, size, to);
            for (const auto until = Clock::now() + 700ms; Clock::now() < until && !got && !stop;)
            {
                uint8_t answer[kLargest];
                sockaddr_in from{};
                const long n = udp::ReceiveDatagram(s, answer, sizeof answer, from);
                if (n > 0) got = take(answer, size_t(n), from);
                else std::this_thread::sleep_for(10ms);
            }
        }
        udp::CloseSocket(s);
        return got;
    }

    // A request to the router's own web server, on the home network only.
    std::string Http(Stop stop, const sockaddr_in& to, const std::string& request)
    {
        const udp::Socket s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s == udp::kNoSocket) return {};
        std::string answer;
        if (::connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0 &&
            ::send(s, request.data(), int(request.size()), 0) == long(request.size()))
        {
            udp::MakeNonBlocking(s);
            for (auto until = Clock::now() + 3s; Clock::now() < until && !stop && answer.size() < 256 * 1024;)
            {
                char part[4096];
                const long n = long(::recv(s, part, sizeof part, 0));
                if (n == 0) break;
                if (n > 0) answer.append(part, size_t(n));
                else std::this_thread::sleep_for(5ms);
                const size_t body = answer.find("\r\n\r\n");
                if (body != std::string::npos && (answer.find("</root>") != std::string::npos || answer.find("Envelope>", body + 40) != std::string::npos)
                    && answer.find("0\r\n\r\n", answer.size() - 5) == std::string::npos) until = std::min(until, Clock::now() + 100ms);
            }
        }
        udp::CloseSocket(s);
        return answer;
    }
    std::string Between(const std::string& text, const std::string& open, const std::string& close, size_t from = 0)
    {
        const size_t a = text.find(open, from);
        if (a == std::string::npos) return {};
        const size_t b = text.find(close, a + open.size());
        return b == std::string::npos ? std::string() : text.substr(a + open.size(), b - a - open.size());
    }

    struct Router { sockaddr_in at{}; std::string path, service; };

    bool FindRouter(Stop stop, uint32_t own, uint32_t mask, Router& out)
    {
        for (const char* kind : { "urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2" })
        {
            const std::string ask = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: ") + kind + "\r\n\r\n";
            std::string location;
            Question(stop, Address(0xEFFFFFFA, 1900), ask.data(), ask.size(), [&](const uint8_t* p, size_t n, const sockaddr_in& from) {
                std::string text(reinterpret_cast<const char*>(p), n), lower = text;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                const size_t at = lower.find("location:");
                if (at == std::string::npos) return false;
                std::string found = text.substr(at + 9, text.find("\r\n", at) - at - 9);
                found.erase(0, found.find_first_not_of(' '));
                // Only the machine that answered, and only on this network: nothing here is sent anywhere else to fetch a page.
                sockaddr_in where{};
                const std::string host = Between(found + "/", "http://", "/");
                if (!ReadAddress(host.find(':') == std::string::npos ? host + ":80" : host, where)) return false;
                if (where.sin_addr.s_addr != from.sin_addr.s_addr || ((ntohl(where.sin_addr.s_addr) ^ own) & mask)) return false;
                location = found;
                out.at = where;
                return true;
            });
            if (location.empty()) continue;
            const size_t slash = location.find('/', 7);
            const std::string page = Http(stop, out.at, "GET " + (slash == std::string::npos ? "/" : location.substr(slash)) + " HTTP/1.1\r\nHost: " + Text(out.at) + "\r\nConnection: close\r\n\r\n");
            for (const char* service : { "urn:schemas-upnp-org:service:WANIPConnection:1", "urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANPPPConnection:1" })
            {
                const size_t at = page.find(service);
                if (at == std::string::npos) continue;
                std::string path = Between(page, "<controlURL>", "</controlURL>", at);
                if (path.compare(0, 7, "http://") == 0) path = path.find('/', 7) == std::string::npos ? "/" : path.substr(path.find('/', 7));
                if (path.empty()) continue;
                out.path = path[0] == '/' ? path : "/" + path;
                out.service = service;
                return true;
            }
        }
        return false;
    }
    std::string Tell(Stop stop, const Router& router, const std::string& action, const std::string& body)
    {
        const std::string soap = "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" +
                                 action + " xmlns:u=\"" + router.service + "\">" + body + "</u:" + action + "></s:Body></s:Envelope>";
        return Http(stop, router.at, "POST " + router.path + " HTTP/1.1\r\nHost: " + Text(router.at) + "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + router.service + "#" + action +
                                         "\"\r\nContent-Length: " + std::to_string(soap.size()) + "\r\nConnection: close\r\n\r\n" + soap);
    }

    class Direct;
    std::mutex g_oneLock;
    Direct* g_one = nullptr;

    class Direct final : public online::Transport
    {
    public:
        ~Direct() override
        {
            { std::lock_guard g(g_oneLock); if (g_one == this) g_one = nullptr; }
            stop_ = true;
            if (work_.joinable()) work_.join();
            if (router_.joinable()) router_.join();
            if (own_ != udp::kNoSocket) udp::CloseSocket(own_);
            if (shared_ != udp::kNoSocket) udp::CloseSocket(shared_);
        }

        bool Open() override
        {
            if (!udp::Startup()) return false;
            id_ = online::Inputs().account & kIds;
            name_ = online::Inputs().name ? *online::Inputs().name : online::Inputs().profileName;
            number_ = Random() | 1;
            sharedPort_ = uint16_t(env::Number("MW2_LAN_PORT", 3074));
            uint32_t slot = 0;
            own_ = udp::OpenOwnSocket(sharedPort_, slot);
            if (own_ == udp::kNoSocket) { LOGE("online: friends could not open a socket above port %u", sharedPort_); return false; }
            port_ = uint16_t(sharedPort_ + 1 + slot);
            home_ = env::Number("MW2_FRIENDS_HOME", 1) != 0;
            if (home_) shared_ = udp::OpenSocket(sharedPort_, true);
            for (const Adapter& a : Adapters())
            {
                if (!address_) { address_ = a.address; mask_ = a.mask; }
                everyone_.push_back(Address(a.address | ~a.mask, sharedPort_));
            }
            for (uint32_t other = 0; other < 4; other++)   // other copies on this machine
                if (other != slot) everyone_.push_back(Address(address_ ? address_ : INADDR_LOOPBACK, uint16_t(sharedPort_ + 1 + other)));
            Load();
            StartFinder();
            LOGI("online: friends on port %u, %zu known", port_, links_.size());
            { std::lock_guard g(g_oneLock); g_one = this; }
            work_ = std::thread([this] { Work(); });
            router_ = std::thread([this] { FindAddress(); });
            return true;
        }

        const char* Name() const override { return "friends"; }
        bool FriendsOnly() const override { return true; }
        uint64_t LocalId() const override { return id_; }

        bool SendTo(uint64_t peer, const void* bytes, size_t size) override
        {
            std::lock_guard g(lock_);
            for (Link& link : links_) if (link.up && link.id == peer) return SendData(link, bytes, size);
            const auto at = homes_.find(peer);
            return at != homes_.end() && SendHome(at->second, bytes, size);
        }
        bool SendAll(const void* bytes, size_t size) override
        {
            std::lock_guard g(lock_);
            for (const auto& same : People())
                for (const size_t i : same) if (links_[i].up) { SendData(links_[i], bytes, size); break; }   // once to each
            if (home_) for (const sockaddr_in& to : everyone_) SendHome(to, bytes, size);
            return true;   // nobody being there is not a failure
        }
        long Next(void* bytes, size_t size, uint64_t& from) override
        {
            std::lock_guard g(lock_);
            Drain();
            if (waiting_.empty() || waiting_.front().due > Clock::now()) return -1;
            const Packet& one = waiting_.front();
            const size_t take = std::min(size, one.bytes.size());
            std::memcpy(bytes, one.bytes.data(), take);
            from = one.from;
            waiting_.pop_front();
            return long(take);
        }

        // --- direct.h

        uint32_t OptionsOf(uint64_t id) { std::lock_guard g(lock_); for (const Link& link : links_) if (link.up && link.id == id) return link.options; return 0; }
        int PausedToo(uint64_t id) { std::lock_guard g(lock_); for (const Link& link : links_) if (link.up && link.id == id) return link.paused; return 0; }
        direct::Reach Reachable() { std::lock_guard g(lock_); return reach_; }
        std::string MyCode() { std::lock_guard g(lock_); return outside_.sin_port ? Write(ntohl(outside_.sin_addr.s_addr), ntohs(outside_.sin_port), secret_) : std::string(); }
        direct::Added Add(std::string_view typed)
        {
            Link link;
            uint32_t host = 0;
            uint16_t port = 0;
            if (!Read(typed, host, port, link.secret)) return direct::Added::NotACode;
            link.typed = true;
            if (port == kUsualPort) for (uint16_t one : kPorts) link.At(Address(host, one));
            else link.At(Address(host, port));
            link.Keyed();   // a few milliseconds, outside the lock
            std::lock_guard g(lock_);
            if (link.secret == secret_) return direct::Added::Own;
            for (Link& have : links_)
                if (have.secret == link.secret) { for (size_t i = link.at.size(); i--;) have.At(link.at[i]); have.since = eager_ = Clock::now(); Save(); return direct::Added::Already; }
            if (links_.size() >= kMostFriends) links_.erase(links_.begin());
            links_.push_back(std::move(link));
            Save();
            eager_ = Clock::now();
            LOGI("online: a friend was added by code");
            return direct::Added::Yes;
        }
        std::vector<direct::Known> Friends()
        {
            std::lock_guard g(lock_);
            std::vector<direct::Known> out;
            for (const auto& same : People())
            {
                direct::Known one{};
                one.trying = 1 << 30;
                for (const size_t i : same)
                {
                    const Link& link = links_[i];
                    if (link.id) one.id = link.id;
                    if (!link.name.empty() && (one.name.empty() || link.up)) one.name = link.name;
                    one.here |= link.up;
                    one.gaveCode |= link.typed;
                    // From another home: one with this home's address may be this copy, seen as the router shows it.
                    one.found |= std::any_of(link.met.begin(), link.met.end(), [&](const sockaddr_in& at) { return at.sin_addr.s_addr != outside_.sin_addr.s_addr; });
                    one.trying = std::min(one.trying, int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - link.since).count()));
                    if (Clock::now() - link.heard < 15s && link.release) one.release = link.release;
                    if (Clock::now() - link.heard < 15s && (link.gun || link.unlocked)) one.gun = link.gun, one.unlocked = link.unlocked;
                }
                out.push_back(std::move(one));
            }
            return out;
        }
        void Remove(size_t index)
        {
            std::lock_guard g(lock_);
            const auto people = People();
            if (index >= people.size()) return;
            for (size_t i = people[index].size(); i--;)
            {
                const auto link = links_.begin() + long(people[index][i]);
                // One who came by the player's code still has it: kept out by number until the code is changed.
                if (!link->typed && link->id) blocked_.push_back(link->id);
                links_.erase(link);
            }
            Save();
        }
        void NewCode()
        {
            std::lock_guard g(lock_);
            links_.erase(std::remove_if(links_.begin(), links_.end(), [](const Link& l) { return !l.typed; }), links_.end());
            blocked_.clear();
            Mine(Random() & kSecrets);
            Save();
        }

    private:
        // Two who typed each other's codes know each other by both, each with its own key: one friend all the same. Which links are whose.
        std::vector<std::vector<size_t>> People() const
        {
            std::vector<std::vector<size_t>> out;
            for (size_t i = 0; i < links_.size(); i++)
            {
                const auto same = std::find_if(out.begin(), out.end(), [&](const auto& one) { return links_[i].id && links_[one[0]].id == links_[i].id; });
                if (same == out.end()) out.push_back({ i }); else same->push_back(i);
            }
            return out;
        }

        struct Packet { uint64_t from; std::vector<uint8_t> bytes; Clock::time_point due; };

        void Mine(uint64_t secret)
        {
            secret_ = secret;
            Link mine;
            mine.secret = secret;
            mine.Keyed();
            myKey_ = mine.key;
            myTag_ = mine.tag;
            mine_ = mine;
        }

        // friends.txt: "secret <hex>", "blocked <hex>", "friend <typed> <secret> <id> <address>[,address] <name to the end>"
        void Load()
        {
            uint64_t secret = 0;
            std::ifstream in(File());
            for (std::string line; std::getline(in, line);)
            {
                char addresses[96] = "", what[12] = "";
                unsigned long long a = 0, b = 0;
                int typed = 0, used = 0;
                if (std::sscanf(line.c_str(), "secret %llx", &a) == 1) secret = a & kOldSecrets;
                else if (std::sscanf(line.c_str(), "blocked %llx", &a) == 1) blocked_.push_back(a & kIds);
                else if (std::sscanf(line.c_str(), "%7s %d %llx %llx %95s %n", what, &typed, &a, &b, addresses, &used) == 5 && !std::strcmp(what, "friend") && links_.size() < kMostFriends)
                {
                    Link link;
                    link.typed = typed != 0;
                    link.secret = a & kOldSecrets;
                    link.id = b & kIds;
                    if (used) link.name = line.substr(size_t(used));
                    std::string list = addresses;
                    for (size_t at = 0; at <= list.size();)
                    {
                        const size_t comma = std::min(list.find(',', at), list.size());
                        if (sockaddr_in one; ReadAddress(list.substr(at, comma - at), one)) link.at.push_back(one);
                        at = comma + 1;
                    }
                    links_.push_back(std::move(link));
                }
            }
            // A secret from before the short code gives the long one: everyone gets a new one, and who came by the old one types it once.
            if (secret & ~kSecrets)
            {
                links_.erase(std::remove_if(links_.begin(), links_.end(), [](const Link& l) { return !l.typed; }), links_.end());
                blocked_.clear();
                secret = 0;
                LOGI("online: the friend code is a new, shorter one");
            }
            Mine(secret ? secret : Random() & kSecrets);
            for (Link& link : links_)
                if (link.typed) link.Keyed();
                else { link.secret = secret_; link.key = myKey_; link.tag = myTag_; }
            if (!secret) Save();
        }
        void Save()
        {
            const std::filesystem::path file = File(), fresh = file.string() + ".new";
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            {
                std::ofstream out(fresh, std::ios::trunc);
                out << std::hex << "secret " << secret_ << '\n';
                for (uint64_t id : blocked_) out << "blocked " << id << '\n';
                for (const Link& link : links_)
                {
                    out << "friend " << int(link.typed) << ' ' << link.secret << ' ' << link.id << ' ';
                    for (size_t i = 0; i < link.at.size(); i++) out << (i ? "," : "") << Text(link.at[i]);
                    out << (link.at.empty() ? "-" : "") << ' ' << link.name << '\n';
                }
                if (!out.flush()) { LOGW("online: friends.txt could not be written"); return; }
            }
            std::filesystem::rename(fresh, file, ec);
            if (ec) LOGW("online: friends.txt could not be replaced");
        }

        void Head(uint8_t* p, uint8_t kind) const { p[0] = 'M'; p[1] = '3'; p[2] = 'F'; p[3] = kind; Put(p + 4, id_, 8); }

        bool SendHome(const sockaddr_in& to, const void* bytes, size_t size)
        {
            if (size + kHead > kLargest) return false;
            uint8_t out[kLargest];
            Head(out, kHome);
            std::memcpy(out + kHead, bytes, size);
            return udp::SendDatagram(own_, out, kHead + size, to);
        }
        // --- the address book

        void StartFinder()
        {
            finds_ = env::Number("MW2_FRIENDS_FINDER", 1) != 0;
            if (!finds_) return;
            finder_.send = [this](const void* bytes, size_t size, const sockaddr_in& to) { udp::SendDatagram(own_, bytes, size, to); };
            // MW2_FRIENDS_SEED=address:port: the only one asked first, for a test at home
            sockaddr_in a{};
            const char* seed = env::Text("MW2_FRIENDS_SEED");
            const bool test = seed && ReadAddress(seed, a);
            finder_.usable = [test](const sockaddr_in& at) { return test || !Private(ntohl(at.sin_addr.s_addr)); };
            finder_.found = [this](const online::Finder::Hash& what, const sockaddr_in& at) { Met(what, at); };
            if (test) return finder_.Seed(a);
            std::ifstream in(Book());
            for (std::string line; std::getline(in, line);) if (ReadAddress(line, a)) finder_.Seed(a);
            for (const char* one : { "212.129.33.59:6881", "87.98.162.88:6881", "185.157.221.247:25401" }) if (ReadAddress(one, a)) finder_.Seed(a);
            nameAsked_ = uint16_t(Random());
            const auto ask = dns::Query(nameAsked_, "router.bittorrent.com");
            udp::SendDatagram(own_, ask.data(), ask.size(), Address(0x01010101, 53));
        }
        static std::filesystem::path Book() { return kernel::SaveRoot() / "finder.txt"; }
        void Met(const online::Finder::Hash& what, const sockaddr_in& at)
        {
            if (SameAddress(at, outside_)) return;   // this copy itself
            const auto add = [&](Link& link) {
                if (std::any_of(link.met.begin(), link.met.end(), [&](const sockaddr_in& b) { return SameAddress(at, b); })) return;
                if (link.met.size() >= 8) link.met.erase(link.met.begin());
                link.met.push_back(at);
                LOGI("online: the finder has an address for %s", &link == &mine_ ? "one who has this code" : "a friend");
            };
            if (mine_.Meeting() == what) return add(mine_);
            for (Link& link : links_) if (link.typed && !link.up && link.Meeting() == what) add(link);
        }
        // Often while somebody is awaited, seldom once a friend is here: a match is not to be disturbed. Under lock_.
        void Find(Clock::time_point now)
        {
            if (!finds_ || !outside_.sin_port) return;
            if (now - wanted_ > 1s)
            {
                wanted_ = now;
                bool here = false;
                std::vector<online::Finder::Hash> all{ mine_.Meeting() };
                for (const Link& link : links_) { here |= link.up; if (link.typed && !link.up) all.push_back(link.Meeting()); }
                finder_.Want(all, here ? 600s : now - eager_ < 600s ? 15s : 60s);
            }
            finder_.Tick(now);
            if (!kept_ && finder_.Known() >= 16)
            {
                kept_ = true;
                std::ofstream out(Book(), std::ios::trunc);
                for (const sockaddr_in& at : finder_.Good()) out << Text(at) << '\n';
            }
        }

        bool SendData(Link& link, const void* bytes, size_t size)
        {
            if (size + kHead + 8 + kDataProof > kLargest) return false;
            uint8_t out[kLargest];
            Head(out, kData);
            Put(out + kHead, ++link.sent, 8);
            std::memcpy(out + kHead + 8, bytes, size);
            const Proof proof = online::lobby::Prove(link.session, { { out, kHead + 8 + size } });
            std::memcpy(out + kHead + 8 + size, proof.data(), kDataProof);
            return udp::SendDatagram(own_, out, kHead + 8 + size + kDataProof, link.now);
        }
        // MW2_FRIENDS_RELEASE: so much later a version than it is, for a test.
        const uint32_t ourRelease_ = online::NetworkVersion() + uint32_t(env::Number("MW2_FRIENDS_RELEASE", 0));

        void SayHello(Link& link, const sockaddr_in& to)
        {
            uint8_t out[kHelloSize]{};
            Head(out, kHello);
            uint8_t* p = out + kHead;
            Put(p, ourRelease_, 4);
            Put(p + 4, link.tag, 4);
            Put(p + 8, number_, 8);
            Put(p + 16, link.heardNumber, 8);
            std::memcpy(p + 24, name_.data(), std::min(name_.size(), kNameSize - 6));   // an earlier version reads to the first 0
            Put(p + 24 + kNameSize - 3, g_options.load() & 0xFFFF, 2);
            p[24 + kNameSize - 5] = uint8_t(g_options.load() >> 16);      // behind the name's end
            p[24 + kNameSize - 1] = uint8_t(g_rules.load() | g_paused.load());   // the name never has this byte, and earlier versions do not read it
            const Proof proof = online::lobby::Prove(link.key, { { out, kHelloSize - 16 } });
            std::memcpy(out + kHelloSize - 16, proof.data(), 16);
            udp::SendDatagram(own_, out, sizeof out, to);
        }
        static bool Proved(const Key& key, const uint8_t* bytes, size_t size, size_t proofSize)
        {
            const Proof proof = online::lobby::Prove(key, { { bytes, size - proofSize } });
            uint8_t differ = 0;
            for (size_t i = 0; i < proofSize; i++) differ |= proof[i] ^ bytes[size - proofSize + i];
            return !differ;
        }

        void Hello(const uint8_t* bytes, const sockaddr_in& from)
        {
            const uint8_t* p = bytes + kHead;
            const uint64_t id = Take(bytes + 4, 8), number = Take(p + 8, 8), back = Take(p + 16, 8);
            const uint32_t tag = uint32_t(Take(p + 4, 4));
            if (!id || id > kIds || id == id_ || !number) return;
            Link* link = nullptr;
            // Theirs by the code that was typed; or one who has the player's own, by who they are.
            for (Link& one : links_)
                if (one.tag == tag && (one.typed ? !one.id || one.id == id : one.id == id)) { link = &one; break; }
            const bool stranger = !link;
            if (stranger && tag != myTag_) return;
            if (!Proved(stranger ? myKey_ : link->key, bytes, kHelloSize, 16)) return;
            if (stranger)
            {
                if (std::find(blocked_.begin(), blocked_.end(), id) != blocked_.end() || links_.size() >= kMostFriends) return;
                Link one;
                one.secret = secret_;
                one.key = myKey_;
                one.tag = myTag_;
                one.id = id;
                links_.push_back(std::move(one));
                link = &links_.back();
            }
            char name[kNameSize]{};
            std::memcpy(name, p + 24, kNameSize - 6);
            for (char& c : name) if (c && (c < 32 || c > 126)) c = '?';
            const bool fresh = back == number_;
            link->heardNumber = number;
            const auto theirs = uint32_t(Take(p, 4));
            const int release = theirs == ourRelease_ ? 0 : theirs > ourRelease_ ? 1 : -1;
            if (fresh && release != link->release) LOGI("online: %s has %s version", name, !release ? "the same" : release > 0 ? "a later" : "an earlier");
            if (fresh) link->release = release;
            const uint8_t said = p[24 + kNameSize - 1];
            const int ours = g_rules;
            const auto other = [&](int bit) { return !(said & 1) || !(ours & 1) || (said & bit) == (ours & bit) ? 0 : said & bit ? 1 : -1; };
            const int gun = other(2), unlocked = other(4);
            if (fresh && gun != link->gun) LOGI("online: %s has the Ray Gun %s", name, !gun ? "as it is here" : gun > 0 ? "on, and it is off here" : "off, and it is on here");
            if (fresh && unlocked != link->unlocked) LOGI("online: %s has everything unlocked %s", name, !unlocked ? "as it is here" : unlocked > 0 ? "on, and it is off here" : "off, and it is on here");
            if (fresh) link->gun = gun, link->unlocked = unlocked, link->options = uint32_t(Take(p + 24 + kNameSize - 3, 2)) | uint32_t(p[24 + kNameSize - 5]) << 16, link->paused = said >> 3 & 3;
            if (fresh && (release || gun || unlocked))
            {
                link->up = false;
                link->id = id;
                link->name = name;
                link->heard = Clock::now();
            }
            else if (fresh)
            {
                const auto now = Clock::now();
                if (!link->up || link->theirs != number)
                {
                    uint8_t both[16];
                    Put(both, id_ < id ? number_ : number, 8);
                    Put(both + 8, id_ < id ? number : number_, 8);
                    const Proof s = online::lobby::Prove(link->key, { { "session", 7 }, { both, 16 } });
                    std::copy(s.begin(), s.end(), link->session.begin());
                    if (link->theirs != number) link->newest = link->window = link->sent = 0;
                    link->theirs = number;
                    link->up = true;
                    LOGI("online: %s is here, directly", name);
                }
                const bool changed = link->id != id || link->name != name || link->at.empty() || !SameAddress(link->at[0], from);
                link->id = id;
                link->name = name;
                link->now = from;
                link->heard = now;
                link->At(from);
                if (changed) Save();
            }
            // Theirs does not know this run's number yet, or it is their first: answered at once, not at the next second.
            if (const auto now = Clock::now(); (!fresh || now - link->said > 1s) && now - link->answered > 200ms)
            {
                link->answered = link->said = now;
                SayHello(*link, from);
            }
        }

        void Data(uint8_t* bytes, size_t size, const sockaddr_in& from)
        {
            const uint64_t id = Take(bytes + 4, 8), counter = Take(bytes + kHead, 8);
            for (Link& link : links_)
            {
                if (!link.up || link.id != id) continue;
                if (!Proved(link.session, bytes, size, kDataProof)) continue;   // by the other code of the two, perhaps
                if (counter > link.newest)
                {
                    const uint64_t by = counter - link.newest;
                    link.window = by >= 64 ? 1 : link.window << by | 1;
                    link.newest = counter;
                    link.now = from;
                }
                else
                {
                    const uint64_t behind = link.newest - counter;
                    if (behind >= 64 || link.window >> behind & 1) return;
                    link.window |= 1ull << behind;
                }
                link.heard = Clock::now();
                Keep(id, bytes + kHead + 8, size - kHead - 8 - kDataProof);
                return;
            }
        }

        void Keep(uint64_t from, const uint8_t* bytes, size_t size)
        {
            // MW2_FRIENDS_LAG (ms, one way) and MW2_FRIENDS_LOSS (of 100): a worse connection than the one there is, for a test.
            static const int lag = int(env::Number("MW2_FRIENDS_LAG", 0)), loss = int(env::Number("MW2_FRIENDS_LOSS", 0));
            static std::minstd_rand dice(1);
            if (loss && int(dice() % 100) < loss) return;
            auto due = Clock::now();
            if (lag) due += std::chrono::milliseconds(lag + int(dice() % unsigned(lag / 4 + 1)));
            if (!waiting_.empty()) due = std::max(due, waiting_.back().due);
            if (waiting_.size() >= kMostWaiting) waiting_.pop_front();
            waiting_.push_back({ from, std::vector<uint8_t>(bytes, bytes + size), due });
        }

        // Everything that has arrived, sorted. Under lock_.
        void Drain()
        {
            uint8_t bytes[kLargest];
            for (udp::Socket s : { own_, shared_ })
            {
                if (s == udp::kNoSocket) continue;
                for (int most = 512; most--;)
                {
                    sockaddr_in from{};
                    const long got = udp::ReceiveDatagram(s, bytes, sizeof bytes, from);
                    if (got < 0) break;
                    const size_t size = size_t(got);
                    if (size >= 20 && Take(bytes + 4, 4) == 0x2112A442 && bytes[0] == 1 && bytes[1] == 1) { Seen(bytes, size); continue; }
                    if (finds_ && bytes[0] == 'd' && finder_.Heard(bytes, size, from)) continue;
                    if (finds_ && ntohs(from.sin_port) == 53)
                    {
                        for (uint32_t host : dns::Addresses(bytes, size, nameAsked_)) finder_.Seed(Address(ntohl(host), 6881));
                        continue;
                    }
                    if (size < kHead || bytes[0] != 'M' || bytes[1] != '3' || bytes[2] != 'F') continue;
                    if (bytes[3] == kHello && size == kHelloSize) Hello(bytes, from);
                    else if (bytes[3] == kData && size > kHead + 8 + kDataProof) Data(bytes, size, from);
                    else if (bytes[3] == kHome && home_ && size > kHead && Private(ntohl(from.sin_addr.s_addr)))
                    {
                        const uint64_t id = Take(bytes + 4, 8);
                        if (!id || id > kIds || id == id_) continue;
                        bool linked = false;
                        for (const Link& link : links_) linked |= link.up && link.id == id;
                        if (linked) continue;   // the same comes over the proved way
                        if (homes_.size() < 64 || homes_.count(id)) homes_[id] = from;
                        Keep(id, bytes + kHead, size - kHead);
                    }
                }
            }
        }

        // Says hello, also while the title is busy loading and asks for nothing.
        void Work()
        {
            const auto began = Clock::now();
            while (!stop_)
            {
                {
                    std::lock_guard g(lock_);
                    Drain();
                    const auto now = Clock::now();
                    Find(now);
                    // Whoever has this player's code and was found: knocked at, so that a strict router here lets them in.
                    if (!mine_.met.empty() && now - mine_.said >= 1s)
                    {
                        mine_.said = now;
                        for (const sockaddr_in& to : mine_.met)
                            if (std::none_of(links_.begin(), links_.end(), [&](const Link& link) { return link.up && SameAddress(link.now, to); })) SayHello(mine_, to);
                    }
                    const bool hurry = g_hurry > 0 && g_hurry-- > 0;
                    for (Link& link : links_)
                    {
                        if (link.up && now - link.heard > kGone)
                        {
                            link.up = false;
                            link.met.clear();
                            link.since = eager_ = now;
                            LOGI("online: %s is away", link.name.c_str());
                        }
                        const auto every = link.up ? 2000ms : now - began < 60s || now - link.answered < 30s ? 1000ms : 5000ms;
                        if (now - link.said < every && !(hurry && link.up)) continue;
                        link.said = now;
                        if (link.up) SayHello(link, link.now);
                        else
                        {
                            for (const sockaddr_in& to : link.at) SayHello(link, to);
                            for (const sockaddr_in& to : link.met) SayHello(link, to);
                            // Perhaps somebody who is here already, by this player's code.
                            if (!link.id) for (const Link& other : links_) if (other.up) SayHello(link, other.now);
                        }
                    }
                }
                std::this_thread::sleep_for(50ms);
            }
        }

        // The answer of an address service: XOR-MAPPED-ADDRESS.
        void Seen(const uint8_t* bytes, size_t size)
        {
            if (std::memcmp(bytes + 8, stun_, 12)) return;
            for (size_t at = 20; at + 4 <= size;)
            {
                const size_t type = Take(bytes + at, 2), length = Take(bytes + at + 2, 2);
                if (at + 4 + length > size) return;
                if (type == 0x0020 && length >= 8 && bytes[at + 5] == 1)
                {
                    const uint16_t port = uint16_t(Take(bytes + at + 6, 2) ^ 0x2112);
                    const uint32_t host = uint32_t(Take(bytes + at + 8, 4) ^ 0x2112A442);
                    if (!opened_) Outside(host, port, direct::Reach::Maybe);
                    seen_ = true;
                    return;
                }
                at += 4 + ((length + 3) & ~size_t(3));
            }
        }
        void Outside(uint32_t host, uint16_t port, direct::Reach reach)
        {
            const sockaddr_in now = Address(host, port);
            if (!SameAddress(now, outside_)) LOGI("online: friends reach this copy from outside%s", reach == direct::Reach::Open ? ", the router opened the port" : " if the router lets them");
            outside_ = now;
            reach_ = reach;
        }

        bool Upnp()
        {
            Router router;
            if (!address_ || !FindRouter(stop_, address_, mask_, router)) return false;
            const std::string answer = Tell(stop_, router, "GetExternalIPAddress", "");
            sockaddr_in outside{};
            if (!ReadAddress(Between(answer, "<NewExternalIPAddress>", "</NewExternalIPAddress>") + ":1", outside)) return false;
            char own[INET_ADDRSTRLEN];
            const sockaddr_in me = Address(address_, 0);
            inet_ntop(AF_INET, &me.sin_addr, own, sizeof own);
            for (uint16_t port : { port_, uint16_t(port_ + 100), uint16_t(port_ + 200) })
                for (const char* lease : { "3600", "0" })   // an hour at most, so that it closes by itself; some routers only take for ever
                {
                    const std::string p = std::to_string(port);
                    const std::string said = Tell(stop_, router, "AddPortMapping",
                        "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + p + "</NewExternalPort><NewProtocol>UDP</NewProtocol><NewInternalPort>" + std::to_string(port_) +
                        "</NewInternalPort><NewInternalClient>" + own + "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>MW3 friends</NewPortMappingDescription><NewLeaseDuration>" + lease + "</NewLeaseDuration>");
                    if (said.find("AddPortMappingResponse") == std::string::npos) continue;
                    return Opened(ntohl(outside.sin_addr.s_addr), port, "UPnP");
                }
            return false;
        }
        bool NatPmp()
        {
            if (!address_) return false;
            const sockaddr_in gateway = Address((address_ & mask_) + 1, 5351);
            uint32_t host = 0;
            uint16_t port = 0;
            const uint8_t ask[2] = { 0, 0 };
            if (!Question(stop_, gateway, ask, 2, [&](const uint8_t* p, size_t n, const sockaddr_in& from) {
                    return SameAddress(from, gateway) && n >= 12 && p[1] == 128 && Take(p + 2, 2) == 0 && (host = uint32_t(Take(p + 8, 4))); })) return false;
            uint8_t map[12]{ 0, 1 };
            Put(map + 4, port_, 2); Put(map + 6, port_, 2); Put(map + 8, 7200, 4);
            return Question(stop_, gateway, map, 12, [&](const uint8_t* p, size_t n, const sockaddr_in& from) {
                       return SameAddress(from, gateway) && n >= 16 && p[1] == 129 && Take(p + 2, 2) == 0 && (port = uint16_t(Take(p + 10, 2))); }) &&
                   Opened(host, port, "NAT-PMP");
        }
        // A router behind another one, or a provider's: its "outside" is not the internet's.
        bool Opened(uint32_t host, uint16_t port, const char* how)
        {
            if (Private(host)) { LOGI("online: the router opened the port (%s), but is behind another", how); return false; }
            std::lock_guard g(lock_);
            opened_ = true;
            Outside(host, port, direct::Reach::Open);
            LOGI("online: port %u is open (%s)", port, how);
            return true;
        }
        void AskOutside()
        {
            // By number first (the same two services): a home's or a console's name service may refuse the names, and the PS5
            // library's getaddrinfo refuses every name.
            static constexpr const char* kServices[] = { "74.125.250.129:19302", "162.159.207.0:3478",
#if !defined(MW3_PS5)
                                                         "stun.l.google.com:19302", "stun.cloudflare.com:3478",
#endif
            };
            for (const char* host : kServices)
            {
                const std::string where = host;
                sockaddr_in to{};
                if (!ReadAddress(where, to))
                {
                addrinfo hints{}, *found = nullptr;
                hints.ai_family = AF_INET;
                hints.ai_socktype = SOCK_DGRAM;
                if (getaddrinfo(where.substr(0, where.find(':')).c_str(), where.substr(where.find(':') + 1).c_str(), &hints, &found) != 0 || !found) continue;
                to = *reinterpret_cast<const sockaddr_in*>(found->ai_addr);
                freeaddrinfo(found);
                }
                uint8_t ask[20]{ 0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42 };
                {
                    std::lock_guard g(lock_);
                    seen_ = false;
                    Put(stun_, Random(), 8); Put(stun_ + 8, Random(), 4);
                    std::memcpy(ask + 8, stun_, 12);
                }
                for (int i = 0; i < 20 && !stop_; i++)
                {
                    if (i % 7 == 0 && !udp::SendDatagram(own_, ask, sizeof ask, to) && !i) LOGW("online: %s could not be asked (error %d)", host, errno);   // from the port the friends will come to
                    std::this_thread::sleep_for(100ms);
                    std::lock_guard g(lock_);
                    if (seen_) return;
                }
                LOGI("online: %s did not answer", host);
            }
            std::lock_guard g(lock_);
            if (!outside_.sin_port) { reach_ = direct::Reach::Home; LOGW("online: no address from outside was found; friends on this network only"); }
        }
        void FindAddress()
        {
            // MW2_FRIENDS_ADDRESS=address[:port]: said by hand, for a port opened by hand, or for a test
            if (const char* said = env::Text("MW2_FRIENDS_ADDRESS"))
            {
                std::string text = said;
                if (text.find(':') == std::string::npos) text += ":" + std::to_string(port_);
                sockaddr_in a{};
                if (ReadAddress(text, a)) { std::lock_guard g(lock_); Outside(ntohl(a.sin_addr.s_addr), ntohs(a.sin_port), direct::Reach::Open); return; }
            }
            while (!stop_)
            {
                { std::lock_guard g(lock_); opened_ = false; }
                const bool open = env::Number("MW2_FRIENDS_ROUTER", 1) != 0 && (Upnp() || NatPmp());
                if (!open) LOGI("online: the router did not open a port");
                if (!open && !stop_) AskOutside();
                // An open port is renewed every ten minutes, as some routers give no more than twenty; one that is not is kept warm.
                for (const auto until = Clock::now() + (open ? 600s : 20s); Clock::now() < until && !stop_;) std::this_thread::sleep_for(200ms);
                // With no address at all the router is asked again too: it may only have been slow, or just switched on.
                const auto known = [this] { std::lock_guard g(lock_); return outside_.sin_port != 0; };
                if (!open) while (!stop_ && known()) { AskOutside(); for (int i = 0; i < 100 && !stop_; i++) std::this_thread::sleep_for(200ms); }
            }
        }

        std::mutex lock_;
        std::atomic<bool> stop_{ false };
        std::thread work_, router_;
        udp::Socket own_ = udp::kNoSocket, shared_ = udp::kNoSocket;
        uint16_t sharedPort_ = 0, port_ = 0;
        uint32_t address_ = 0, mask_ = 0;
        bool home_ = true, opened_ = false, seen_ = false;
        uint64_t id_ = 0, number_ = 0, secret_ = 0;
        Key myKey_{};
        Link mine_;                     // the player's own code, as a friend of nobody yet
        online::Finder finder_;
        bool finds_ = false, kept_ = false;
        uint16_t nameAsked_ = 0;
        Clock::time_point eager_ = Clock::now(), wanted_{};
        uint32_t myTag_ = 0;
        std::string name_;
        std::vector<Link> links_;
        std::vector<uint64_t> blocked_;
        std::map<uint64_t, sockaddr_in> homes_;
        std::vector<sockaddr_in> everyone_;
        std::deque<Packet> waiting_;
        sockaddr_in outside_{};
        direct::Reach reach_ = direct::Reach::Looking;
        uint8_t stun_[12]{};
    };

    template <class T, class Do> T With(T none, Do what)
    {
        std::lock_guard g(g_oneLock);
        return g_one ? what(*g_one) : none;
    }
}

direct::Reach direct::Reachable() { return With(Reach::Off, [](Direct& d) { return d.Reachable(); }); }
void direct::Options(uint32_t packed) { if (g_options.exchange(packed) != packed) g_hurry = 3; }   // three, as one can be lost
void direct::Paused(bool paused, bool stopped) { const int now = (paused ? 8 : 0) | (stopped ? 16 : 0); if (g_paused.exchange(now) != now) g_hurry = 3; }
uint32_t direct::OptionsOf(uint64_t id) { return With(uint32_t(0), [&](Direct& d) { return d.OptionsOf(id); }); }
int direct::PausedToo(uint64_t id) { return With(0, [&](Direct& d) { return d.PausedToo(id); }); }
void direct::Rules(bool gun, bool unlocked) { g_rules = 1 | (gun ? 2 : 0) | (unlocked ? 4 : 0); }
bool direct::IsCode(const std::string& typed) { uint32_t host = 0; uint16_t port = 0; uint64_t secret = 0; return Read(typed, host, port, secret); }
std::string direct::MyCode() { return With(std::string(), [](Direct& d) { return d.MyCode(); }); }
direct::Added direct::Add(std::string_view typed) { return With(Added::NotACode, [&](Direct& d) { return d.Add(typed); }); }
std::vector<direct::Known> direct::Friends() { return With(std::vector<Known>(), [](Direct& d) { return d.Friends(); }); }
void direct::Remove(size_t index) { With(0, [&](Direct& d) { d.Remove(index); return 0; }); }
void direct::NewCode() { With(0, [](Direct& d) { d.NewCode(); return 0; }); }

std::string direct::SavedName()
{
    std::string name;
    std::ifstream in(kernel::SaveRoot() / "player_name.txt");
    std::getline(in, name);
    if (name.size() > 15) name.resize(15);
    return name;
}
void direct::SaveName(const std::string& name) { std::ofstream(kernel::SaveRoot() / "player_name.txt", std::ios::trunc) << name << '\n'; }

std::unique_ptr<online::Service> online::MakeFriends() { return MakePlayers(std::make_unique<Direct>()); }
