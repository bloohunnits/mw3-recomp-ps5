#pragma once
// Where two friends meet when neither knows the other's address: the public address book of BitTorrent (its DHT, BEP 5), which has
// no owner, no account and no server of ours. Both keep their own address there under a number made from the secret of the code they
// share, and look under it for the other's. Nobody without the code can make that number or tell what it is for, and an address
// found is only knocked at: who is let in is still decided by the proof in direct.cpp. Nothing else of BitTorrent is in here, and
// this copy answers nobody's questions (BEP 43, read only).
//
// No sockets in here: the packets go out by `send`, from the port the friends come to, as the book writes down the address a
// packet came from. That is what a router shows the outside.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>
#if defined(_WIN32)
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace online
{
    class Finder
    {
    public:
        using Clock = std::chrono::steady_clock;
        using Hash = std::array<uint8_t, 20>;
        std::function<void(const void*, size_t, const sockaddr_in&)> send;
        std::function<void(const Hash&, const sockaddr_in&)> found;
        std::function<bool(const sockaddr_in&)> usable;   // false: not an address of the internet

        Finder() { for (uint8_t& b : self_) b = uint8_t(random_()); }

        void Seed(const sockaddr_in& at) { if (seeds_.size() < 64) seeds_.push_back(at); }
        // What is looked for, and how often. One that is new is looked for at once.
        void Want(const std::vector<Hash>& all, Clock::duration every)
        {
            every_ = every;
            std::erase_if(searches_, [&](const Search& s) { return std::find(all.begin(), all.end(), s.target) == all.end(); });
            for (const Hash& one : all)
                if (std::none_of(searches_.begin(), searches_.end(), [&](const Search& s) { return s.target == one; })) { searches_.emplace_back(); searches_.back().target = one; }
        }
        void Again() { for (Search& s : searches_) if (!s.running) s.last = {}; }
        void Tick(Clock::time_point now)
        {
            std::erase_if(asked_, [&](const auto& one) { return now - one.second.when > std::chrono::seconds(5); });
            for (Search& s : searches_)
            {
                if (!s.running)
                {
                    if (s.last.time_since_epoch().count() && now - s.last < (s.reached ? every_ : std::min<Clock::duration>(every_, std::chrono::seconds(8)))) continue;
                    s.running = true;
                    s.last = now;
                    s.near.clear();
                    for (const auto& [id, at] : good_) Learn(s, id, at, true);
                    for (const sockaddr_in& at : seeds_) Learn(s, {}, at, false);
                }
                int waiting = 0, best = 0;
                bool all = true;
                for (Node& n : s.near)
                {
                    if (n.state == Node::Asked && now - n.when > std::chrono::milliseconds(1500)) n.state = Node::Lost;
                    waiting += n.state == Node::Asked;
                }
                for (Node& n : s.near)
                {
                    if (n.state == Node::Lost) continue;
                    if (n.known && ++best > 8) break;   // the eight nearest that live keep what belongs here
                    if (n.state == Node::Answered) continue;
                    all = false;
                    if (n.state == Node::New && waiting < 4) { Ask(s, n, now); waiting++; }
                }
                if (!all) continue;
                s.running = false;
                s.reached = best > 0;
                int told = 0;
                for (const Node& n : s.near)
                    if (n.state == Node::Answered && !n.token.empty() && told++ < 8) Tell(s, n);
            }
        }
        // Whether the packet was one of these.
        bool Heard(const uint8_t* bytes, size_t size, const sockaddr_in& from)
        {
            if (size < 8 || bytes[0] != 'd') return false;
            const std::string_view all(reinterpret_cast<const char*>(bytes), size), tid = Words(Get(all, "t")), r = Get(all, "r");
            if (tid.size() != 4) return true;
            uint32_t key;
            std::memcpy(&key, tid.data(), 4);
            const auto it = asked_.find(key);
            if (it == asked_.end() || it->second.at.sin_addr.s_addr != from.sin_addr.s_addr || it->second.at.sin_port != from.sin_port) return true;
            const Hash target = it->second.target;
            asked_.erase(it);
            for (Search& s : searches_)
            {
                if (s.target != target) continue;
                const auto n = std::find_if(s.near.begin(), s.near.end(), [&](const Node& one) { return Same(one.at, from); });
                if (n == s.near.end()) return true;
                const std::string_view id = Words(Get(r, "id"));
                if (id.size() != 20) { n->state = Node::Lost; return true; }
                std::memcpy(n->id.data(), id.data(), 20);
                n->known = true;
                n->state = Node::Answered;
                n->token = Words(Get(r, "token")).substr(0, 64);
                Keep(n->id, from);
                const std::string_view nodes = Words(Get(r, "nodes")), values = Get(r, "values");
                for (size_t at = 0; at + 26 <= nodes.size() && at < 26 * 16; at += 26)
                {
                    Hash other;
                    std::memcpy(other.data(), nodes.data() + at, 20);
                    Learn(s, other, Address(nodes.data() + at + 20), true);
                }
                std::sort(s.near.begin(), s.near.end(), [&](const Node& a, const Node& b) { return Nearer(s.target, a, b); });
                if (s.near.size() > 100) s.near.resize(100);
                if (values.size() > 2 && values[0] == 'l')
                    for (size_t at = 1, count = 0; at < values.size() && values[at] != 'e' && count < 50; count++)
                    {
                        const size_t end = Skip(values, at, 0);
                        if (!end) break;
                        if (const std::string_view one = Words(values.substr(at, end - at)); one.size() == 6)
                            if (const sockaddr_in where = Address(one.data()); where.sin_port && usable(where)) found(target, where);
                        at = end;
                    }
                return true;
            }
            return true;
        }
        size_t Known() const { return good_.size(); }
        std::vector<sockaddr_in> Good() const { std::vector<sockaddr_in> out; for (const auto& [id, at] : good_) out.push_back(at); return out; }

    private:
        struct Node
        {
            Hash id{};
            sockaddr_in at{};
            bool known = false;       // its number is known
            enum { New, Asked, Answered, Lost } state = New;
            Clock::time_point when{};
            std::string token;
        };
        struct Search { Hash target{}; bool running = false, reached = false; Clock::time_point last{}; std::vector<Node> near; };
        struct Question { Hash target; sockaddr_in at; Clock::time_point when; };

        static bool Same(const sockaddr_in& a, const sockaddr_in& b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }
        static sockaddr_in Address(const char* six)
        {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            std::memcpy(&a.sin_addr.s_addr, six, 4);
            std::memcpy(&a.sin_port, six + 4, 2);
            return a;
        }
        static bool Nearer(const Hash& to, const Node& a, const Node& b)
        {
            if (a.known != b.known) return b.known < a.known;
            for (int i = 0; i < 20; i++)
                if (const uint8_t x = a.id[i] ^ to[i], y = b.id[i] ^ to[i]; x != y) return x < y;
            return false;
        }
        void Learn(Search& s, const Hash& id, const sockaddr_in& at, bool known)
        {
            if (!at.sin_port || !usable(at)) return;
            for (const Node& n : s.near) if (Same(n.at, at)) return;
            Node n;
            n.id = id; n.at = at; n.known = known;
            s.near.push_back(std::move(n));
            if (known) std::sort(s.near.begin(), s.near.end(), [&](const Node& a, const Node& b) { return Nearer(s.target, a, b); });
        }
        void Keep(const Hash& id, const sockaddr_in& at)
        {
            for (auto& [have, where] : good_) if (have == id) { where = at; return; }
            if (good_.size() >= 32) good_.erase(good_.begin());
            good_.emplace_back(id, at);
        }
        static std::string Raw(const Hash& h) { return "20:" + std::string(reinterpret_cast<const char*>(h.data()), 20); }
        std::string Number(uint32_t& key) { key = uint32_t(random_()); return "1:t4:" + std::string(reinterpret_cast<const char*>(&key), 4) + "1:y1:qe"; }
        void Ask(Search& s, Node& n, Clock::time_point now)
        {
            uint32_t key;
            const std::string text = "d1:ad2:id" + Raw(self_) + "9:info_hash" + Raw(s.target) + "e1:q9:get_peers2:roi1e" + Number(key);
            n.state = Node::Asked;
            n.when = now;
            asked_[key] = { s.target, n.at, now };
            send(text.data(), text.size(), n.at);
        }
        void Tell(const Search& s, const Node& n)
        {
            uint32_t key;
            const std::string text = "d1:ad2:id" + Raw(self_) + "12:implied_porti1e9:info_hash" + Raw(s.target) + "4:porti1e5:token" + std::to_string(n.token.size()) + ":" + n.token +
                                     "e1:q13:announce_peer2:roi1e" + Number(key);
            send(text.data(), text.size(), n.at);
        }

        // The end of the value at `at`, or 0 when it is none.
        static size_t Skip(std::string_view b, size_t at, int depth)
        {
            if (at >= b.size() || depth > 8) return 0;
            if (b[at] == 'i') { const size_t e = b.find('e', at); return e == b.npos ? 0 : e + 1; }
            if (b[at] == 'l' || b[at] == 'd')
            {
                for (at++; at < b.size() && b[at] != 'e';) if (!(at = Skip(b, at, depth + 1))) return 0;
                return at < b.size() ? at + 1 : 0;
            }
            size_t n = 0, i = at;
            for (; i < b.size() && b[i] >= '0' && b[i] <= '9' && i - at < 6; i++) n = n * 10 + size_t(b[i] - '0');
            return i > at && i < b.size() && b[i] == ':' && i + 1 + n <= b.size() ? i + 1 + n : 0;
        }
        static std::string_view Words(std::string_view value)
        {
            const size_t colon = value.find(':');
            return value.empty() || value[0] < '0' || value[0] > '9' || colon == value.npos ? std::string_view() : value.substr(colon + 1);
        }
        static std::string_view Get(std::string_view dict, std::string_view key)
        {
            if (dict.empty() || dict[0] != 'd') return {};
            for (size_t at = 1; at < dict.size() && dict[at] != 'e';)
            {
                const size_t k = Skip(dict, at, 0), v = k ? Skip(dict, k, 0) : 0;
                if (!v) return {};
                if (Words(dict.substr(at, k - at)) == key) return dict.substr(k, v - k);
                at = v;
            }
            return {};
        }

        std::random_device random_;
        Hash self_{};
        Clock::duration every_ = std::chrono::seconds(20);
        std::vector<Search> searches_;
        std::vector<sockaddr_in> seeds_;
        std::vector<std::pair<Hash, sockaddr_in>> good_;
        std::map<uint32_t, Question> asked_;
    };
}
