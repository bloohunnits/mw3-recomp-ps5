#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_control_flow_attributes : require
#define V f16vec4
// Every picture of features lies in F: slices of four channels, each W x H with a border of eight zeros, which is the network's padding.
layout(std430, binding = 0) buffer Features { V F[]; };
layout(std430, binding = 1) readonly buffer Weights { V P[]; };
layout(std430, binding = 2) buffer Sums { vec4 S[]; };
layout(push_constant) uniform Push { uint W, H, in_, out_, weights, bias, extra, gap; };
const uint B = 8;
uint At(uint base, uint slice, int x, int y) { return base + (slice * (H + 2 * B) + uint(y + int(B))) * (W + 2 * B) + uint(x + int(B)); }
V Times(uint m, V v) { return P[m] * v.x + P[m + 1] * v.y + P[m + 2] * v.z + P[m + 3] * v.w; }
