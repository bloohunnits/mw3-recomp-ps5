// 32 numbers' Fourier transform, two at a time (xy and zw). way: -1 there, 1 back. Eights, a turn, fours.
const float kPi = 3.14159265358979;
vec4 Turn(vec4 v, vec2 w) { return vec4(v.x * w.x - v.y * w.y, v.x * w.y + v.y * w.x, v.z * w.x - v.w * w.y, v.z * w.y + v.w * w.x); }
vec4 Quarter(vec4 v, float way) { return vec4(-v.y, v.x, -v.w, v.z) * way; }
void Four(inout vec4 a, inout vec4 b, inout vec4 c, inout vec4 d, float way)
{
    const vec4 p = a + c, q = a - c, r = b + d, s = Quarter(b - d, way); a = p + r; b = q + s; c = p - r; d = q - s;
}
void Fourier(inout vec4 v[32], float way)
{
    const float h = 0.70710678118;
    [[unroll]] for (uint n = 0; n < 4; n++)
    {
        vec4 a0 = v[n], a1 = v[n + 8], a2 = v[n + 16], a3 = v[n + 24], b0 = v[n + 4], b1 = v[n + 12], b2 = v[n + 20], b3 = v[n + 28];
        Four(a0, a1, a2, a3, way); Four(b0, b1, b2, b3, way);
        b1 = Turn(b1, vec2(h, h * way)); b2 = Quarter(b2, way); b3 = Turn(b3, vec2(-h, h * way));
        v[n] = a0 + b0; v[n + 4] = a1 + b1; v[n + 8] = a2 + b2; v[n + 12] = a3 + b3; v[n + 16] = a0 - b0; v[n + 20] = a1 - b1; v[n + 24] = a2 - b2; v[n + 28] = a3 - b3;
    }
    vec4 o[32];
    [[unroll]] for (uint k = 0; k < 8; k++)
    {
        vec4 a = v[k * 4], b = v[k * 4 + 1], c = v[k * 4 + 2], d = v[k * 4 + 3];
        if (k > 0) { const float t = way * 2.0 * kPi / 32.0 * float(k); b = Turn(b, vec2(cos(t), sin(t))); c = Turn(c, vec2(cos(2.0 * t), sin(2.0 * t))); d = Turn(d, vec2(cos(3.0 * t), sin(3.0 * t))); }
        Four(a, b, c, d, way); o[k] = a; o[k + 8] = b; o[k + 16] = c; o[k + 24] = d;
    }
    v = o;
}
