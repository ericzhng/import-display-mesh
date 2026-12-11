#include "MeshKernels.h"
#include "CudaCheck.h"

#include <cuda_runtime.h>

namespace meshviewer
{
    namespace
    {
        constexpr unsigned int kBlockSize = 256;

        unsigned int gridSize(uint32_t count)
        {
            return (count + kBlockSize - 1) / kBlockSize;
        }

        __device__ inline float3 sub(float3 a, float3 b)
        {
            return make_float3(a.x - b.x, a.y - b.y, a.z - b.z);
        }

        __device__ inline float3 cross(float3 a, float3 b)
        {
            return make_float3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
        }

        __device__ inline void atomicAdd3(float3 *target, float3 value)
        {
            atomicAdd(&target->x, value.x);
            atomicAdd(&target->y, value.y);
            atomicAdd(&target->z, value.z);
        }

        // One thread per triangle: adds the unnormalized face normal (its
        // length is twice the triangle area) to each of the three vertices.
        __global__ void accumulateFaceNormals(const float3 *__restrict__ positions,
                                              const uint32_t *__restrict__ indices,
                                              uint32_t triangleCount,
                                              float3 *normals)
        {
            const uint32_t t = blockIdx.x * blockDim.x + threadIdx.x;
            if (t >= triangleCount)
            {
                return;
            }
            const uint32_t i0 = indices[3 * t + 0];
            const uint32_t i1 = indices[3 * t + 1];
            const uint32_t i2 = indices[3 * t + 2];
            const float3 p0 = positions[i0];
            const float3 faceNormal = cross(sub(positions[i1], p0), sub(positions[i2], p0));
            atomicAdd3(&normals[i0], faceNormal);
            atomicAdd3(&normals[i1], faceNormal);
            atomicAdd3(&normals[i2], faceNormal);
        }

        __global__ void normalizeNormals(float3 *normals, uint32_t vertexCount)
        {
            const uint32_t i = blockIdx.x * blockDim.x + threadIdx.x;
            if (i >= vertexCount)
            {
                return;
            }
            const float3 n = normals[i];
            const float lengthSq = n.x * n.x + n.y * n.y + n.z * n.z;
            if (lengthSq > 1e-30f)
            {
                const float inv = rsqrtf(lengthSq);
                normals[i] = make_float3(n.x * inv, n.y * inv, n.z * inv);
            }
            else
            {
                normals[i] = make_float3(0.0f, 0.0f, 1.0f); // Vertex not used by any triangle
            }
        }
    } // namespace

    void launchRecomputeNormals(const DeviceMeshView &mesh, cudaStream_t stream)
    {
        if (mesh.vertexCount == 0 || mesh.indexCount < 3)
        {
            return;
        }
        const uint32_t triangleCount = mesh.indexCount / 3;

        CUDA_CHECK(cudaMemsetAsync(mesh.normals, 0, sizeof(float3) * mesh.vertexCount, stream));
        accumulateFaceNormals<<<gridSize(triangleCount), kBlockSize, 0, stream>>>(
            mesh.positions, mesh.indices, triangleCount, mesh.normals);
        CUDA_CHECK_LAUNCH();
        normalizeNormals<<<gridSize(mesh.vertexCount), kBlockSize, 0, stream>>>(mesh.normals, mesh.vertexCount);
        CUDA_CHECK_LAUNCH();
    }

    void copyRestPose(const DeviceMeshView &mesh, cudaStream_t stream)
    {
        const size_t bytes = sizeof(float3) * mesh.vertexCount;
        CUDA_CHECK(cudaMemcpyAsync(mesh.positions, mesh.restPositions, bytes, cudaMemcpyDeviceToDevice, stream));
        CUDA_CHECK(cudaMemcpyAsync(mesh.normals, mesh.restNormals, bytes, cudaMemcpyDeviceToDevice, stream));
    }
} // namespace meshviewer
