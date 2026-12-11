#pragma once

// Plain data shared between host code and CUDA kernels. Safe to include from
// .cu and .cpp files.

#include <cstdint>
#include <vector_types.h> // float3

namespace meshviewer
{
    // Device-side view of one mesh of the loaded model.
    //
    // positions/normals/indices point straight into the OpenGL buffers that the
    // viewer draws from (mapped through CUDA-OpenGL interop), so whatever a
    // kernel writes here is what the next frame renders. No host copy is made.
    //
    // The mapped pointers are only valid during the call that received the
    // view (ISimulation::onModelLoaded / step / reset). Do not store them.
    // restPositions/restNormals are owned by the viewer and stay valid until
    // the model is unloaded.
    struct DeviceMeshView
    {
        float3 *positions;           // [vertexCount] read/write, drawn by OpenGL
        float3 *normals;             // [vertexCount] read/write, drawn by OpenGL
        const uint32_t *indices;     // [indexCount] triangle list, read-only
        const float3 *restPositions; // [vertexCount] positions as loaded
        const float3 *restNormals;   // [vertexCount] normals as loaded
        uint32_t vertexCount;
        uint32_t indexCount; // 3 * triangle count
    };

    // Whole-model information passed when a model is (re)loaded.
    struct ModelInfo
    {
        float3 boundsMin; // axis-aligned bounds of the rest pose
        float3 boundsMax;
    };
} // namespace meshviewer
