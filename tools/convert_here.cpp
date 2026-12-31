// The setup's own converter, run on the computer that builds the app: convert_here <folder with default.xex and MW3.toml> <ppc_context.h> <shared_head.h>. GPL-3.0-or-later.
#include <cstdio>
#include <string>
std::string Convert(const std::string&, const std::string&); std::string WriteShared(const std::string&, const std::string&);
int main(int c, char** v) {
  if (c != 4) return 2; const std::string d = v[1];
  std::string bad = Convert(d, v[2]); if (bad.empty()) bad = WriteShared(d + "/gen", v[3]); if (!bad.empty()) puts(bad.c_str()); return !bad.empty();
}
