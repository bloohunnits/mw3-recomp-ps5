// What the TV shows, refresh by refresh (after the Project 8 port's tv.cpp): the only true count of new pictures.
#include <atomic>
#include <cstdint>
#include <pthread.h>
extern "C" int __real_sceVideoOutOpen(int, int, int, const void*);
extern "C" int sceVideoOutWaitVblank(int);
extern "C" int sceVideoOutGetFlipStatus(int, void*);
extern "C" void delay_vblank(int64_t);
extern "C" void delay_flip(int64_t);
extern "C" int __real_sceVideoOutSubmitFlip(int, int, uint32_t, int64_t);
extern "C" __attribute__((visibility("hidden"))) int __wrap_sceVideoOutSubmitFlip(int h, int buffer, uint32_t mode, int64_t a) {
  delay_flip(a);
  return __real_sceVideoOutSubmitFlip(h, buffer, mode, a);
}
static std::atomic<uint64_t> g_refreshes{0}, g_new{0}, g_repeats{0}, g_skipped{0};
static std::atomic<bool> g_watching{false};
static void* Watch(void* p) {
  const int handle = int(reinterpret_cast<intptr_t>(p));
  uint64_t last = 0;
  while (sceVideoOutWaitVblank(handle) == 0) {
    uint64_t s[16] = {};
    if (sceVideoOutGetFlipStatus(handle, s) != 0) continue;
    g_refreshes++;
    delay_vblank(int64_t(s[3]));
    if (s[3] == last) g_repeats++;
    else { g_new++; if (last && s[3] > last + 1 && s[3] < last + 100) g_skipped += s[3] - last - 1; }
    last = s[3];
  }
  g_watching = false;
  return nullptr;
}
extern "C" __attribute__((visibility("hidden"))) int __wrap_sceVideoOutOpen(int user, int bus, int index, const void* parameter) {
  const int handle = __real_sceVideoOutOpen(user, bus, index, parameter);
  pthread_t t;
  if (handle > 0 && !g_watching.exchange(true) && pthread_create(&t, nullptr, Watch, reinterpret_cast<void*>(intptr_t(handle)))) g_watching = false;
  return handle;
}
// refreshes, new pictures, repeats, pictures never shown
extern "C" void ps5_tv_counts(uint64_t* c) { c[0] = g_refreshes; c[1] = g_new; c[2] = g_repeats; c[3] = g_skipped; }
