#include "hd_pack.h"

#include "../env.h"
#include "../install/install.h"
#include "../log.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace
{
    struct Step { uint64_t key, last; };
    static_assert(sizeof(gpu::hd::Picture) == 40 && sizeof(Step) == 16, "the file's records");

    std::vector<gpu::hd::Picture> g_pictures;   // both sorted by key, and settled by Open
    std::vector<Step> g_steps;
    int g_file = -1;
    std::atomic<bool> g_shown{ false };
    gpu::hd::Made g_made = gpu::hd::Made::None;
    int g_percent = 0;
    constexpr double kAll = 8800;      // about how many the maker makes

#ifndef _WIN32
    bool ReadAt(void* into, size_t bytes, uint64_t from)
    {
        uint8_t* at = static_cast<uint8_t*>(into);
        while (bytes)
        {
            const ssize_t got = pread(g_file, at, std::min<size_t>(bytes, 1u << 20), off_t(from));
            if (got <= 0) return false;
            at += got; from += uint64_t(got); bytes -= size_t(got);
        }
        return true;
    }

    // Whether a picture's size is what its blocks take.
    bool Fits(const gpu::hd::Picture& p, uint64_t length)
    {
        uint64_t bytes = 0;
        for (uint32_t l = 0; l < p.levels && l < 16; l++)
            bytes += uint64_t((std::max(p.width >> l, 1u) + 3) / 4) * ((std::max(p.height >> l, 1u) + 3) / 4) *
                     (p.format == 18 || p.format == 59 ? 8 : 16);
        return p.levels && p.levels < 16 && p.width <= 8192 && p.height <= 8192 && bytes == p.bytes && p.offset + p.bytes <= length;
    }

    // What the app made (src/hd_maker/hd_make.cpp, Kind): the list names only what is on the drive, so that one cut short is read as far as it goes.
    bool OpenMade()
    {
        const char* folder = env::Text("MW2_HD_MADE");
        if (!folder) return false;
        const int list = open((std::string(folder) + "/hd_made.idx").c_str(), O_RDONLY);
        if (list < 0) return false;
        std::vector<gpu::hd::Picture> all(size_t(std::max<off_t>(lseek(list, 0, SEEK_END), 0)) / sizeof(gpu::hd::Picture));
        g_file = list;
        const bool read = all.size() > 1 && ReadAt(all.data(), all.size() * sizeof all[0], 0) && all[0].key == 0x314558494448334Dull && all[0].spare == 5;
        close(list);
        g_file = read ? open((std::string(folder) + "/hd_made.bin").c_str(), O_RDONLY) : -1;
        if (g_file < 0) return false;
        const uint64_t length = uint64_t(lseek(g_file, 0, SEEK_END));
        bool whole = false;
        for (size_t i = 1; i < all.size(); i++)
        {
            if (all[i].spare == 0) { if (!Fits(all[i], length)) break; g_pictures.push_back(all[i]); }
            else if (all[i].spare == 1) g_steps.push_back({ all[i].key, all[i].offset });
            else if (all[i].spare == 4) whole = true;
        }
        std::sort(g_pictures.begin(), g_pictures.end(), [](const auto& a, const auto& b) { return a.key < b.key; });
        std::sort(g_steps.begin(), g_steps.end(), [](const Step& a, const Step& b) { return a.key < b.key; });
        if (g_pictures.empty()) { close(g_file); g_file = -1; g_steps.clear(); return false; }
        g_percent = whole ? 100 : std::min(99, int(double(g_pictures.size()) * 100 / kAll));
        g_made = whole ? gpu::hd::Made::Whole : gpu::hd::Made::Part;
        g_shown = env::Flag("MW2_HD_TEXTURES");
        LOGI("HD textures: %zu pictures, %zu steps made on this console, %s, %s", g_pictures.size(), g_steps.size(), whole ? "all" : "not all yet", g_shown ? "shown" : "off");
        return true;
    }

    bool Open()
    {
        const char* named = env::Text("MW2_HD_PACK");
        const std::string path = named ? named : (install::GameFolder() / "hd.pack").string();
        g_file = open(path.c_str(), O_RDONLY);
        if (g_file < 0) return OpenMade();
        struct { char tag[8]; uint32_t pictures, steps; } head{};
        const off_t length = lseek(g_file, 0, SEEK_END);
        bool ok = ReadAt(&head, sizeof head, 0) && !std::memcmp(head.tag, "MW3HDPK1", 8) && head.pictures < 1u << 20 && head.steps < 1u << 22;
        if (ok)
        {
            g_pictures.resize(head.pictures);
            g_steps.resize(head.steps);
            ok = ReadAt(g_pictures.data(), g_pictures.size() * sizeof g_pictures[0], sizeof head) &&
                 ReadAt(g_steps.data(), g_steps.size() * sizeof g_steps[0], sizeof head + g_pictures.size() * sizeof g_pictures[0]);
        }
        // A file cut short, or a picture its size does not fit, is not used at all.
        for (size_t i = 0; ok && i < g_pictures.size(); i++)
        {
            const gpu::hd::Picture& p = g_pictures[i];
            ok = Fits(p, uint64_t(length)) && (!i || g_pictures[i - 1].key < p.key);
        }
        if (!ok)
        {
            LOGW("HD textures: %s is not whole; the title's own are shown", path.c_str());
            close(g_file);
            g_file = -1;
            g_pictures.clear();
            g_steps.clear();
            return OpenMade();
        }
        g_shown = env::Flag("MW2_HD_TEXTURES");
        g_made = gpu::hd::Made::Whole;
        g_percent = 100;
        LOGI("HD textures: %zu pictures, %zu steps in %s, %s", g_pictures.size(), g_steps.size(), path.c_str(), g_shown ? "shown" : "off");
        return true;
    }
#else
    bool ReadAt(void*, size_t, uint64_t) { return false; }
    bool Open() { return false; }
#endif
}

bool gpu::hd::Have()
{
    static const bool have = Open();
    return have;
}

gpu::hd::Made gpu::hd::State() { Have(); return g_made; }
int gpu::hd::Percent() { Have(); return g_percent; }

bool gpu::hd::Shown() { return g_shown.load(std::memory_order_relaxed); }
void gpu::hd::Show(bool on) { if (Have()) g_shown = on; }

const gpu::hd::Picture* gpu::hd::Find(uint64_t key)
{
    if (!key || !Have()) return nullptr;
    const auto step = std::lower_bound(g_steps.begin(), g_steps.end(), key, [](const Step& s, uint64_t k) { return s.key < k; });
    if (step != g_steps.end() && step->key == key) key = step->last;
    const auto at = std::lower_bound(g_pictures.begin(), g_pictures.end(), key, [](const Picture& p, uint64_t k) { return p.key < k; });
    return at != g_pictures.end() && at->key == key ? &*at : nullptr;
}

bool gpu::hd::Read(const Picture& picture, uint8_t* into) { return ReadAt(into, picture.bytes, picture.offset); }
