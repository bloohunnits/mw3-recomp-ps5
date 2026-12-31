// An app on the console cannot change its working folder, and this port keeps saves/ and its caches beside itself by relative names.
// Every relative path is put in the save folder here. Wrapped at link time, so the port's code stays as it is. Absolute paths pass through.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#define HID extern "C" __attribute__((visibility("hidden")))
static char g_root[64]; static size_t g_length;
HID void ps5_relative_root(const char* folder) { snprintf(g_root, sizeof g_root, "%s", folder); g_length = strlen(g_root); }
namespace { struct At {
  char b[1024]; const char* p;
  At(const char* s) : p(s) {
    if (!s || *s == '/' || !*s || !g_length) return;
    while (s[0] == '.' && s[1] == '/') s += 2;
    if (!strcmp(s, ".")) p = g_root;
    else if (g_length + 1 + strlen(s) < sizeof b) { snprintf(b, sizeof b, "%s/%s", g_root, s); p = b; }
  }
}; }
#define ONE(R, name, ...) extern "C" R __real_##name(const char* __VA_OPT__(,) __VA_ARGS__);
ONE(int, open, int, ...) ONE(FILE*, fopen, const char*) ONE(FILE*, freopen, const char*, FILE*) ONE(int, stat, struct stat*) ONE(int, lstat, struct stat*)
ONE(int, mkdir, mode_t) ONE(int, rename, const char*) ONE(int, unlink) ONE(int, remove) ONE(int, rmdir) ONE(int, access, int) ONE(DIR*, opendir) ONE(int, truncate, off_t) ONE(int, statvfs, struct statvfs*)
HID int __wrap_open(const char* p, int f, ...) { va_list a; va_start(a, f); const int m = f & O_CREAT ? va_arg(a, int) : 0; va_end(a); return __real_open(At(p).p, f, m); }
HID FILE* __wrap_fopen(const char* p, const char* m) { return __real_fopen(At(p).p, m); }
HID FILE* __wrap_freopen(const char* p, const char* m, FILE* f) { return __real_freopen(At(p).p, m, f); }
HID int __wrap_stat(const char* p, struct stat* s) { return __real_stat(At(p).p, s); }
HID int __wrap_lstat(const char* p, struct stat* s) { return __real_lstat(At(p).p, s); }
HID int __wrap_mkdir(const char* p, mode_t m) { return __real_mkdir(At(p).p, m); }
HID int __wrap_rename(const char* p, const char* q) { return __real_rename(At(p).p, At(q).p); }
HID int __wrap_unlink(const char* p) { return __real_unlink(At(p).p); }
HID int __wrap_remove(const char* p) { return __real_remove(At(p).p); }
HID int __wrap_rmdir(const char* p) { return __real_rmdir(At(p).p); }
HID int __wrap_access(const char* p, int m) { return __real_access(At(p).p, m); }
HID DIR* __wrap_opendir(const char* p) { return __real_opendir(At(p).p); }
HID int __wrap_truncate(const char* p, off_t n) { return __real_truncate(At(p).p, n); }
HID int __wrap_statvfs(const char* p, struct statvfs* s) { return __real_statvfs(At(p).p, s); }
