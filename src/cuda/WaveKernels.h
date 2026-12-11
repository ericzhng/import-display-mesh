#pragma once

#include "DeviceMesh.h"

#include <cuda_runtime_api.h>

namespace meshviewer
{
    struct WaveParams
    {
        float3 direction; // unit vector the wave travels along
        float amplitude;  // world units
        float wavelength; // world units
        float frequency;  // waves per second
    };

    // positions[i] = restPositions[i] + restNormals[i] * amplitude * sin(phase)
    void launchWaveDeform(const DeviceMeshView &mesh, const WaveParams &params, float time, cudaStream_t stream);
} // namespace meshviewer
