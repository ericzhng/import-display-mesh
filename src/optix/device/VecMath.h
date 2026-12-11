#pragma once

// Minimal float3/float4 helpers for the OptiX device programs.

#include <vector_functions.h> // make_float3, make_float4
#include <vector_types.h>

#define MV_DEVICE __forceinline__ __device__

MV_DEVICE float3 operator+(float3 a, float3 b) { return make_float3(a.x + b.x, a.y + b.y, a.z + b.z); }
MV_DEVICE float3 operator-(float3 a, float3 b) { return make_float3(a.x - b.x, a.y - b.y, a.z - b.z); }
MV_DEVICE float3 operator-(float3 a) { return make_float3(-a.x, -a.y, -a.z); }
MV_DEVICE float3 operator*(float3 a, float3 b) { return make_float3(a.x * b.x, a.y * b.y, a.z * b.z); }
MV_DEVICE float3 operator*(float3 a, float s) { return make_float3(a.x * s, a.y * s, a.z * s); }
MV_DEVICE float3 operator*(float s, float3 a) { return a * s; }
MV_DEVICE float3 operator/(float3 a, float3 b) { return make_float3(a.x / b.x, a.y / b.y, a.z / b.z); }
MV_DEVICE float3 &operator+=(float3 &a, float3 b)
{
    a = a + b;
    return a;
}

MV_DEVICE float dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
MV_DEVICE float3 cross(float3 a, float3 b)
{
    return make_float3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
MV_DEVICE float length(float3 a) { return sqrtf(dot(a, a)); }
MV_DEVICE float3 normalize(float3 a) { return a * rsqrtf(fmaxf(dot(a, a), 1e-30f)); }

MV_DEVICE float dot4(float4 row, float3 p) { return row.x * p.x + row.y * p.y + row.z * p.z + row.w; }
MV_DEVICE float dot3(float4 row, float3 v) { return row.x * v.x + row.y * v.y + row.z * v.z; }

MV_DEVICE float4 lerp(float4 a, float4 b, float t)
{
    return make_float4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}
