// OptiX device programs for the ray-traced view.
//
// Compiled to PTX (see MeshViewerOptixPrograms in CMakeLists.txt) and loaded
// at runtime from ptx/ next to the executable.
//
// One launch = one sample per pixel. The ray generation program shades the
// primary hit with the same four-light studio rig as shaders/shader.fs, adds
// a hard shadow for the key light and one ambient-occlusion ray, and blends
// the sample into an accumulation buffer, so the image converges over frames
// while the camera and geometry are still.

#include <optix.h>

#include "../LaunchParams.h"
#include "VecMath.h"

using namespace meshviewer::optix;

extern "C"
{
    __constant__ LaunchParams params;
}

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

    // --- Random numbers -----------------------------------------------------

    // Tiny Encryption Algorithm: decorrelates the per-pixel/per-frame seed.
    __forceinline__ __device__ uint32_t tea(uint32_t v0, uint32_t v1)
    {
        uint32_t s0 = 0;
        for (int n = 0; n < 4; ++n)
        {
            s0 += 0x9e3779b9u;
            v0 += ((v1 << 4) + 0xa341316cu) ^ (v1 + s0) ^ ((v1 >> 5) + 0xc8013ea4u);
            v1 += ((v0 << 4) + 0xad90777du) ^ (v0 + s0) ^ ((v0 >> 5) + 0x7e95761eu);
        }
        return v0;
    }

    // Uniform float in [0, 1).
    __forceinline__ __device__ float rnd(uint32_t &state)
    {
        state = 1664525u * state + 1013904223u;
        return static_cast<float>(state & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    }

    // Cosine-weighted direction in the hemisphere around unit vector n.
    __forceinline__ __device__ float3 sampleHemisphere(float3 n, float u1, float u2)
    {
        const float r = sqrtf(u1);
        const float phi = 2.0f * kPi * u2;
        const float3 local = make_float3(r * cosf(phi), r * sinf(phi), sqrtf(fmaxf(0.0f, 1.0f - u1)));

        // Orthonormal basis around n (Duff et al. 2017).
        const float sign = copysignf(1.0f, n.z);
        const float a = -1.0f / (sign + n.z);
        const float b = n.x * n.y * a;
        const float3 t = make_float3(1.0f + sign * n.x * n.x * a, sign * b, -sign * n.x);
        const float3 bt = make_float3(b, sign + n.y * n.y * a, -n.y);
        return normalize(t * local.x + bt * local.y + n * local.z);
    }

    // --- Tracing helpers ------------------------------------------------------

    struct Hit
    {
        float t;               // Negative on a miss
        float3 shadingNormal;  // Interpolated vertex normal (unnormalized ok)
        float3 geometricNormal; // Face normal
    };

    __forceinline__ __device__ Hit traceRadiance(float3 origin, float3 direction, float tmin, float tmax)
    {
        uint32_t p0 = __float_as_uint(-1.0f), p1 = 0, p2 = 0, p3 = 0, p4 = 0, p5 = 0, p6 = 0;
        optixTrace(params.traversable, origin, direction, tmin, tmax, 0.0f, OptixVisibilityMask(255),
                   OPTIX_RAY_FLAG_DISABLE_ANYHIT,
                   0, // SBT offset: both ray types share the per-mesh hit group
                   1, // SBT stride
                   RAY_TYPE_RADIANCE, p0, p1, p2, p3, p4, p5, p6);
        Hit hit;
        hit.t = __uint_as_float(p0);
        hit.shadingNormal = make_float3(__uint_as_float(p1), __uint_as_float(p2), __uint_as_float(p3));
        hit.geometricNormal = make_float3(__uint_as_float(p4), __uint_as_float(p5), __uint_as_float(p6));
        return hit;
    }

    // True if nothing blocks the segment [tmin, tmax] along the ray.
    __forceinline__ __device__ bool traceVisible(float3 origin, float3 direction, float tmin, float tmax)
    {
        uint32_t visible = 0; // Set to 1 by __miss__occlusion
        optixTrace(params.traversable, origin, direction, tmin, tmax, 0.0f, OptixVisibilityMask(255),
                   OPTIX_RAY_FLAG_DISABLE_ANYHIT | OPTIX_RAY_FLAG_TERMINATE_ON_FIRST_HIT |
                       OPTIX_RAY_FLAG_DISABLE_CLOSESTHIT,
                   0, 1, RAY_TYPE_OCCLUSION, visible);
        return visible != 0;
    }

    __forceinline__ __device__ float3 transformPoint(const float4 rows[4], float3 p, float &w)
    {
        w = dot4(rows[3], p);
        return make_float3(dot4(rows[0], p), dot4(rows[1], p), dot4(rows[2], p));
    }

    __forceinline__ __device__ float3 acesFilm(float3 x)
    {
        const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
        const float3 num = x * (x * a + make_float3(b, b, b));
        const float3 den = x * (x * c + make_float3(d, d, d)) + make_float3(e, e, e);
        const float3 r = num / den;
        return make_float3(__saturatef(r.x), __saturatef(r.y), __saturatef(r.z));
    }

    // Same lighting model as shaders/shader.fs, plus key-light shadow and AO.
    __forceinline__ __device__ float3 shade(float3 position, float3 normal, float3 geometricNormal,
                                            float3 viewDir, uint32_t &seed)
    {
        const float3 base = params.baseColor;
        if (!params.lightingEnabled)
        {
            return base;
        }

        const float3 origin = position + geometricNormal * params.rayEpsilon;

        // Ambient occlusion: one cosine-weighted ray per frame; accumulation
        // averages them. Darkens the ambient and fill lights, not the key light.
        float occlusion = 1.0f;
        if (params.ambientOcclusionEnabled && params.ambientOcclusionRadius > 0.0f)
        {
            const float u1 = rnd(seed);
            const float u2 = rnd(seed);
            const float3 dir = sampleHemisphere(normal, u1, u2);
            occlusion = (dot(dir, geometricNormal) > 0.0f &&
                         traceVisible(origin, dir, 0.0f, params.ambientOcclusionRadius))
                            ? 1.0f
                            : 0.0f;
        }

        constexpr float shininess = 32.0f;
        float3 diffuse = make_float3(0.0f, 0.0f, 0.0f);
        float3 specular = make_float3(0.0f, 0.0f, 0.0f);
        for (int i = 0; i < kLightCount; ++i)
        {
            const DirectionalLight &light = params.lights[i];
            const float nDotL = fmaxf(dot(normal, light.direction), 0.0f);
            if (nDotL <= 0.0f)
            {
                continue;
            }
            float visibility = (i == 0) ? 1.0f : occlusion;
            if (i == 0 && params.shadowsEnabled)
            {
                visibility = traceVisible(origin, light.direction, 0.0f, 1e16f) ? 1.0f : 0.0f;
            }
            const float3 halfVector = normalize(light.direction + viewDir);
            const float spec = powf(fmaxf(dot(normal, halfVector), 0.0f), shininess);
            diffuse += light.diffuse * (nDotL * visibility);
            specular += light.specular * (spec * visibility);
        }

        const float3 ambient = base * (params.ambientStrength * occlusion);
        return acesFilm((ambient + diffuse) * base + specular);
    }
} // namespace

