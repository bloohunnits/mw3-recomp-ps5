// The setup's own disc finder, run on the computer that builds the app: place_here <disc image> <hash of default.xex> <folder>. GPL-3.0-or-later.
#include "disc.h"
#include <cstdio>
int main(int c, char** v) {
  if (c != 4) return 2; const auto f = disc::Look(v[1], v[2]);
  if (f != disc::Found::kGood) { puts(f == disc::Found::kWrongGame ? "This is not the supported release (Xbox 360, USA and Europe). See docs/install.md." : "This is not an Xbox 360 disc image, or it is incomplete."); return 1; }
  const std::string bad = disc::Use(v[1], v[3]); if (!bad.empty()) puts(bad.c_str()); return !bad.empty();
}
