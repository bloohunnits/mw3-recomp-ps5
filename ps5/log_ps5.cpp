// The game's log goes to memory; one thread writes it out. A write to /app0 takes about 41 ms, and the game flushes its log after
// every disc read, on the thread that draws: each one was a frame lost. Wrapped at link time, so nothing else changes.
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
extern "C" {
int sceKernelUsleep(unsigned);
size_t __real_fwrite(const void*, size_t, size_t, FILE*);
int __real_vfprintf(FILE*, const char*, va_list);
int __real_fputs(const char*, FILE*);
int __real_fputc(int, FILE*);
}
namespace {
constexpr size_t kSize = 1 << 22;
struct Ring { char data[kSize]; size_t in = 0, out = 0, lost = 0; int fd = -1; };
Ring g_ring[2];
std::atomic<bool> g_on{false};
pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER, g_drain = PTHREAD_MUTEX_INITIALIZER;
Ring* Of(FILE* f) { return !g_on.load(std::memory_order_acquire) ? nullptr : f == stderr ? &g_ring[0] : f == stdout ? &g_ring[1] : nullptr; }
void Put(Ring* r, const char* s, size_t n) {
  pthread_mutex_lock(&g_mutex);
  if (n > kSize - (r->in - r->out)) r->lost += n;  // never wait for the disk
  else for (size_t k; n; n -= k, s += k, r->in += k) { const size_t at = r->in % kSize; k = std::min(n, kSize - at); memcpy(r->data + at, s, k); }
  pthread_mutex_unlock(&g_mutex);
}
void Drain(bool wait) {
  if (wait) pthread_mutex_lock(&g_drain);
  else if (pthread_mutex_trylock(&g_drain)) return;
  for (Ring& r : g_ring) for (;;) {
    pthread_mutex_lock(&g_mutex); const size_t at = r.out % kSize, n = std::min(r.in - r.out, kSize - at); pthread_mutex_unlock(&g_mutex);
    if (!n || r.fd < 0) break;
    const ssize_t w = write(r.fd, r.data + at, n);  // outside the lock: writers go on meanwhile
    if (w <= 0) break;
    pthread_mutex_lock(&g_mutex); r.out += size_t(w); pthread_mutex_unlock(&g_mutex);
  }
  pthread_mutex_unlock(&g_drain);
}
void* Writer(void*) { for (;;) { sceKernelUsleep(2000000); Drain(true); } }
}  // namespace
extern "C" {
bool ps5_log_start() {
  g_ring[0].fd = open("/app0/errors.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666); g_ring[1].fd = open("/app0/output.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
  g_on = true; pthread_t t;
  return g_ring[0].fd >= 0 && g_ring[1].fd >= 0 && !pthread_create(&t, nullptr, Writer, nullptr);
}
void ps5_log_drain(int crashed) { Drain(!crashed); }
int __wrap_vfprintf(FILE* f, const char* format, va_list a) {
  Ring* r = Of(f); if (!r) return __real_vfprintf(f, format, a);
  char b[2048]; va_list again; va_copy(again, a);
  const int n = vsnprintf(b, sizeof b, format, a);
  if (n >= int(sizeof b)) { if (char* big = static_cast<char*>(malloc(size_t(n) + 1))) { vsnprintf(big, size_t(n) + 1, format, again); Put(r, big, size_t(n)); free(big); } }
  else if (n > 0) Put(r, b, size_t(n));
  va_end(again); return n;
}
int __wrap_fprintf(FILE* f, const char* format, ...) { va_list a; va_start(a, format); const int n = __wrap_vfprintf(f, format, a); va_end(a); return n; }
int __wrap_printf(const char* format, ...) { va_list a; va_start(a, format); const int n = __wrap_vfprintf(stdout, format, a); va_end(a); return n; }
size_t __wrap_fwrite(const void* p, size_t size, size_t count, FILE* f) { Ring* r = Of(f); if (!r) return __real_fwrite(p, size, count, f); Put(r, static_cast<const char*>(p), size * count); return count; }
int __wrap_fputs(const char* s, FILE* f) { Ring* r = Of(f); if (!r) return __real_fputs(s, f); Put(r, s, strlen(s)); return 0; }
int __wrap_fputc(int c, FILE* f) { Ring* r = Of(f); if (!r) return __real_fputc(c, f); const char b = char(c); Put(r, &b, 1); return static_cast<unsigned char>(c); }
int __wrap_putc(int c, FILE* f) { return __wrap_fputc(c, f); }
int __wrap_putchar(int c) { return __wrap_fputc(c, stdout); }
int __wrap_puts(const char* s) { __wrap_fputs(s, stdout); return __wrap_fputc('\n', stdout); }
}
