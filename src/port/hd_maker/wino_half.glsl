#define HF(x) float16_t(x)
void IntoHalf(inout V v[36], uint a, uint s)
{
    const V d0 = v[a + 0 * s], d1 = v[a + 1 * s], d2 = v[a + 2 * s], d3 = v[a + 3 * s], d4 = v[a + 4 * s], d5 = v[a + 5 * s];
    v[a + 0 * s] = HF(0.4) * d0 - d2 + HF(0.4) * d4;
    v[a + 1 * s] = HF(0.707106781) * d1 + d2 + HF(-0.353553391) * d3 + HF(-0.5) * d4;
    v[a + 2 * s] = HF(-0.707106781) * d1 + d2 + HF(0.353553391) * d3 + HF(-0.5) * d4;
    v[a + 3 * s] = HF(-0.5) * d1 + HF(-0.353553391) * d2 + d3 + HF(0.707106781) * d4;
    v[a + 4 * s] = HF(0.5) * d1 + HF(-0.353553391) * d2 - d3 + HF(0.707106781) * d4;
    v[a + 5 * s] = HF(0.4) * d1 - d3 + HF(0.4) * d5;
}
void BackHalf(inout V v[36], uint a, uint s)
{
    const V d0 = v[a + 0 * s], d1 = v[a + 1 * s], d2 = v[a + 2 * s], d3 = v[a + 3 * s], d4 = v[a + 4 * s], d5 = v[a + 5 * s];
    v[a + 0 * s] = d0 + d1 + d2 + d3 + d4;
    v[a + 1 * s] = HF(0.707106781) * d1 + HF(-0.707106781) * d2 + HF(1.41421356) * d3 + HF(-1.41421356) * d4;
    v[a + 2 * s] = HF(0.5) * d1 + HF(0.5) * d2 + HF(2) * d3 + HF(2) * d4;
    v[a + 3 * s] = HF(0.353553391) * d1 + HF(-0.353553391) * d2 + HF(2.82842712) * d3 + HF(-2.82842712) * d4 + d5;
}
