// tools/genshared.py of yassinsolim/mw3-recomp (GPL-3) in C++: ppc_recomp_shared.h, which declares every function the converted code names,
// behind the bounds check on indirect calls (head: the text before the first declaration, kit/shared_head.h). GPL-3.0-or-later.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>
static bool Word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
static bool ReadAll(const std::string& p, std::string& s) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return false; fseek(f, 0, SEEK_END); s.resize(size_t(ftell(f))); fseek(f, 0, SEEK_SET); const bool ok = fread(s.data(), 1, s.size(), f) == s.size(); fclose(f); return ok; }
std::string WriteShared(const std::string& gen, const std::string& headFile) {
  std::string head; if (!ReadAll(headFile, head)) return "a file of the app is missing"; std::unordered_set<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(gen)) {
    if (e.path().extension() != ".cpp") continue; std::string s; if (!ReadAll(e.path().string(), s)) return "the converted code can't be read";
    const auto after = [&](const char* mark) { const size_t n = strlen(mark); for (size_t p = 0; (p = s.find(mark, p)) != std::string::npos;) { p += n; size_t q = p; while (q < s.size() && Word(s[q])) q++; if (q > p && s[q] == ')') names.emplace(s, p, q - p); } };
    after("PPC_FUNC_IMPL("); after("PPC_WEAK_FUNC(");
    for (size_t p = 0; (p = s.find("(ctx, base)", p)) != std::string::npos; p++) { size_t q = p; while (q && Word(s[q - 1])) q--; if (p > q && !(s[q] >= '0' && s[q] <= '9')) names.emplace(s, q, p - q); }
    for (size_t p = 0; (p = s.find("{ 0x", p)) != std::string::npos;) { size_t q = p + 4; while (q < s.size() && isxdigit((unsigned char)s[q])) q++; p = q; if (s.compare(q, 2, ", ")) continue; const size_t a = q + 2; q = a; while (q < s.size() && Word(s[q])) q++; if (q > a && !s.compare(q, 2, " }")) names.emplace(s, a, q - a); }
  }
  names.erase("PPC_CALL_INDIRECT_FUNC"); std::vector<std::string> v(names.begin(), names.end()); std::sort(v.begin(), v.end());
  std::string out = head; for (const auto& n : v) out += "PPC_FUNC(" + n + ");\n"; out += "}\n";
  const std::string to = gen + "/ppc_recomp_shared.h"; FILE* f = fopen(to.c_str(), "wb"); if (!f) return "the PS5 can't write to the app's folder"; const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size(); return fclose(f) == 0 && ok ? "" : "the PS5 can't write to the app's folder";
}
