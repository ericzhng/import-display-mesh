#pragma once

// Data shared between the host (OptixTracer / RayTracedView) and the OptiX
// device programs in device/RayPrograms.cu. Plain structs only: both sides
// must agree on the layout, so keep host-only types out of this header.

#include <optix_types.h>  // OptixTraversableHandle
#include <vector_types.h> // float3, float4

#include <cstdint>

namespace meshviewer::optix
{
    // Two ray types share one hit group (the shadow ray disables the closest
    // hit program); they differ only in their miss program.
    enum RayType : uint32_t
    {
        RAY_TYPE_RADIANCE = 0,
        RAY_TYPE_OCCLUSION = 1,
        RAY_TYPE_COUNT = 2,
    };

    // Directional light, given in world space (the host converts the
    // camera-relative studio lights of the raster shader).
    struct DirectionalLight
    {
        float3 direction; // Unit vector pointing towards the light
        float3 diffuse;
        float3 specular;
    };

    constexpr int kLightCount = 4; // Same rig as shaders/shader.fs; light 0 is the key light

    struct LaunchParams
    {
        // Outputs, all width * height, row 0 at the bottom (OpenGL convention).
        float4 *accumulation; // Running average of premultiplied RGBA (linear)
        float *firstHitDepth; // Window-space depth of the unjittered first sample
        float4 *colorOut;     // Mapped OpenGL pixel buffer, premultiplied RGBA (linear)
        float *depthOut;      // Mapped OpenGL pixel buffer, window-space depth in [0, 1]
        // Denoiser guide layers, written with the first (unjittered) sample.
        float4 *albedo; // Surface base color; 0 where the ray missed
        float4 *normal; // View-space shading normal (x right, y up, z towards the camera)
        uint32_t width;
        uint32_t height;
        uint32_t frameIndex; // 0 restarts accumulation

        OptixTraversableHandle traversable;

        // Camera: rows of inverse(projection * view) to turn NDC into world
        // rays, and rows of (projection * view) to compute OpenGL depth.
        float4 inverseViewProjection[4];
        float4 viewProjection[4];
        float4 worldToViewRotation[3]; // Rows of the view matrix rotation (w = 0)

        DirectionalLight lights[kLightCount];
        float3 baseColor; // Linear RGB
        float ambientStrength;
        int lightingEnabled;
        int shadowsEnabled;
        int ambientOcclusionEnabled;
        float ambientOcclusionRadius; // World units
        float rayEpsilon;             // World-space offset for secondary rays
    };

    // Shader binding table payload of each hit group record (one per mesh).
    // Points into the mapped OpenGL buffers, so it is refreshed every frame.
    struct HitGroupData
    {
        const float3 *positions;
        const float3 *normals;
        const uint32_t *indices; // Triangle list, 3 per triangle
    };
} // namespace meshviewer::optix
