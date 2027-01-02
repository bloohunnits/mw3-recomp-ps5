#include "rgbcx.h"
#include <cstring>
#include <algorithm>
extern "C" void blocks_begin() { rgbcx::init(); }
static void Cut(uint8_t* o, const uint8_t* b) // DXT1 with see-through dots: three colours, the fourth is nothing
{
    int lo = 1 << 30, hi = -1, a = 0, c = 0; for (int i = 0; i < 16; i++) { const uint8_t* p = b + 4 * i; if (p[3] < 128) continue; const int l = 2 * p[0] + 5 * p[1] + p[2]; if (l < lo) { lo = l; a = i; } if (l > hi) { hi = l; c = i; } }
    auto pack = [&](int i) { const uint8_t* p = b + 4 * i; return uint16_t((p[0] * 31 + 127) / 255 << 11 | (p[1] * 63 + 127) / 255 << 5 | (p[2] * 31 + 127) / 255); };
    uint16_t x = 0, y = 0; if (hi >= 0) { x = pack(a); y = pack(c); } if (x > y) std::swap(x, y);
    auto open = [](uint16_t v, int* q) { q[0] = (v >> 11) * 255 / 31; q[1] = (v >> 5 & 63) * 255 / 63; q[2] = (v & 31) * 255 / 31; };
    int k[3][3]; open(x, k[0]); open(y, k[1]); for (int j = 0; j < 3; j++) k[2][j] = (k[0][j] + k[1][j]) / 2;
    uint32_t bits = 0; for (int i = 0; i < 16; i++) { const uint8_t* p = b + 4 * i; uint32_t best = 3; if (p[3] >= 128) { int e = 1 << 30; for (int t = 0; t < 3; t++) { int d = 0; for (int j = 0; j < 3; j++) d += (p[j] - k[t][j]) * (p[j] - k[t][j]); if (d < e) { e = d; best = t; } } } bits |= best << 2 * i; }
    memcpy(o, &x, 2); memcpy(o + 2, &y, 2); memcpy(o + 4, &bits, 4);
}
extern "C" void bc(const uint8_t* p, int w, int h, int fmt, uint8_t* o)
{
    uint8_t b[64]; for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
        for (int j = 0; j < 4; j++) memcpy(b + 16 * j, p + 4 * ((y + j) * w + x), 16);
        if (fmt == 18) { bool cut = false; for (int i = 0; i < 16; i++) cut |= b[4 * i + 3] < 128; if (cut) Cut(o, b); else rgbcx::encode_bc1(10, o, b, false, false); o += 8; }
        else if (fmt == 19) { for (int i = 0; i < 8; i++) o[i] = uint8_t((b[8 * i + 3] * 15 + 127) / 255 | (b[8 * i + 7] * 15 + 127) / 255 << 4); rgbcx::encode_bc1(10, o + 8, b, false, false); o += 16; }
        else if (fmt == 20) { rgbcx::encode_bc3(10, o, b); o += 16; }
        else if (fmt == 49) { rgbcx::encode_bc5(o, b, 0, 1, 4); o += 16; }
        else { rgbcx::encode_bc4(o, b, 4); o += 8; } }
}
// DXN's two channels, and the third worked out
extern "C" void un5(const uint8_t* in, int w, int h, uint8_t* p)
{
    uint8_t b[64]; const int bw = (w + 3) / 4, bh = (h + 3) / 4; for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++, in += 16) {
        rgbcx::unpack_bc5(in, b, 0, 1, 4); for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { if (4 * y + j >= h || 4 * x + i >= w) continue; uint8_t* q = p + 4 * ((4 * y + j) * w + 4 * x + i); const uint8_t* s = b + 4 * (4 * j + i);
            const float a = s[0] / 127.5f - 1, c = s[1] / 127.5f - 1; q[0] = s[0]; q[1] = s[1]; q[2] = uint8_t((__builtin_sqrtf(std::max(0.f, 1 - a * a - c * c)) + 1) * 127.5f + .5f); q[3] = 255; } }
}
