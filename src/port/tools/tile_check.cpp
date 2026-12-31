// Every block of every place, both ways (gpu/texture.cpp, ReadTexture): c++ -std=c++20 tools/tile_check.cpp && ./a.out
#include <cstdint>
#include <cstdio>
#include <initializer_list>
static int32_t Combine(int32_t o, uint32_t bank, uint32_t pipe, uint32_t y)
{ return int32_t((y << 4) | (pipe << 6) | (bank << 11)) | (o & 0xF) | (((o >> 4) & 1) << 5) | (((o >> 5) & 7) << 8) | ((o >> 8) << 12); }
static int32_t At(int32_t x, int32_t y, uint32_t pitch, uint32_t l)
{
    const int32_t outer = ((y >> 5) * int32_t(pitch >> 5) + (x >> 5)) << 6, inner = (((y >> 1) & 7) << 3) | (x & 7);
    return Combine((outer | inner) << l, (y >> 4) & 1, ((x >> 3) & 3) ^ (((y >> 3) & 1) << 1), uint32_t(y) & 1);
}
int main()
{
    long n = 0, bad = 0;
    for (uint32_t l = 0; l <= 4; l++)
        for (uint32_t pitch : { 32u, 64u, 96u, 256u, 2048u })
            for (int y = 0; y < 512; y++)
                for (int x = 0; x < int(pitch); x++, n++)
                    bad += At(x, y, pitch, l) != (At(x & ~31, y & ~31, pitch, l) | At(x & 31, y & 31, pitch, l));
    std::printf("%ld places, %ld differ\n", n, bad); return bad != 0;
}
