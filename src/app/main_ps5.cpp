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
#include "runtime/delay_meter.h"
#include "runtime/tv_clock.h"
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
#if MW3_SPLIT_APP
// The app without the game's code: setup.bin makes game_code.so from the player's disc, once per version of the kit.
static void Tell(const char* text) { static struct { int head[11]; char icon; char message[3075]; } q; snprintf(q.message, 1024, "%s", text); sceKernelSendNotificationRequest(0, &q, sizeof q, 0); }
static bool FirstLine(const char* path, char* to, size_t n) { FILE* f = fopen(path, "r"); if (!f) return false; const bool ok = fgets(to, int(n), f) != nullptr; fclose(f); if (ok) to[strcspn(to, "\r\n")] = 0; return ok; }
static void SetupFirst() {
  char want[64] = "", have[64] = "", image[1024] = ""; FirstLine("/app0/kit/version.txt", want, sizeof want); FirstLine("/app0/game_code.key", have, sizeof have);
  const bool disc = FirstLine("/app0/disc/image.txt", image, sizeof image) && !access(image, R_OK) && !access("/app0/disc/default.xex", R_OK);
  if (disc && *want && !strcmp(want, have) && !access("/app0/game_code.so", R_OK)) { setenv("MW2_DISC_IMAGE", image, 1); return; }
  Say("starting the setup"); ps5_log_drain(0); const int no = access("/app0/setup.bin", F_OK) ? -1 : sceSystemServiceLoadExec("/app0/setup.bin", nullptr);
  char l[128]; snprintf(l, sizeof l, "The setup could not be started (0x%08x). Install the app again.", unsigned(no)); Tell(l); sceKernelUsleep(3000000); End(l);
}
#endif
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
  char l[64]; snprintf(l, sizeof l, "the game returned %d", mw3_main(3, args)); End(l);
}
int main(int, char**) {
  g_log = open("/app0/log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666); Say("MW3, built " __DATE__ " " __TIME__);
  if (!ps5_log_start()) Say("no output file");
  const bool test = !access("/app0/test.txt", F_OK); const char* user = test ? "/app0/user_test" : "/app0/user";
  mkdir(user, 0777);
  ps5_relative_root(user); Say(user);
  setenv("HOME", user, 1); setenv("SDL_PS5_DISPLAY", "1920x1080", 1); setenv("MW2_FULLSCREEN", "1", 0); setenv("MW2_NETWORK", "none", 0);
  // What the driver compiled and which pipelines were drawn with, kept for the next start (docs/rendering.md); no player data.
  mkdir("/app0/shaders", 0777);
  setenv("MW2_PIPELINE_CACHE", "/app0/shaders/pipelines.bin", 0); setenv("MW2_SHADER_CACHE", "/app0/shaders/drawn.bin", 0); setenv("MW2_TEXTURES_AHEAD", "1", 0);
#if MW3_SPLIT_APP
  // A player's defaults; env.txt and the settings page change them.
  for (const char* const* d = (const char* const[]){"MW2_NETWORK", "friends", "MW2_SCALE", "4", "MW2_SHADOW_SCALE", "4", "MW2_ANISOTROPY", "16", "MW2_SHARPEN", "30", "MW2_SMOOTH_SHADOWS", "1", "MW2_BUTTONS", "1", "MW2_CONSOLE", "1:set ui_autoContinue 1;8:openmenu main_specops", nullptr}; *d; d += 2) setenv(d[0], d[1], 1);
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
