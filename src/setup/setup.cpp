// The setup, a program of its own beside the game's eboot.bin: finds the player's own disc image, converts and compiles the game's code on this PS5,
// and hands over to the game. It runs once; the game starts it when game_code.so is missing or belongs to another version. Stopped half way, it goes on
// where it was. From Project 8 for PS5. GPL-3.0-or-later.
#include "compiler_files.h"
#include "linker.h"
extern "C" {
#include "fast_heap.h"
}
#include "disc.h"
#include "loading.h"
#include "screen.h"
#include "hd_make.h"
#include "hd_net.h"

#include <string>
std::string Convert(const std::string&, const std::string&); std::string WriteShared(const std::string&, const std::string&);
#include <fcntl.h>
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <netinet/in.h>
#include <pthread.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
extern "C" {
int sceKernelUsleep(unsigned);
int sceSystemServiceHideSplashScreen(void);
int sceSystemServicePowerTick(void);
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int scePadInit(void);
int scePadOpen(int, int, int, const void*);
int scePadReadState(int, void*);
int sceKernelSendNotificationRequest(int, void*, size_t, int);
int sceSystemServiceLoadExec(const char*, const char* const*);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAvailableDirectMemorySize(int64_t, int64_t, size_t, int64_t*, size_t*);
__attribute__((visibility("hidden"))) void* __dso_handle = nullptr;
}
static char g_log[1 << 18]; static std::atomic<size_t> g_size{0}; static std::mutex g_lock; static std::atomic<size_t> g_most{0}; static std::atomic<bool> g_over{false}; static int g_file = -1;
static const auto g_start = std::chrono::steady_clock::now();
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count(); }
static void Say(const char* f, ...) {
  char line[1200]; int n = snprintf(line, 32, "%7.2f  ", Now()); va_list a; va_start(a, f); n += vsnprintf(line + n, sizeof line - 2 - n, f, a); va_end(a);
  if (n > int(sizeof line) - 2) n = sizeof line - 2; line[n++] = '\n';
  std::lock_guard l(g_lock); if (g_file >= 0) (void)!write(g_file, line, size_t(n)); if (g_size + n < sizeof g_log) { memcpy(g_log + g_size, line, n); g_size += n; }
}
static void Tell(const char* text) {
  static struct { int head[11]; char icon_from_uri; char message[3075]; } r; static_assert(sizeof r == 3120);
  snprintf(r.message, 1024, "%s", text); sceKernelSendNotificationRequest(0, &r, sizeof r, 0);
}
static size_t Mapped() { int64_t at = 0; size_t big = 0; const size_t all = sceKernelGetDirectMemorySize(); return sceKernelAvailableDirectMemorySize(0, int64_t(all), 0x10000, &at, &big) ? 0 : all - big; }
static void* Watch(void*) { while (!g_over) { const size_t m = Mapped(); if (m > g_most) g_most = m; sceKernelUsleep(100000); } return nullptr; }
static bool Send(int c, const void* d, size_t n) { for (auto p = static_cast<const char*>(d); n;) { const ssize_t w = send(c, p, n, 0); if (w <= 0) return false; p += w; n -= size_t(w); } return true; }
static std::mutex g_picture; static std::vector<uint32_t> g_shown;
// What the screen says. The worker changes it, the picture's thread shows it.
struct Status { std::string title, line, note; double from = 0, to = 0, since = 0, takes = 1; bool bar = true, stopped = false; };
static std::mutex g_status_lock; static Status g_status; static std::atomic<double> g_exact{-1}; static std::atomic<bool> g_from_zero{false};
static void Show(const Status& s) { std::lock_guard l(g_status_lock); g_status = s; g_status.since = Now(); g_exact = -1; }
static std::string Left(double seconds) { return seconds > 90 ? "About " + std::to_string(int(seconds / 60 + .5)) + " minutes left." : seconds > 45 ? "About a minute left." : "Less than a minute left."; }
static std::atomic<double> g_left{0};                                                   // seconds after this step
static void* Picture(void*) {
  double shown = 0;
  for (;;) {
    const double t = Now(); Status s; { std::lock_guard l(g_status_lock); s = g_status; }
    // A step without its own count moves by the clock: evenly for the time it usually takes, slower and slower after that, never past its end.
    const double k = (t - s.since) / s.takes, part = g_exact >= 0 ? double(g_exact) : k < .9 ? k : 1 - .1 * std::exp(-(k - .9) * 10 * .5), want = s.from + (s.to - s.from) * part;
    if (g_from_zero.exchange(false)) shown = 0; shown = s.bar ? std::max(shown, want) : 0; std::string note = s.note; if (note.empty()) note = "This only happens once. " + Left(g_left + s.takes * std::max(0., 1 - part));
    const LoadingText text{s.title.c_str(), s.line.c_str(), note.c_str(), s.bar ? float(shown) : -1.f, s.stopped};
    const uint32_t* p = loading_draw(t, &text); screen_show(p); if (!g_shown.empty()) { std::lock_guard l(g_picture); memcpy(g_shown.data(), p, g_shown.size() * 4); }
    const double rest = 1 / 30. - (Now() - t); if (rest > 0) sceKernelUsleep(unsigned(rest * 1e6));
  }
}
static void* Serve(void* at) {
  const int port = int(intptr_t(at)), s = socket(AF_INET, SOCK_STREAM, 0), one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(uint16_t(port)); if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(s, 4)) { Say("port %d is not available", port); return nullptr; }
  for (;;) {
    const int c = accept(s, nullptr, nullptr); if (c < 0) { sceKernelUsleep(200000); continue; }
    if (port == 9977) Send(c, g_log, g_size);
    else { std::lock_guard l(g_picture); Send(c, g_shown.data(), g_shown.size() * 4); }
    close(c);
  }
}
static const std::string kBuild = "/app0/build", kGen = kBuild + "/gen", kPieces = kBuild + "/pieces", kKit = "/app0/kit";
[[noreturn]] static void Stop(const std::string& title, const std::string& line, const std::string& note) {
  g_over = true; Say("STOPPED: %s | %s", title.c_str(), line.c_str()); Show({title, line, note, 0, 0, 0, 1, false, true}); for (;;) sceKernelUsleep(1000000);
}
static const char* const kAgain = "Close the app and open it again to go on from here.";
static char* Slurp(const std::string& path, size_t* size) {
  FILE* f = fopen(path.c_str(), "rb"); if (!f) return nullptr; fseek(f, 0, SEEK_END); *size = size_t(ftell(f)); fseek(f, 0, SEEK_SET);
  char* d = static_cast<char*>(malloc(*size + 1)); const bool ok = d && fread(d, 1, *size, f) == *size; fclose(f); if (!ok) { free(d); return nullptr; } d[*size] = 0; return d;
}
static std::string Read(const std::string& path) { size_t n = 0; char* d = Slurp(path, &n); std::string s = d ? std::string(d, n) : ""; free(d); return s; }
static bool Put(const std::string& path, const char* d, size_t n) {   // the file is there whole or not at all
  const std::string part = path + ".part"; FILE* f = fopen(part.c_str(), "wb"); if (!f) return false; const bool ok = fwrite(d, 1, n, f) == n; return fclose(f) == 0 && ok && !rename(part.c_str(), path.c_str());
}
static void GaveUp(const char* why) { Stop("The game could not be built", why, kAgain); }
// The folder that stands for the disc; waits for a disc if there is none.
static std::string Disc(const std::string& want) {
  const std::string d = "/app0/disc", listed = Read(d + "/image.txt"), image = listed.substr(0, listed.find('\n'));   // image: "" when the disc's files are in the folder themselves
  if (access((d + "/default.xex").c_str(), F_OK) == 0 && (image.empty() || disc::Look(image, want) == disc::Found::kGood)) {
    Show({"Checking your disc", "Looking at the game's files", "", 0, .01, 0, 1}); if (disc::Sha256(d + "/default.xex") == want) return d; Say("%s: another version of the game", d.c_str());
  }
  mkdir("/data/mw3", 0777);
  for (;;) {
    bool wrong = false; std::vector<std::string> places{"/app0", "/app0/disc", "/data/mw3", "/data/homebrew", "/data"}; for (int i = 0; i < 8; i++) { places.push_back("/mnt/usb" + std::to_string(i)); places.push_back("/mnt/usb" + std::to_string(i) + "/mw3"); }
    for (const auto& p : places) { std::error_code e; for (auto it = std::filesystem::directory_iterator(p, e); !e && it != std::filesystem::directory_iterator(); it.increment(e)) {
      std::string x = it->path().extension().string(); for (char& c : x) c = char(tolower(c)); if (x != ".iso") continue; const std::string iso = it->path().string(); const auto f = disc::Look(iso, want); Say("%s: %d", iso.c_str(), int(f)); wrong |= f == disc::Found::kWrongGame; if (f != disc::Found::kGood) continue;
      Show({"Found your disc", "Reading what is on it", "", 0, .01, 0, 1}); const std::string bad = disc::Use(iso, d); if (!bad.empty()) Stop("Your disc could not be used", bad, kAgain); Say("using %s", iso.c_str()); return "/app0/disc"; } }
    Show({"Your disc is needed", wrong ? "That is not the version of the game this app needs (Xbox 360, USA and Europe)." : "Put your Modern Warfare 3 .iso in  /data/mw3  or on a USB drive.", "Setup starts by itself as soon as it finds it.", 0, 0, 0, 1, false, true}); sceKernelUsleep(3000000);
  }
}
enum { kThreads = 12 };
static size_t g_all = 1; static std::atomic<size_t> g_got{0}; static double g_compile_from = 0; static size_t g_whole = 0, g_kept = 0; static double g_part = 0;  // g_part: done before this start
static std::vector<const char*> g_args; static std::vector<std::pair<size_t, std::string>> g_pieces; static std::atomic<size_t> g_next{0}, g_done{0}; static std::atomic<bool> g_bad{false};
static void* Compile(void* index) {
  fast_heap_enter(int(intptr_t(index)));
  for (size_t i; !g_bad && (i = g_next++) < g_pieces.size();) {
    const char* name = g_pieces[i].second.c_str(); char path[300], why[900]; char* o = nullptr; size_t n = 0; snprintf(path, sizeof path, "/gen/%s", name);
    if (!compiler_run(g_args.data(), int(g_args.size()), path, &o, &n, why, sizeof why)) { Say("%s: %s", name, why); g_bad = true; break; }
    snprintf(path, sizeof path, "%s/%s.o", kPieces.c_str(), name); if (!Put(path, o, n)) { Say("cannot write %s", path); g_bad = true; }
    compiler_free(o); fast_heap_tidy(); const size_t d = ++g_done + g_kept, got = g_got += g_pieces[i].first; const double part = double(got) / g_all, took = Now() - g_compile_from;
    { std::lock_guard l(g_status_lock); g_status.line = std::to_string(d) + " of " + std::to_string(g_whole) + " parts done"; if (took > 8) { g_status.takes = took / std::max(part - g_part, .01); g_status.since = Now() - part * g_status.takes; } } g_exact = part; if (d % 20 == 0) Say("%zu of %zu pieces, memory %.2f GB", d, g_whole, Mapped() / 1073741824.0);
  }
  fast_heap_leave(); return nullptr;
}
static void LinkSays(const char* t) { Say("linker: %s", t); }
// ---- the HD textures, when the game's settings asked for them
static const char* const kAsked = "/app0/make_hd.txt"; static std::atomic<bool> g_enough{false};
static void* Pad(void*) {       // Circle held for a second: the player would rather play
  int user = 0; sceUserServiceInitialize(nullptr); if (sceUserServiceGetInitialUser(&user) || scePadInit() < 0) { Say("no controller"); return nullptr; } const int pad = scePadOpen(user, 0, 0, nullptr); if (pad < 0) { Say("no controller: 0x%08x", pad); return nullptr; }
  for (int held = 0;; sceKernelUsleep(50000)) { alignas(16) uint32_t d[256] = {}; { const int no = scePadReadState(pad, d); static int last = 1; if (no != last) { last = no; Say("controller: 0x%08x, connected %d", no, int(reinterpret_cast<uint8_t*>(d)[76])); } held = !no && (d[0] & 0x2000) ? held + 1 : 0; if (held == 20) { Say("Circle held"); g_enough = true; } } }
}
static std::string Chip(VkInstance& in, VkPhysicalDevice& p, VkDevice& d, VkQueue& q, uint32_t& family) {
  VkApplicationInfo a{VK_STRUCTURE_TYPE_APPLICATION_INFO}; a.apiVersion = VK_API_VERSION_1_2; VkInstanceCreateInfo i{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; i.pApplicationInfo = &a; if (!hd_maker::LoadFirst()) return "driver"; if (const int no = vkCreateInstance(&i, nullptr, &in)) return "instance " + std::to_string(no); if (!hd_maker::Load(in)) return "driver functions";
  uint32_t n = 1; if (vkEnumeratePhysicalDevices(in, &n, &p) < 0 || !n) return "no chip"; VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}; VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}; f11.pNext = &f12;
  VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2}; f.pNext = &f11; vkGetPhysicalDeviceFeatures2(p, &f); if (!f12.shaderFloat16 || !f11.storageBuffer16BitAccess) return "no 16 bit numbers";
  VkQueueFamilyProperties qf[8]; n = 8; vkGetPhysicalDeviceQueueFamilyProperties(p, &n, qf); family = 0; while (family < n && !(qf[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) family++; if (family == n) return "no queue";
  f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}; f12.shaderFloat16 = 1; f11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}; f11.pNext = &f12; f11.storageBuffer16BitAccess = 1; const float one = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &one;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; di.pNext = &f11; di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi; if (const int no = vkCreateDevice(p, &di, nullptr, &d)) return "device " + std::to_string(no); vkGetDeviceQueue(d, family, 0, &q); return "";
}
static void MakeHd(const std::string& from) {
  const std::string asked = Read(kAsked), folder = asked.substr(0, asked.find('\n')); if (folder.empty()) return; mkdir("/data/mw3", 0777);
  // The request stays until all is made or the player stops: after a power cut or a closed app, the next start goes on. Not for ever: three starts that made nothing, and the game starts instead.
  const size_t line = asked.find('\n'); const int tries = line == std::string::npos ? 0 : atoi(asked.c_str() + line + 1); struct Once { ~Once() { remove(kAsked); } } once; if (tries >= 3) { Say("HD TEXTURES: given up after %d starts", tries); return; }
  const auto mark = [&](int n) { const std::string t = folder + "\n" + std::to_string(n) + "\n"; Put(kAsked, t.data(), t.size()); }; mark(tries + 1);
  loading_show(kMaps); Show({"Making HD textures", "Getting ready", "Hold Circle to stop and play. It goes on from here next time.", 0, 0, 0, 1}); g_from_zero = true; pthread_t t; pthread_create(&t, nullptr, Pad, nullptr);
  const auto sorry = [](const std::string& why) { Say("HD TEXTURES: %s", why.c_str()); Show({"HD textures are not finished", why, "What was made is kept. The game starts in a moment.", 0, 0, 0, 1, false, true}); sceKernelUsleep(9000000); };
  VkInstance in = VK_NULL_HANDLE; VkPhysicalDevice p; VkDevice d; VkQueue q; uint32_t family; if (const std::string why = Chip(in, p, d, q, family); !why.empty()) { sorry("The graphics chip can't be used (" + why + ")."); return; }
  const std::string w = Read(kKit + "/hd_net.raw"); std::string why; auto net = w.empty() ? nullptr : hd_maker::Net::Make(p, d, q, family, std::vector<uint8_t>(w.begin(), w.end()), why); if (!net) { sorry("The graphics chip can't be used (" + (w.empty() ? "hd_net.raw is missing" : why) + ")."); return; }
  
  net->blocksAtOnce = 7; if (access("/app0/hd_times.txt", F_OK) == 0) { std::vector<float> x(288 * 288 * 4); for (size_t i = 0; i < x.size(); i++) x[i] = float(i * 2654435761u >> 24 & 255) / 255; for (int i = 0; i < 2; i++) Say("TIMES %s", net->Times(x.data(), 288, 288).c_str()); net->seconds = 0; } Say("HD textures into %s", folder.c_str()); const double t0 = Now(); double first = -1, told = 0;
  hd_maker::Disc disc{[&](const std::string& n) -> uint64_t { std::string f; uint64_t at, size; return disc::Where(from, n, f, at, size) ? size : 0; },
    [&](const std::string& n, uint64_t at, uint64_t bytes, std::vector<uint8_t>& to) {
      static std::string name, file; static uint64_t start, size; static FILE* f = nullptr; if (n != name) { if (f) fclose(f); f = nullptr; name.clear(); if (!disc::Where(from, n, file, start, size) || !(f = fopen(file.c_str(), "rb"))) return false; name = n; }
      to.resize(bytes); return at + bytes <= size && !fseeko(f, off_t(start + at), SEEK_SET) && fread(to.data(), 1, bytes, f) == bytes; }};
  const std::string end = hd_maker::Make(disc, folder, *net, 8, [&](const hd_maker::Progress& g) {
    static uint32_t had = ~0u; if (had == ~0u) had = g.made; else if (had != ~1u && g.made > had) { had = ~1u; mark(0); }
    const double now = Now(); if (now - told < .5) return !g_enough; told = now; if (first < 0 && g.part > 0) first = g.part; static double said = 0; if (now - said > 30) { said = now; sceSystemServicePowerTick(); Say("HD %.1f%% %s, %u made, %.2f GB, chip busy %.0f%%, memory %.2f GB", g.part * 100, g.where, g.made, double(g.bytes) / 1e9, net->seconds / (now - t0) * 100, Mapped() / 1073741824.0); const auto& z = hd_maker::spent; Say("   %u tiles; waits for the chip %.1f, copies %.1f, sends %.1f, nothing to send %.1f, of %.1f; packing %.1f", z.tiles, z.chip, z.copy, z.start, z.idle, now - t0, z.pack); }
    const double took = now - t0, left = first >= 0 && took > 60 && g.part > first ? took / (g.part - first) * (1 - g.part) : -1; const int m = int(left / 60 + .5); char size[48]; snprintf(size, sizeof size, "%u textures made, %.1f GB", g.made, double(g.bytes) / 1e9);
    { std::lock_guard l(g_status_lock); g_status.line = std::string(size) + (strcmp(g.where, "every map") ? std::string(". Now: ") + g.where : ". Now: what every map shares");
      g_status.note = (left < 0 ? std::string("Working out the time. ") : m >= 90 ? "About " + std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min left. " : Left(left) + " ") + "Hold Circle to stop and play; it goes on from here next time."; g_status.from = 0; g_status.to = 1; }
    g_exact = g.part; return !g_enough; });
  Say("HD TEXTURES: '%s' after %.0f s", end.c_str(), Now() - t0); if (!end.empty() && end != "stopped") { sorry(end); return; }
  Show({end.empty() ? "HD textures are ready" : "Stopped", end.empty() ? "Turn them on in PS5 Settings, Graphics, Textures." : "What was made is kept, and can be used already.", "The game starts in a moment.", 0, 0, 0, 1, false}); sceKernelUsleep(5000000);
}
[[noreturn]] static void Start() { const int no = sceSystemServiceLoadExec("/app0/eboot.bin", nullptr); Say("the game was not started: 0x%08x", no); Stop("The game is ready", "Close the app and open it again to play.", "This only happens once."); }
static void* Build(void*) {
  try {
    const double t0 = Now(); const std::string key = Read(kKit + "/version.txt"), want = Read(kKit + "/disc.sha256").substr(0, 64); if (key.empty() || want.size() != 64) Stop("Setup is incomplete", "A file of the app is missing.", "Install the app again.");
    const std::string from = Disc(want); loading_disc(from);
    if (access("/app0/game_code.so", F_OK) == 0 && Read("/app0/game_code.key") == key) { Say("the game is built already"); MakeHd(from); Start(); }   // only the disc had moved, or the HD textures are asked for
    std::error_code e; if (Read(kBuild + "/version.txt") != key) { std::filesystem::remove_all(kBuild, e); mkdir(kBuild.c_str(), 0777); if (!Put(kBuild + "/version.txt", key.data(), key.size())) Stop("The game could not be built", "The PS5 can't write to the app's folder.", kAgain); }
    for (const auto& d : {kGen, kPieces}) mkdir(d.c_str(), 0777);
    constexpr double base = 0, rest = 1; std::string why;
    if (access((kGen + "/done").c_str(), F_OK) != 0) {
      g_left = 155; loading_show(kFilm); Show({"Converting the game", "Turning the Xbox 360 program into PS5 code", "", base + .01, base + rest * .30, 0, 30});
      for (const char* f : {"default.xex", "MW3.toml"}) { size_t z = 0; char* d = Slurp((f[0] == 'd' ? from : kKit) + "/" + f, &z); if (!d || !Put(kBuild + "/" + f, d, z)) why = "The PS5 can't write to the app's folder."; free(d); }
      if (why.empty()) why = Convert(kBuild, kKit + "/ppc_context.h"); if (why.empty()) why = WriteShared(kGen, kKit + "/shared_head.h"); if (!why.empty()) Stop("The game could not be converted", why, kAgain); if (!Put(kGen + "/done", "1", 1)) Stop("The game could not be converted", "The PS5 can't write to the app's folder.", kAgain);
      Say("CONVERTED in %.1f s, most memory %.2f GB", Now() - t0, g_most / 1073741824.0);
    } else Say("the converted code is there already");
    const double t1 = Now(); g_left = 2; loading_show(kMaps); Show({"Building the game", "Getting ready", "", base + rest * .30, base + rest * .99, 0, 152});
    size_t n = 0; char* a = Slurp(kKit + "/args.txt", &n); char* pack = a ? Slurp(kKit + "/headers.pack", &n) : nullptr; if (!pack) Stop("Setup is incomplete", "A file of the app is missing.", "Install the app again.");
    for (char *save, *l = strtok_r(a, "\n", &save); l; l = strtok_r(nullptr, "\n", &save)) g_args.push_back(l);
    for (size_t i = 0; i < n;) { char* x = strchr(pack + i, '\n'); *x = 0; char* sp = strrchr(pack + i, ' '); *sp = 0; const size_t size = strtoul(sp + 1, nullptr, 10); compiler_hold(pack + i, x + 1, size); i = size_t(x + 1 - pack) + size + 1; }
    std::vector<std::string> names; size_t kept = 0;
    for (const auto& f : std::filesystem::directory_iterator(kGen)) {
      const std::string name = f.path().filename().string(); const bool cpp = name.ends_with(".cpp"); if (!cpp && !name.ends_with(".h")) continue;
      size_t size = 0; char* d = Slurp(f.path().string(), &size); if (!d) Stop("The game could not be built", "The converted code can't be read.", kAgain);
      compiler_hold(("/gen/" + name).c_str(), d, size); if (!cpp) continue; names.push_back(name); if (access((kPieces + "/" + name + ".o").c_str(), F_OK) == 0) { kept++; g_got += size; } else g_pieces.push_back({size, name}); g_all += size;
    }
    g_whole = names.size(); g_kept = kept; g_all -= 1; std::sort(names.begin(), names.end()); std::sort(g_pieces.rbegin(), g_pieces.rend()); g_part = double(g_got) / std::max<size_t>(g_all, 1); g_exact = g_part; compiler_begin(g_args.data(), int(g_args.size()), GaveUp); Say("%zu pieces, %zu of them kept", g_whole, kept);
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, size_t{16} << 20); pthread_t id[kThreads]; g_compile_from = Now();
    for (int i = 0; i < kThreads; i++) if (pthread_create(&id[i], &at, Compile, reinterpret_cast<void*>(intptr_t(i)))) Stop("The game could not be built", "The PS5 gave no thread.", kAgain);
    for (auto t : id) pthread_join(t, nullptr);
    if (g_bad) Stop("The game could not be built", "A part failed. There may be too little free space.", kAgain);
    Say("COMPILED %zu pieces in %.1f s, most memory %.2f GB, %zu MB given back", size_t(g_done), Now() - t1, g_most / 1073741824.0, fast_heap_release() >> 20);
    g_left = 0; Show({"Almost there", "Putting the game together", "", base + rest * .99, 1, 0, 2}); const std::string made = kBuild + "/game_code.so";
    std::vector<std::string> l{"-m", "elf_x86_64", "-shared", "-s", "-z", "max-page-size=0x4000", "-z", "now", "--hash-style=both", "--no-gc-sections", "--threads=8", "-T", kKit + "/game.ld", "-soname", "game_code.so", "--version-script=" + kKit + "/game.map", "-o", made, kKit + "/game_glue.o"};
    for (auto& p : names) l.push_back(kPieces + "/" + p + ".o");
    std::vector<const char*> lp; for (auto& s : l) lp.push_back(s.c_str());
    if (!linker_run(lp.data(), int(lp.size()), LinkSays)) { std::filesystem::remove_all(kPieces, e); Stop("The game could not be put together", "There may be too little free space.", kAgain); }
    Say("HASH %s", disc::Sha256(made).c_str());
    if (rename(made.c_str(), "/app0/game_code.so") || !Put("/app0/game_code.key", key.data(), key.size())) Stop("The game could not be saved", "The PS5 can't write to the app's folder.", kAgain);
    if (access("/app0/keep_build.txt", F_OK) != 0) std::filesystem::remove_all(kBuild, e);
    std::filesystem::remove_all("/app0/setup_root", e); g_exact = 1; Say("FINISHED in %.0f s", Now() - t0); sceKernelUsleep(1200000);
    MakeHd(from); Start();
  } catch (const std::exception& x) { Stop("The setup stopped", x.what(), kAgain); } catch (...) { Stop("The setup stopped", "Unknown problem.", kAgain); }
}
int main(int, char**) {
  g_file = open("/app0/setup.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666); const char* step = ""; const int no = screen_open(&step); if (no < 0) { Say("no picture: %s 0x%08x", step, no); Tell("Setup: no picture. See setup.txt in the app's folder."); }
  pthread_t p; const bool test = access("/app0/test.txt", F_OK) == 0; if (test) { g_shown.resize(size_t(SCREEN_WIDTH) * SCREEN_HEIGHT); for (int port : {9977, 9978}) pthread_create(&p, nullptr, Serve, reinterpret_cast<void*>(intptr_t(port))); }
  pthread_create(&p, nullptr, Watch, nullptr); mkdir("/app0/setup_root", 0777); setenv("HOME", "/app0/setup_root", 1); Say("setup started");
  if (no >= 0 && loading_begin(kKit.c_str())) { Show({"Getting ready", "", "", 0, .01, 0, 2}); pthread_create(&p, nullptr, Picture, nullptr); } else Say("no picture");
  pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, size_t{64} << 20); if (const int rc = pthread_create(&p, &a, Build, nullptr)) Say("no thread: %d", rc); for (;;) sceKernelUsleep(1000000);
}
