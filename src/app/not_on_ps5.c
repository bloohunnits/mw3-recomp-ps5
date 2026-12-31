/* System calls the console does not give to apps: the import would be address 0. Each fails cleanly instead. */
#include <errno.h>
#include <sys/types.h>
int no_isatty(int fd) { (void)fd; errno = ENOTTY; return 0; }
int no_mkstemp(char *name) { (void)name; errno = ENOSYS; return -1; }
ssize_t no_readlink(const char *path, char *out, size_t size) { (void)path; (void)out; (void)size; errno = ENOSYS; return -1; }
pid_t no_setsid(void) { errno = ENOSYS; return -1; }
pid_t no_vfork(void) { errno = ENOSYS; return -1; }
long no_pathconf(const char *path, int name) { (void)path; (void)name; errno = 0; return -1; }
/* In no library an app can load. */
#include <string.h>
#include <time.h>
void explicit_bzero(void *p, size_t n) { memset(p, 0, n); __asm__ volatile("" : : "r"(p) : "memory"); }
time_t timegm(struct tm *t) {
    long y = t->tm_year + 1900L + t->tm_mon / 12, m = t->tm_mon % 12 + 1; if (m < 1) { m += 12; y--; }
    y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + t->tm_mday - 1;
    return ((era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 24 + t->tm_hour) * 3600 + t->tm_min * 60L + t->tm_sec;
}
/* What <ctype.h>'s toupper and tolower call: the C locale's, as the game's own text is. */
int __toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
int __tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
/* The game's file searches (kernel_file.c): *, ?, [a-z], [!a], \x, and FNM_CASEFOLD. No other flag is used. */
int no_fnmatch(const char *p, const char *s, int flags) {
    const char *star = 0, *back = 0;
#define FOLD(c) ((flags & 0x10) && (c) >= 'A' && (c) <= 'Z' ? (c) + 32 : (c))
    for (;;) {
        const char *q = p; int ok = 0, c = FOLD((unsigned char)*s);
        if (*p == '*') { while (*p == '*') p++; star = p; back = s; continue; }
        if (!*s) return *p ? 1 : 0;
        if (*p == '?') { ok = 1; q = p + 1; }
        else if (*p == '[') {
            int no = p[1] == '!' || p[1] == '^', in = 0; q = p + 1 + no;
            do { int a, b; if (!*q) break; if (*q == '\\' && q[1]) q++; a = b = FOLD((unsigned char)*q); q++;
                 if (*q == '-' && q[1] && q[1] != ']') { q++; if (*q == '\\' && q[1]) q++; b = FOLD((unsigned char)*q); q++; }
                 if (c >= a && c <= b) in = 1; } while (*q && *q != ']');
            if (*q == ']') { q++; ok = in != no; } else { ok = c == '['; q = p + 1; }
        } else if (*p) { if (*q == '\\' && q[1]) q++; ok = c == FOLD((unsigned char)*q); q++; }
        if (ok) { p = q; s++; continue; }
        if (!star) return 1;
        p = star; s = ++back;
    }
#undef FOLD
}
/* MB_CUR_MAX: the C locale has one byte to a character. */
int ___mb_cur_max(void) { return 1; }
