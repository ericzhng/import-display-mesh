#include "WaveKernels.h"
#include "CudaCheck.h"

#include <cuda_runtime.h>

namespace meshviewer
{
    namespace
    {
        constexpr float kTwoPi = 6.28318530718f;

        __global__ void waveDeform(const float3 *__restrict__ restPositions,
                                   const float3 *__restrict__ restNormals,
                                   float3 *__restrict__ positions,
                                   uint32_t vertexCount,
                                   WaveParams params,
                                   float time)
        {
            const uint32_t i = blockIdx.x * blockDim.x + threadIdx.x;
            if (i >= vertexCount)
            {
                return;
            }
            const float3 p = restPositions[i];
            const float3 n = restNormals[i];
            const float distanceAlong = p.x * params.direction.x + p.y * params.direction.y + p.z * params.direction.z;
            const float phase = kTwoPi * (distanceAlong / params.wavelength - params.frequency * time);
            const float offset = params.amplitude * __sinf(phase);
            positions[i] = make_float3(p.x + n.x * offset, p.y + n.y * offset, p.z + n.z * offset);
        }
    } // namespace

    void launchWaveDeform(const DeviceMeshView &mesh, const WaveParams &params, float time, cudaStream_t stream)
    {
        if (mesh.vertexCount == 0 || params.wavelength <= 0.0f)
        {
            return;
        }
        constexpr unsigned int blockSize = 256;
        const unsigned int gridSize = (mesh.vertexCount + blockSize - 1) / blockSize;
        waveDeform<<<gridSize, blockSize, 0, stream>>>(mesh.restPositions, mesh.restNormals, mesh.positions,
                                                         mesh.vertexCount, params, time);
        CUDA_CHECK_LAUNCH();
    }
} // namespace meshviewer
