// Modern Warfare 3 on the PS5: settings from /app0/env.txt (NAME=value a line), then the port's own main.
// /app0/seconds.txt ends a test run by itself. /app0/test.txt keeps a test save apart from the player's.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/ucontext.h>
#include <ucontext.h>
#include <unistd.h>
#include <string>
#include <vector>
#include "runtime/bo2_addon.h"
#include "runtime/delay_meter.h"
#include "runtime/tv_clock.h"
#include "save_keeper.h"
extern "C" {
int sceSystemServiceLoadExec(const char*, const char* const*);
int sceKernelUsleep(unsigned);
int mw3_main(int, char**);
int mw3_connect_game(const char*);
int sceKernelSendNotificationRequest(int, void*, size_t, int);
bool ps5_log_start();
void ps5_log_drain(int);
void ps5_relative_root(const char*);
void mw3_dump_threads();
extern char __executable_start[] __attribute__((visibility("hidden")));
void delay_flip(int64_t a) { tv_clock::Flip(a); if (delay_meter::On()) delay_meter::Flip(a); }      // tv_ps5.cpp's hooks
void delay_vblank(int64_t shown) { tv_clock::Blank(shown); if (delay_meter::On()) delay_meter::Blank(shown); }
__attribute__((visibility("hidden"))) void* __dso_handle = nullptr;
}
static int g_log = -1;
static void Say(const char* s) { if (g_log >= 0) { (void)!write(g_log, s, strlen(s)); (void)!write(g_log, "\n", 1); } }
[[noreturn]] static void End(const char* why) { Say(why); ps5_log_drain(0); sceSystemServiceLoadExec("exit", nullptr); for (;;) sceKernelUsleep(100000); }
// The same program from its start, as the setup starts it: for settings that only a start reads.
extern "C" void mw3_restart() { Say("the player restarts the game"); ps5_log_drain(0); const int no = sceSystemServiceLoadExec("/app0/eboot.bin", nullptr); char l[64]; snprintf(l, sizeof l, "it was not restarted: 0x%08x", no); End(l); }
extern "C" [[noreturn]] void mw3_exit(int code) { char l[48]; snprintf(l, sizeof l, "the game ended itself, code %d", code); End(l); }
// Where a thread was when the signal came: its place, then every word of its stack that points into the program (some are stale).
// The compiler's unwinder cannot cross the console's signal frame, and the code itself cannot be read.
extern "C" void mw3_thread_place(void* context, const char* name) {
  const auto& m = static_cast<ucontext_t*>(context)->uc_mcontext; const unsigned long base = (unsigned long)__executable_start, end = base + 0x8000000;
  char l[1200]; int n = snprintf(l, sizeof l, "PLACE %s rip %lx", name ? name : "?", (unsigned long)m.mc_rip - base); const unsigned long* s = (const unsigned long*)m.mc_rsp;
  for (int i = 0, k = 0; k < 40 && n < 1150; i++) { if (i && !(((unsigned long)(s + i)) & 0x3fff)) break; /* this 16 KB page only: the next may be past the stack's top */ if (s[i] > base && s[i] < end) { n += snprintf(l + n, sizeof l - n, " %lx", s[i] - base); k++; } }
  fprintf(stderr, "%s\n", l);
}
// The same for a profile: the place, then what its stack holds of the program, without a word written. 0 where there is no more.
extern "C" void mw3_thread_sample(void* context, uint32_t* out, int depth) {
  const auto& m = static_cast<ucontext_t*>(context)->uc_mcontext; const unsigned long base = (unsigned long)__executable_start, end = base + 0x8000000;
  const unsigned long* s = (const unsigned long*)m.mc_rsp; int k = 0; out[k++] = (uint32_t)(m.mc_rip - base);
  for (int i = 0; k < depth && i < 600; i++) { if (i && !(((unsigned long)(s + i)) & 0x3fff)) break; if (s[i] > base && s[i] < end) out[k++] = (uint32_t)(s[i] - base); }
  while (k < depth) out[k++] = 0;
}
static void* Limit(void* s) {
  int at[4] = {}; if (const char* e = getenv("MW3_STACKS_AT")) sscanf(e, "%d,%d,%d,%d", at, at + 1, at + 2, at + 3);
  for (long i = 1; i <= (long)s; i++) { sceKernelUsleep(1000000); for (int a : at) if (a == i) { fprintf(stderr, "PLACES at %ld s\n", i); mw3_dump_threads(); } }
  End("time is up");
}
// What the TV showed, every 2 s: new pictures a second, repeats, pictures skipped, and the longest gap between checks that saw a new one.
extern "C" void ps5_tv_counts(uint64_t*);
static void* Speed(void*) {
  uint64_t was[4] = {}, now[4], seen = 0; int gap = 0, worst = 0;
  for (int i = 1;; i++) {
    sceKernelUsleep(10000); ps5_tv_counts(now); gap = now[1] == seen ? gap + 10 : 0; seen = now[1]; if (gap > worst) worst = gap;
    if (i % 200) continue;
    if (now[0] > was[0]) fprintf(stderr, "SPEED %d s: %.1f fps, repeats %d, skipped %d, longest still %d ms\n", i / 100, 60.0 * double(now[1] - was[1]) / double(now[0] - was[0]), int(now[2] - was[2]), int(now[3] - was[3]), worst);
    memcpy(was, now, sizeof was); worst = 0;
  }
}
static void Tell(const char* text) { static struct { int head[11]; char icon; char message[3075]; } q; snprintf(q.message, 1024, "%s", text); sceKernelSendNotificationRequest(0, &q, sizeof q, 0); }
// The saves' second copy, in /data/mw3/save-backup-<this app's id>: a few seconds after each save, while "Back up saves" is on.
static save_keeper::Keeper g_keeper;
namespace survival { bool Fighting(); }
static bool mw3_fighting() { return survival::Fighting(); }
static void* KeepOn(void*) {
  for (bool told = false;; sceKernelUsleep(3000000)) {
    if (mw3_fighting()) continue;      // a copy stops the picture for most of a second
    const bool was = g_keeper.failed; const int n = g_keeper.Pass(); char l[64];
    if (n > 0) { snprintf(l, sizeof l, "saves: backed up, %d files", n); Say(l); }
    if (g_keeper.failed && !was) Say("saves: the backup could not be written");
    if (g_keeper.failed && !told) { told = true; Tell("MW3 Recomp could not back up your saves."); }
  }
}
static void KeepSaves() {
  char p[4096] = ""; if (FILE* f = fopen("/app0/sce_sys/param.json", "r")) { p[fread(p, 1, sizeof p - 1, f)] = 0; fclose(f); }
  const char* id = strstr(p, "PPSA"); if (!id || strlen(id) < 9) return;
  const std::string kept = "/data/mw3/save-backup-" + std::string(id, 9); mkdir("/data/mw3", 0777); mkdir(kept.c_str(), 0777);
  g_keeper.user = "/app0/user"; g_keeper.settings = "/app0/graphics.txt"; g_keeper.kept = kept;
  const int back = save_keeper::Restore(g_keeper.user, g_keeper.settings, kept); char l[64]; snprintf(l, sizeof l, "saves: %d files put back from the backup", back); Say(l);
  if (back > 0) Tell("Your MW3 Recomp saves were brought back from the backup.");
  g_keeper.Begin(); pthread_t t; pthread_create(&t, nullptr, KeepOn, nullptr);
}
// The HD textures are made by setup.bin, with the game closed (src/hd_maker): this file asks for it, and says where they go.
#define MAKE_HD "/app0/make_hd.txt"
extern "C" void mw3_make_hd() { const char* to = getenv("MW2_HD_MADE"); if (FILE* f = to ? fopen(MAKE_HD, "w") : nullptr) { fprintf(f, "%s\n", to); fclose(f); } }
#if MW3_SPLIT_APP
// The app without the game's code: setup.bin makes game_code.so from the player's disc, once per version of the kit.
static bool FirstLine(const char* path, char* to, size_t n) { FILE* f = fopen(path, "r"); if (!f) return false; const bool ok = fgets(to, int(n), f) != nullptr; fclose(f); if (ok) to[strcspn(to, "\r\n")] = 0; return ok; }
static void SetupFirst() {
  char want[64] = "", have[64] = "", image[1024] = ""; FirstLine("/app0/kit/version.txt", want, sizeof want); FirstLine("/app0/game_code.key", have, sizeof have);
  const bool disc = FirstLine("/app0/disc/image.txt", image, sizeof image) && !access(image, R_OK) && !access("/app0/disc/default.xex", R_OK);
  if (access(MAKE_HD, F_OK) && disc && *want && !strcmp(want, have) && !access("/app0/game_code.so", R_OK)) { setenv("MW2_DISC_IMAGE", image, 1); return; }
  Say("starting the setup"); ps5_log_drain(0); const int no = access("/app0/setup.bin", F_OK) ? -1 : sceSystemServiceLoadExec("/app0/setup.bin", nullptr);
  char l[128]; snprintf(l, sizeof l, "The setup could not be started (0x%08x). Install the app again.", unsigned(no)); Tell(l); sceKernelUsleep(3000000); End(l);
}
#endif
// The Black Ops 2 add-on (runtime/bo2_addon.h): a player's own disc of that game, added whenever they like, is made into /app0/raygun.pack
// here, before the game starts. A disc that did not do is not tried again until it, or this program, changes; the settings page says why.
static void AddBlackOps2() {
  const char* pack = getenv("MW2_RAY_GUN_PACK"); if (!pack || !access(pack, F_OK)) return;
  std::vector<std::string> places{"/app0", "/app0/disc", "/data/mw3", "/data/homebrew", "/data"};      // where the setup looks for the other disc
  for (int i = 0; i < 8; i++) { places.push_back("/mnt/usb" + std::to_string(i)); places.push_back(places.back() + "/mw3"); }
  const std::string iso = bo2_addon::Find(places);
  if (iso.empty()) {      // said once, so that people know of it
    if (FILE* f = access("/app0/bo2_told.txt", F_OK) ? fopen("/app0/bo2_told.txt", "w") : nullptr) { fclose(f); Tell("Own Black Ops 2 too? You can add its Ray Gun to Survival. See \"Black Ops 2 add-on\" in PS5 Settings."); }
    return;
  }
  struct stat s {}; stat(iso.c_str(), &s); const std::string tried = iso + " " + std::to_string((long long)s.st_size) + " " + std::to_string((long long)s.st_mtime) + " " __DATE__ " " __TIME__, note = "/app0/bo2_addon.txt";
  std::string was, why; if (FILE* f = fopen(note.c_str(), "r")) { char l[1024]; if (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; was = l; } if (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; why = l; } fclose(f); }
  if (was != tried) {
    Say("adding Black Ops 2"); Say(iso.c_str()); Tell("Black Ops 2 disc found. Making the Ray Gun from it; the game starts in a moment.");
    const char* image = getenv("MW2_DISC_IMAGE"); why = bo2_addon::Make(iso, image ? image : "/app0/game", pack);
    if (why.empty()) { Say("Black Ops 2 added"); Tell("Black Ops 2 add-on added. Turn on the Ray Gun in PS5 Settings, then open the game again."); return; }
    Say(why.c_str()); Tell(("Black Ops 2 could not be added. " + why).c_str());
    if (FILE* f = fopen(note.c_str(), "w")) { fprintf(f, "%s\n%s\n", tried.c_str(), why.c_str()); fclose(f); }
  }
  setenv("MW3_BO2_SAYS", why.c_str(), 1);
}
static void* Game(void*) {
  
#if MW3_SPLIT_APP
  static char name[] = "mw3", xex[] = "/app0/disc/default.xex", root[] = "/app0/disc";
#else
  static char name[] = "mw3", xex[] = "/app0/game/default.xex", root[] = "/app0/game";
#endif
  static char* args[] = { name, xex, root, nullptr };
#if MW3_SPLIT_APP
  if (const int no = mw3_connect_game("/app0/game_code.so")) { char w[64]; snprintf(w, sizeof w, "the game's code could not be used, %d", no); End(w); }
#endif
  AddBlackOps2();      // on this thread: its stack is the large one
  char l[64]; snprintf(l, sizeof l, "the game returned %d", mw3_main(3, args)); End(l);
}
int main(int, char**) {
  g_log = open("/app0/log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666); Say("MW3, built " __DATE__ " " __TIME__);
  if (!ps5_log_start()) Say("no output file");
  const bool test = !access("/app0/test.txt", F_OK); const char* user = test ? "/app0/user_test" : "/app0/user";
  mkdir(user, 0777);
  if (!test) KeepSaves();
  ps5_relative_root(user); Say(user);
  setenv("HOME", user, 1); setenv("SDL_PS5_DISPLAY", "1920x1080", 1); setenv("MW2_FULLSCREEN", "1", 0); setenv("MW2_NETWORK", "none", 0);
  // What the driver compiled and which pipelines were drawn with, kept for the next start (docs/rendering.md); no player data.
  mkdir("/app0/shaders", 0777);
  setenv("MW2_PIPELINE_CACHE", "/app0/shaders/pipelines.bin", 0); setenv("MW2_SHADER_CACHE", "/app0/shaders/drawn.bin", 0); setenv("MW2_TEXTURES_AHEAD", "1", 0);
  // Packs a player adds lie beside the program: nothing here names a game folder (install::GameFolder).
  setenv("MW2_HD_PACK", "/app0/hd.pack", 0); setenv("MW2_HD_MADE", "/data/mw3/hd-textures", 0);      // outside the app: a reinstall leaves them
  setenv("MW2_RAY_GUN_PACK", "/app0/raygun.pack", 0);
#if MW3_SPLIT_APP
  // A player's defaults; env.txt and the settings page change them.
  for (const char* const* d = (const char* const[]){"MW2_NETWORK", "friends", "MW2_SCALE", "4", "MW2_SHADOW_SCALE", "4", "MW2_ANISOTROPY", "16", "MW2_SHARPEN", "30", "MW2_SMOOTH_SHADOWS", "1", "MW2_BUTTONS", "1", "MW2_CONSOLE", "1:set ui_autoContinue 1", nullptr}; *d; d += 2) setenv(d[0], d[1], 1);
  SetupFirst();
#endif
  if (FILE* f = fopen("/app0/env.txt", "r")) { char s[1024]; while (fgets(s, sizeof s, f)) { s[strcspn(s, "\r\n")] = 0; if (char* e = strchr(s, '=')) { *e = 0; setenv(s, e + 1, 1); Say(s); } } fclose(f); }
  if (FILE* f = fopen("/app0/seconds.txt", "r")) { long s = 0; pthread_t t; if (fscanf(f, "%ld", &s) == 1 && s > 0) pthread_create(&t, nullptr, Limit, (void*)s); fclose(f); }
  { pthread_t t; pthread_create(&t, nullptr, Speed, nullptr); }
  setenv("MW2_GRAPHICS_FILE", "/app0/graphics.txt", 0);   // the player's choices; test runs name another
  Say("starting the game");
  pthread_attr_t a; pthread_t t; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16u << 20);   // Linux gives main 8 MB, Windows' build 16
  if (pthread_create(&t, &a, Game, nullptr)) End("no thread for the game");
  pthread_join(t, nullptr); return 0;
}