extern "C" __global__ void __raygen__render()
{
    const uint3 idx = optixGetLaunchIndex();
    const uint32_t pixel = idx.y * params.width + idx.x;
    uint32_t seed = tea(pixel, params.frameIndex);

    // The first sample goes through the pixel centre so its depth matches the
    // rasterized grid; later samples are jittered for anti-aliasing.
    float jx = 0.5f, jy = 0.5f;
    if (params.frameIndex > 0)
    {
        jx = rnd(seed);
        jy = rnd(seed);
    }
    const float ndcX = 2.0f * (static_cast<float>(idx.x) + jx) / static_cast<float>(params.width) - 1.0f;
    const float ndcY = 2.0f * (static_cast<float>(idx.y) + jy) / static_cast<float>(params.height) - 1.0f;

    // Unproject the near and far plane points: works for perspective and
    // orthographic projections and clips exactly like the rasterizer.
    float wNear, wFar;
    float3 nearPoint = transformPoint(params.inverseViewProjection, make_float3(ndcX, ndcY, -1.0f), wNear);
    float3 farPoint = transformPoint(params.inverseViewProjection, make_float3(ndcX, ndcY, 1.0f), wFar);
    nearPoint = nearPoint * (1.0f / wNear);
    farPoint = farPoint * (1.0f / wFar);
    const float3 segment = farPoint - nearPoint;
    const float segmentLength = length(segment);
    const float3 direction = segment * (1.0f / segmentLength);

    float4 sample = make_float4(0.0f, 0.0f, 0.0f, 0.0f); // Premultiplied: misses are transparent
    float depth = 1.0f;
    float4 albedo = make_float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 viewNormal = make_float4(0.0f, 0.0f, 0.0f, 0.0f);

    const Hit hit = traceRadiance(nearPoint, direction, 0.0f, segmentLength);
    if (hit.t >= 0.0f)
    {
        const float3 position = nearPoint + direction * hit.t;

        // Two-sided shading: face both normals towards the viewer.
        float3 ng = normalize(hit.geometricNormal);
        if (dot(ng, direction) > 0.0f)
        {
            ng = -ng;
        }
        float3 ns = normalize(hit.shadingNormal);
        if (dot(ns, ng) < 0.0f)
        {
            ns = -ns;
        }

        const float3 color = shade(position, ns, ng, -direction, seed);
        sample = make_float4(color.x, color.y, color.z, 1.0f);

        float w;
        const float3 clip = transformPoint(params.viewProjection, position, w);
        depth = __saturatef(0.5f * (clip.z / w) + 0.5f);

        albedo = make_float4(params.baseColor.x, params.baseColor.y, params.baseColor.z, 1.0f);
        viewNormal = make_float4(dot3(params.worldToViewRotation[0], ns), dot3(params.worldToViewRotation[1], ns),
                                 dot3(params.worldToViewRotation[2], ns), 0.0f);
    }

    float4 accumulated = sample;
    if (params.frameIndex > 0)
    {
        accumulated = lerp(params.accumulation[pixel], sample, 1.0f / static_cast<float>(params.frameIndex + 1));
    }
    else
    {
        params.firstHitDepth[pixel] = depth;
        params.albedo[pixel] = albedo;
        params.normal[pixel] = viewNormal;
    }
    params.accumulation[pixel] = accumulated;
    params.colorOut[pixel] = accumulated;
    params.depthOut[pixel] = params.firstHitDepth[pixel];
}

