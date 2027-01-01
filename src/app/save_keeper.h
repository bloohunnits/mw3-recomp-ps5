// A second copy of the player's saves, friends and settings outside the app's folder, so that deleting the app does not lose them.
//
// The copy is always a whole one: a set { user/, graphics.txt, whole } is written as "new", read back, and only then takes the name "last".
//   last      as of a few seconds after the game last wrote a save
//   before    as the session before left it, should a save go bad while playing
//   previous  what "last" was, for the moment the names change hands
// A new app without saves gets the best whole set back. Should that be cut short, the next start does it again (user.part).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
namespace save_keeper {
constexpr int kDeep = 6;
inline bool Is(const std::string& at) { return !access(at.c_str(), F_OK); }
// Each entry of a folder, { its name, what it is }; false when it could not be read to the end or `f` says stop.
template <class F> bool Each(const std::string& at, F f) {
  DIR* d = opendir(at.c_str()); if (!d) return false;
  bool ok = true;
  while (const dirent* e = ok ? readdir(d) : nullptr) {
    const std::string name = e->d_name; struct stat s;
    if (name != "." && name != "..") ok = !stat((at + "/" + name).c_str(), &s) && f(at + "/" + name, name, s);
  }
  closedir(d); return ok;
}
// Only ever given a set of ours.
inline void Remove(const std::string& at, int deep = 0) {
  if (deep <= kDeep + 1) Each(at, [&](const std::string& path, const std::string&, const struct stat& s) { if (S_ISDIR(s.st_mode)) Remove(path, deep + 1); else unlink(path.c_str()); return true; });
  rmdir(at.c_str());
}
// What is in a folder, as one number: names, sizes and times. 0: no file at all.
inline uint64_t Look(const std::string& at, int deep = 0) {
  uint64_t sum = 0;
  Each(at, [&](const std::string& path, const std::string&, const struct stat& s) {
    uint64_t h = 0xcbf29ce484222325ull; const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001b3ull; h ^= h >> 29; };
    if (S_ISDIR(s.st_mode)) { if (deep < kDeep) sum += Look(path, deep + 1); return true; }
    for (const char c : path) mix(uint8_t(c));
    mix(uint64_t(s.st_size)); mix(uint64_t(s.st_mtime)); sum += h | 1; return true;
  });
  return sum;
}
inline bool Same(const std::string& a, const std::string& b) {
  FILE* x = fopen(a.c_str(), "rb"); FILE* y = fopen(b.c_str(), "rb"); bool same = x && y; char p[8192], q[8192];
  while (same) { const size_t n = fread(p, 1, sizeof p, x), m = fread(q, 1, sizeof q, y); same = n == m && !memcmp(p, q, n) && !ferror(x) && !ferror(y); if (n < sizeof p) break; }
  if (x) fclose(x);
  if (y) fclose(y);
  return same;
}
inline bool File(const std::string& from, const std::string& to) {
  FILE* in = fopen(from.c_str(), "rb"); if (!in) return false;
  FILE* out = fopen(to.c_str(), "wb"); if (!out) { fclose(in); return false; }
  char b[8192]; bool ok = true; for (size_t n; ok && (n = fread(b, 1, sizeof b, in)) > 0;) ok = fwrite(b, 1, n, out) == n;
  ok = ok && !ferror(in); fclose(in); ok = !fflush(out) && !fsync(fileno(out)) && ok; ok = !fclose(out) && ok;
  return ok && Same(from, to);
}
inline bool Tree(const std::string& from, const std::string& to, int& files, int deep = 0) {
  if (deep > kDeep || (mkdir(to.c_str(), 0777) && !Is(to))) return false;
  return Each(from, [&](const std::string& path, const std::string& name, const struct stat& s) {
    if (S_ISDIR(s.st_mode)) return Tree(path, to + "/" + name, files, deep + 1);
    if (!File(path, to + "/" + name)) return false;
    files++; return true;
  });
}
inline bool Mark(const std::string& set) { FILE* f = fopen((set + "/whole").c_str(), "wb"); const bool ok = f && fputs("1\n", f) >= 0; return f && !fclose(f) && ok; }
inline bool Whole(const std::string& set) { return Is(set + "/whole") && Look(set + "/user"); }
// `to` becomes a copy of the folder and the settings, or stays as it was. Files copied, -1: it could not be.
inline int Set(const std::string& user, const std::string& settings, const std::string& kept, const std::string& to) {
  const std::string made = kept + "/new", old = kept + "/previous"; int n = 0; Remove(made);
  if (mkdir(made.c_str(), 0777) || !Tree(user, made + "/user", n) || !n || (Is(settings) && !File(settings, made + "/graphics.txt")) || !Mark(made)) { Remove(made); return -1; }
  if (Is(to)) { Remove(old); if (rename(to.c_str(), old.c_str())) return -1; }
  if (rename(made.c_str(), to.c_str())) return -1;
  Remove(old); return n;
}
// For an app that has no saves: files put back, 0 when there was nothing to do, -1 when it went wrong (and is tried again).
inline int Restore(const std::string& user, const std::string& settings, const std::string& kept) {
  const std::string part = user + ".part"; if (Look(user)) return 0;      // never over saves that are there
  for (const char* name : { "/last", "/previous", "/new", "/before" }) {
    const std::string set = kept + name; int n = 0; if (!Whole(set)) continue;
    Remove(part); if (!Tree(set + "/user", part, n)) { Remove(part); continue; }
    Remove(user); if (rename(part.c_str(), user.c_str())) return -1;      // holds no file: looked at above
    if (!Is(settings) && Is(set + "/graphics.txt")) File(set + "/graphics.txt", settings);
    return n;
  }
  return 0;
}
// While the game runs: Pass is called every few seconds, and copies once what changed has been still since the last look, so never a save half written.
struct Keeper {
  std::string user, settings, kept; uint64_t copied = 0, seen = 0; bool failed = false;
  uint64_t Now() const { const uint64_t u = Look(user); struct stat s; return !u ? 0 : stat(settings.c_str(), &s) ? u : u + (uint64_t(s.st_size) << 32) + uint64_t(s.st_mtime) * 31; }
  // At a start: what the last session left is the copy before this one.
  void Begin() { if (Whole(kept + "/last")) Set(kept + "/last/user", kept + "/last/graphics.txt", kept, kept + "/before"); }
  bool On() const { bool on = true; if (FILE* f = fopen(settings.c_str(), "r")) { char l[128]; while (fgets(l, sizeof l, f)) if (!strcmp(strtok(l, "\r\n") ? l : "", "MW2_SAVE_BACKUP=0")) on = false; fclose(f); } return on; }
  // Files copied, 0 nothing to do, -1 failed (tried again when the saves are next still).
  int Pass() {
    const uint64_t now = Now(); const bool still = now == seen; seen = now;
    if (!now || !still || now == copied || !On()) return 0;
    const int n = Set(user, settings, kept, kept + "/last"); if (n > 0 && Now() == now) copied = now;      // changed under the copy: once more
    failed = n < 0; return n;
  }
};
}
