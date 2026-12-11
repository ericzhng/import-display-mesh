#pragma once

#include "LaunchParams.h"
#include "cuda/DeviceMesh.h"

#include <cuda_runtime_api.h>
#include <optix_types.h>

#include <filesystem>
#include <span>
#include <vector>

namespace meshviewer::optix
{
    // CUDA/OptiX half of the ray-traced view; knows nothing about OpenGL.
    //
    // Owns the OptiX device context, the pipeline built from
    // ptx/RayPrograms.ptx, the shader binding table and one geometry
    // acceleration structure (GAS) holding every mesh of the model.
    //
    // The GAS is built from the OpenGL vertex and index buffers while they
    // are mapped into CUDA. It is rebuilt when the model changes and refit
    // (a fast update that keeps the BVH topology) when only vertex positions
    // move, which is what a simulation does every frame.
    //
    // All methods throw std::runtime_error on CUDA or OptiX errors.
    class OptixTracer
    {
    public:
        // Uses the CUDA context that is current on the calling thread.
        explicit OptixTracer(const std::filesystem::path &ptxFile);
        ~OptixTracer();

        OptixTracer(const OptixTracer &) = delete;
        OptixTracer &operator=(const OptixTracer &) = delete;

        enum class GeometryUpdate
        {
            None,   // Same vertex data: only refresh the buffer pointers in the SBT
            Refit,  // Vertices moved: update the existing BVH
            Rebuild // New model or degraded BVH: build from scratch
        };

        // Must be called every frame from inside CudaInteropHost::withMappedMeshes,
        // before launch(), because the mapped pointers may change between maps.
        void updateGeometry(std::span<const DeviceMeshView> meshes, GeometryUpdate update, cudaStream_t stream);
        void clearGeometry();
        bool hasGeometry() const { return m_traversable != 0; }

        // Traces width x height samples. Fills params.traversable.
        void launch(LaunchParams &params, cudaStream_t stream);

    private:
        void createContext();
        void createPipeline(const std::filesystem::path &ptxFile);
        void createStaticSbtRecords();
        void buildAccel(std::span<const DeviceMeshView> meshes, bool rebuild, cudaStream_t stream);
        void writeHitGroupRecords(std::span<const DeviceMeshView> meshes, cudaStream_t stream);
        void release();

        OptixDeviceContext m_context = nullptr;
        OptixModule m_module = nullptr;
        OptixProgramGroup m_raygenGroup = nullptr;
        OptixProgramGroup m_missGroups[RAY_TYPE_COUNT] = {};
        OptixProgramGroup m_hitGroup = nullptr;
        OptixPipeline m_pipeline = nullptr;

        // Shader binding table
        OptixShaderBindingTable m_sbt{};
        CUdeviceptr m_raygenRecord = 0;
        CUdeviceptr m_missRecords = 0;
        CUdeviceptr m_hitRecords = 0;
        size_t m_hitRecordCapacity = 0;
        std::vector<unsigned char> m_hitRecordStaging;

        // Acceleration structure
        OptixTraversableHandle m_traversable = 0;
        CUdeviceptr m_gasBuffer = 0;
        size_t m_gasBufferSize = 0;
        CUdeviceptr m_tempBuffer = 0;
        size_t m_tempBufferSize = 0;
        size_t m_builtMeshCount = 0;
        std::vector<size_t> m_meshIndices;               // Meshes that have triangles, in build-input order
        std::vector<CUdeviceptr> m_vertexBufferPointers; // One per build input; OptiX reads them by address

        CUdeviceptr m_launchParams = 0;
    };
} // namespace meshviewer::optix