extern "C" __global__ void __miss__radiance()
{
    optixSetPayload_0(__float_as_uint(-1.0f));
}

extern "C" __global__ void __miss__occlusion()
{
    optixSetPayload_0(1u);
}

extern "C" __global__ void __closesthit__radiance()
{
    const HitGroupData &data = *reinterpret_cast<const HitGroupData *>(optixGetSbtDataPointer());
    const uint32_t triangle = optixGetPrimitiveIndex();
    const uint32_t i0 = data.indices[3 * triangle + 0];
    const uint32_t i1 = data.indices[3 * triangle + 1];
    const uint32_t i2 = data.indices[3 * triangle + 2];

    const float3 p0 = data.positions[i0];
    const float3 geometricNormal = cross(data.positions[i1] - p0, data.positions[i2] - p0);

    const float2 bary = optixGetTriangleBarycentrics();
    float3 shadingNormal = data.normals[i0] * (1.0f - bary.x - bary.y) + data.normals[i1] * bary.x +
                           data.normals[i2] * bary.y;
    if (dot(shadingNormal, shadingNormal) < 1e-20f)
    {
        shadingNormal = geometricNormal; // Degenerate or missing vertex normals
    }

    optixSetPayload_0(__float_as_uint(optixGetRayTmax()));
    optixSetPayload_1(__float_as_uint(shadingNormal.x));
    optixSetPayload_2(__float_as_uint(shadingNormal.y));
    optixSetPayload_3(__float_as_uint(shadingNormal.z));
    optixSetPayload_4(__float_as_uint(geometricNormal.x));
    optixSetPayload_5(__float_as_uint(geometricNormal.y));
    optixSetPayload_6(__float_as_uint(geometricNormal.z));
}
