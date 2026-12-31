// See loading.h. The text part follows MochiBuilder's draw.c (GPL-3.0). GPL-3.0-or-later.
#include "loading.h"
#include "disc.h"
#include "film.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>
namespace {
constexpr int W = SCREEN_WIDTH, H = SCREEN_HEIGHT, kLeft = 120, kRight = W - 120, kWave = 858;   // the wave's height on the screen
using Picture = std::vector<uint32_t>;
struct Font { int32_t width, height, baseline, advance[95]; std::vector<uint8_t> cells; } fonts[4];
enum { kSmall, kNormal, kHead, kBig };
std::vector<uint32_t> out(size_t(W) * H); std::vector<float> ring, fall; std::vector<uint16_t> shade;   // sonar: distance and light of each 4 x 4 block; shade: how dark each line is behind the text
std::mutex lock; std::string disc_folder; std::atomic<int> wanted{kSonar};
struct Map { const char *file, *name; };
// The Survival maps in the order the game lists them.
constexpr Map kMapList[] = {{"mp_dome", "Dome"}, {"mp_seatown", "Seatown"}, {"mp_paris", "Resistance"}, {"mp_village", "Village"}, {"mp_underground", "Underground"}, {"mp_hardhat", "Hardhat"}, {"mp_bravo", "Mission"}, {"mp_carbon", "Carbon"},
  {"mp_alpha", "Lockdown"}, {"mp_radar", "Outpost"}, {"mp_mogadishu", "Bakaara"}, {"mp_exchange", "Downturn"}, {"mp_interchange", "Interchange"}, {"mp_lambeth", "Fallen"}, {"mp_bootleg", "Bootleg"}, {"mp_plaza2", "Arkaden"}};
constexpr int kMaps_ = int(std::size(kMapList)); constexpr double kEach = 8.5, kFade = 1.1;       // seconds a map, seconds from one to the next
float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float smooth(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }
uint32_t mix(uint32_t a, uint32_t b, int k) {                                                       // k: 0 = a, 256 = b
  const uint32_t rb = (((a & 0xff00ff) * uint32_t(256 - k) + (b & 0xff00ff) * uint32_t(k)) >> 8) & 0xff00ff, g = (((a & 0xff00) * uint32_t(256 - k) + (b & 0xff00) * uint32_t(k)) >> 8) & 0xff00; return 0xff000000 | rb | g;
}
uint32_t dim(uint32_t a, uint32_t k) { return 0xff000000 | (((a & 0xff00ff) * k >> 8) & 0xff00ff) | (((a & 0xff00) * k >> 8) & 0xff00); }
void add(uint32_t& p, float r, float g, float b) { const auto f = [](uint32_t v, float x) { return uint32_t(std::min(255.f, float(v) + x * 255)); }; p = 0xff000000 | f(p >> 16 & 255, b) << 16 | f(p >> 8 & 255, g) << 8 | f(p & 255, r); }
int width(int size, const char* t) { int w = 0; for (; *t; t++) w += fonts[size].advance[*t >= 32 && *t < 127 ? *t - 32 : '?' - 32]; return w; }
void letters(int x, int base, int size, uint32_t color, int cover, const char* t) {
  const Font& f = fonts[size];
  for (; *t; t++) {
    const int c = *t >= 32 && *t < 127 ? *t - 32 : '?' - 32; const uint8_t* cell = f.cells.data() + size_t(c) * f.width * f.height;
    for (int j = 0; j < f.height; j++) for (int i = 0; i < f.width; i++) { const int X = x + i - 4, Y = base - f.baseline + j; if (!cell[j * f.width + i] || X < 0 || X >= W || Y < 0 || Y >= H) continue; uint32_t& p = out[size_t(Y) * W + X]; p = mix(p, color, cell[j * f.width + i] * cover / 255); }
    x += f.advance[c];
  }
}
void text(int x, int base, int size, uint32_t color, const char* t, float seen = 1) { const int k = int(256 * clamp01(seen)); if (!k) return; letters(x + 2, base + 3, size, 0xff000000, k * 5 / 8, t); letters(x, base, size, color, k, t); }

// ---- behind the text
void sonar(double now) {   // rings on a floor seen from the side, sent out from one point
  const float t = float(std::fmod(now, 3600.));
  for (int y = 0; y < H / 4; y++) for (int x = 0; x < W / 4; x++) {
    const size_t i = size_t(y) * (W / 4) + x; float v = 0;
    if (ring[i] >= 0) { const float d = ring[i], a = d * 1.35f - t * .55f, line = std::fabs(a - std::floor(a) - .5f) * 2, wave = d - std::fmod(t * 2.6f, 15.f); v = fall[i] * (std::pow(line, 9.f) * .55f + .10f + .9f * std::exp(-wave * wave * 3)); }
    const uint32_t c = 0xff000000 | uint32_t(std::min(255.f, 6 + v * 70)) << 16 | uint32_t(std::min(255.f, 10 + v * 225)) << 8 | uint32_t(std::min(255.f, 6 + v * 120));
    for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) out[size_t(y * 4 + j) * W + x * 4 + k] = c;
  }
}
// A picture on the whole screen, a little larger than it, k of 256 over what is there. zoom 1 fits exactly.
void place(const Picture& p, int w, int h, float zoom, float right, int k) {
  if (p.size() != size_t(w) * h || k <= 0) return; const float sx = w / (W * zoom), sy = h / (H * zoom), x0 = (w - W * sx) * (.5f + right), y0 = (h - H * sy) * .5f;
  static thread_local std::vector<int> at(W), part(W); for (int x = 0; x < W; x++) { const float u = std::clamp(x0 + (x + .5f) * sx - .5f, 0.f, w - 1.001f); at[x] = int(u); part[x] = int((u - int(u)) * 256); }
  static thread_local std::vector<uint32_t> line[2]; int have[2] = {-1, -1}; for (auto& l : line) l.resize(W);
  for (int y = 0; y < H; y++) {
    const float v = std::clamp(y0 + (y + .5f) * sy - .5f, 0.f, h - 1.001f); const int iy = int(v), b = int((v - iy) * 256);
    if (have[1] == iy) { std::swap(line[0], line[1]); std::swap(have[0], have[1]); }
    for (int r = 0; r < 2; r++) if (have[r] != iy + r) { const uint32_t* q = &p[size_t(iy + r) * w]; for (int x = 0; x < W; x++) line[r][x] = mix(q[at[x]], q[at[x] + 1], part[x]); have[r] = iy + r; }
    uint32_t* o = &out[size_t(y) * W]; if (k >= 256) for (int x = 0; x < W; x++) o[x] = mix(line[0][x], line[1][x], b); else for (int x = 0; x < W; x++) o[x] = mix(o[x], mix(line[0][x], line[1][x], b), k);
  }
}
bool open_film(Film& f, const std::string& folder, const std::string& name) { std::string file; uint64_t at, size; return disc::Where(folder, name, file, at, size) && f.Open(file, at, size); }
struct Shot { Picture picture; int w = 0, h = 0, map = -1; } shot[2];
bool still(Shot& s, int map, const std::string& folder) { if (s.map == map) return s.w > 0; s.map = map; s.w = s.h = 0; Film f; if (open_film(f, folder, std::string("so_survival_") + kMapList[map].file + "_load.bik") && f.Next(s.picture)) { s.w = f.width; s.h = f.height; } return s.w > 0; }
struct Name { const char* name = nullptr; float seen = 0; };
Name maps(double t, const std::string& folder) {
  const int n = int(t / kEach); const double in = t - n * kEach; const int now = n % kMaps_, before = (n + kMaps_ - 1) % kMaps_; if (n && shot[0].map == now) std::swap(shot[0], shot[1]);
  const auto move = [](double s) { return 1.03f + .055f * float(s / (kEach + kFade)); }; const auto side = [](int m) { return m % 2 ? .35f : -.35f; };
  if (n && in < kFade && still(shot[0], before, folder)) place(shot[0].picture, shot[0].w, shot[0].h, move(in + kEach), side(before), 256); else if (in > kFade + .3) still(shot[0], (now + 1) % kMaps_, folder);   // the next one is read ahead
  if (!still(shot[1], now, folder)) return {}; place(shot[1].picture, shot[1].w, shot[1].h, move(in), side(now), int(256 * smooth(float(in / kFade))));
  return {kMapList[now].name, smooth(float((in - .5) / .5)) * smooth(float((kEach - in) / .4))};
}
Film film; Picture picture; double film_from = -1; int film_first = 0; bool film_bad = false;
bool intro(double now, const std::string& folder) {   // the intro film without its company names: from 13 s to 79 s, over and over
  if (film_bad) return false;
  if (!film.frames) { if (!open_film(film, folder, "startup.bik") || film.fps < 10 || film.frames < film.fps * 80) { film.Close(); film_bad = true; return false; } film_from = -1; }
  const int last = int(film.fps * 79); if (film_from < 0 || film.at >= last) { film.Skip(int(film.fps * 13)); film_first = film.at; film_from = now; }
  int due = film_first + int((now - film_from) * film.fps) + 1; if (due - film.at > 4) { film_from += (due - film.at - 1) / film.fps; due = film.at + 1; }   // too slow for a while: go on from here, don't chase
  while (film.at < std::min(due, last)) if (!film.Next(picture)) { film_bad = true; film.Close(); return false; }
  if (picture.empty()) return false; place(picture, film.width, film.height, 1, 0, 256); return true;
}

