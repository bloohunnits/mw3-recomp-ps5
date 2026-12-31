// The setup's compile step on the computer that builds the app: kit's args and headers, the converted code from a folder, objects into another. Usage: compile_here <kit> <gen> <out> <threads>. GPL-3.0-or-later.
#include "compiler_files.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
static char* Slurp(const std::string& p, size_t* n) { FILE* f = fopen(p.c_str(), "rb"); if (!f) { printf("no %s\n", p.c_str()); exit(1); } fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f); char* d = (char*)malloc(*n + 1); if (fread(d, 1, *n, f) != *n) exit(1); fclose(f); d[*n] = 0; return d; }
int main(int, char** v) {
  std::string kit = v[1], gen = v[2], out = v[3]; size_t n; static std::vector<const char*> args; char* a = Slurp(kit + "/args.txt", &n);
  for (char *s, *l = strtok_r(a, "\n", &s); l; l = strtok_r(nullptr, "\n", &s)) { args.push_back(l); }
  char* pack = Slurp(kit + "/headers.pack", &n);
  for (size_t i = 0; i < n;) { char* x = strchr(pack + i, '\n'); *x = 0; char* sp = strrchr(pack + i, ' '); *sp = 0; size_t z = strtoul(sp + 1, nullptr, 10); compiler_hold(pack + i, x + 1, z); i = x + 1 - pack + z + 1; }
  std::vector<std::string> todo; for (auto& f : std::filesystem::directory_iterator(gen)) { auto m = f.path().filename().string(); if (!m.ends_with(".cpp") && !m.ends_with(".h")) continue; size_t z; char* d = Slurp(f.path().string(), &z); compiler_hold(("/gen/" + m).c_str(), d, z); if (m.ends_with(".cpp")) todo.push_back(m); }
  compiler_begin(args.data(), args.size(), [](const char* w) { printf("FATAL %s\n", w); exit(1); }); std::atomic<size_t> next{0}, bad{0}; std::vector<std::thread> t;
  for (int k = 0; k < atoi(v[4]); k++) t.emplace_back([&] { for (size_t i; (i = next++) < todo.size();) { char *o, why[2000]; size_t z; if (!compiler_run(args.data(), args.size(), ("/gen/" + todo[i]).c_str(), &o, &z, why, sizeof why)) { printf("%s: %s\n", todo[i].c_str(), why); bad++; continue; } FILE* f = fopen((out + "/" + todo[i] + ".o").c_str(), "wb"); fwrite(o, 1, z, f); fclose(f); compiler_free(o); } });
  for (auto& x : t) x.join(); printf("%zu pieces, %zu failed\n", todo.size(), size_t(bad)); return bad != 0;
}