// ---- the bar: a sound wave, lit as far as the setup is
void wave(double now, float done, bool stopped) {
  const float t = float(std::fmod(now, 3600.)), head = done < 0 ? float(W) : kLeft + (kRight - kLeft) * clamp01(done), R = stopped ? 1.f : .45f, G = stopped ? .62f : 1.f, B = stopped ? .12f : .28f, life = stopped ? .12f : 1;
  constexpr int reach = 34; float last[5]; bool first = true;
  for (int x = 0; x < W; x++) {
    const bool lit = x <= head; const float edge = done < 0 ? 1 : std::exp(-std::fabs(x - head) / 60), ends = smooth(std::min(x, W - x) / 260.f); float col[reach * 2 + 1] = {}; const float u = x * .01f;
    for (int s = 0; s < 5; s++) {
      const float k = float(s), a = (std::sin(u * (3.1f + k * 1.7f) - t * (2.1f + k * .6f)) + std::sin(u * (7.3f - k) + t * (3.4f - k * .8f) + k) * .6f + std::sin(u * (17 + k * 5) - t * 6 + k * 2) * .35f) * (s ? 4.5f + k * 1.8f : 1.2f) * life * (lit ? 1.f + 1.6f * (done < 0 ? 0 : edge) : .25f) * ends;
      const float lo = first ? a : std::min(a, last[s]), hi = first ? a : std::max(a, last[s]), power = s ? .28f : 1.f; last[s] = a;
      for (int j = std::max(0, int(lo) + reach - 3); j <= std::min(reach * 2, int(hi) + reach + 4); j++) { const float y = float(j - reach), d = y < lo ? lo - y : y > hi ? y - hi : 0; col[j] += power * std::exp(-d * d * (s ? 1.1f : .45f)); }
    }
    first = false; const float bright = (lit ? 1.f : .26f) * (.35f + .65f * ends);
    for (int j = 0; j <= reach * 2; j++) { const float y = float(j - reach), glow = lit ? .20f * std::exp(-std::fabs(y) / 9) + (done < 0 ? 0 : .75f * edge * edge * std::exp(-y * y / 60)) : .04f * std::exp(-std::fabs(y) / 5), c = std::min(1.4f, col[j]) * bright, white = lit ? clamp01(col[j] - .75f) * .7f + (done < 0 ? 0 : edge * edge * .5f * std::exp(-y * y / 18)) : 0; if (c + glow > .01f) add(out[size_t(kWave + j - reach) * W + x], (c + glow) * R + white * .7f, (c + glow) * G * .92f + white * .3f, (c + glow) * B + white * .75f); }
  }
}
}  // namespace
int loading_begin(const char* folder) {
  FILE* f = fopen((std::string(folder) + "/font.raw").c_str(), "rb"); if (!f) return 0; bool ok = true;
  for (Font& t : fonts) { ok = ok && fread(&t, 4, 98, f) == 98 && t.width > 0 && t.width < 256 && t.height > 0 && t.height < 256; if (ok) { t.cells.resize(size_t(t.width) * t.height * 95); ok = fread(t.cells.data(), 1, t.cells.size(), f) == t.cells.size(); } }
  fclose(f); ring.assign(size_t(W / 4) * (H / 4), -1); fall.assign(ring.size(), 0); shade.resize(H);
  for (int y = 0; y < H / 4; y++) for (int x = 0; x < W / 4; x++) { const float down = (y * 4 + 2 - 340) / 200.f; if (down <= .05f) continue; const float z = 5.2f / down, X = (x * 4 + 2 - W * .64f) / 330.f * z * .5f, Z = z - 4.4f; const float d = std::hypot(X, Z * 1.5f); ring[size_t(y) * (W / 4) + x] = d; fall[size_t(y) * (W / 4) + x] = std::exp(-d * .27f) * smooth(down * 2.2f - .1f); }
  for (int y = 0; y < H; y++) shade[y] = uint16_t(256 * (1 - .72f * smooth((y - 560) / 300.f) - .30f * smooth((230 - y) / 230.f)));   // darker below, a little darker on top
  return ok;
}
void loading_disc(const std::string& folder) { std::lock_guard l(lock); disc_folder = folder; }
void loading_show(LoadingShow what) { wanted = what; }
const uint32_t* loading_draw(double now, const LoadingText* t) {
  static int shown = -1; static double since = 0; std::string folder; { std::lock_guard l(lock); folder = disc_folder; } const int want = folder.empty() || t->stopped ? int(kSonar) : wanted.load(); if (want != shown) { if (shown == kFilm) film.Close(), film_bad = false; shown = want; since = now; }
  std::fill(out.begin(), out.end(), 0xff050806); Name map; bool done = false; if (want == kFilm) done = intro(now, folder); else if (want == kMaps) { map = maps(now - since, folder); done = map.name; } if (!done) sonar(now);
  const float in = smooth(float((now - since) / .7)); for (int y = 0; y < H; y++) { const uint32_t k = uint32_t(shade[y] * in); for (int x = 0; x < W; x++) out[size_t(y) * W + x] = dim(out[size_t(y) * W + x], k); }
  const uint32_t white = 0xfff2f7f2, green = 0xff5cf28c, soft = 0xffc4d2c6, amber = 0xff4ab4ff;
  if (map.name) { text(kLeft, 170, kBig, white, map.name, map.seen); text(kLeft, 222, kNormal, green, "Special Ops Survival", map.seen); } else if (!done) text(kLeft, 170, kBig, white, "MW3 Recomp");
  wave(now, t->done, t->stopped); text(kLeft, 800, kHead, t->stopped ? amber : white, t->title);
  if (t->done >= 0) { char p[16]; snprintf(p, sizeof p, "%d%%", int(t->done * 100)); text(kRight - width(kHead, p), 800, kHead, white, p); }
  text(kLeft, 940, kNormal, white, t->line); text(kLeft, 990, kSmall, soft, t->note); return out.data();
}
