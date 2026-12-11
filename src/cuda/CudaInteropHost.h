#pragma once

#include "DeviceMesh.h"
#include "ISimulation.h"

#include <cuda_runtime_api.h>

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

class Model;

namespace meshviewer
{
    // Owns the CUDA side of CUDA-OpenGL interop for the loaded model.
    //
    // - Selects the CUDA device that drives the current OpenGL context.
    // - Registers each mesh's position, normal and index buffers once per model.
    // - Every frame: maps them, runs the ISimulation on a CUDA stream,
    //   optionally recomputes normals, and unmaps. Unmapping orders the CUDA
    //   work before the OpenGL draw calls that follow.
    //
    // Must be created and destroyed while the OpenGL context is current, and
    // detachModel() must run before the model's GL buffers are deleted.
    class CudaInteropHost
    {
    public:
        CudaInteropHost();
        ~CudaInteropHost();

        CudaInteropHost(const CudaInteropHost &) = delete;
        CudaInteropHost &operator=(const CudaInteropHost &) = delete;

        // False if no CUDA device can share the OpenGL context (e.g. OpenGL is
        // running on an integrated GPU). statusMessage() explains why.
        bool isAvailable() const { return m_available; }
        const std::string &statusMessage() const { return m_status; }

        void setSimulation(std::unique_ptr<ISimulation> simulation);
        ISimulation *simulation() const { return m_simulation.get(); }

        void attachModel(Model &model);
        void detachModel();

        // Advances the simulation by the frame time (scaled by the UI speed).
        void update(float frameSeconds);

        void setRunning(bool running) { m_running = running; }
        bool isRunning() const { return m_running; }
        void stepOnce() { m_stepRequested = true; }
        void reset();

        // ImGui window with device info and playback controls.
        void drawUi(bool *open);

    private:
        struct MeshResources
        {
            cudaGraphicsResource_t positions = nullptr;
            cudaGraphicsResource_t normals = nullptr;
            cudaGraphicsResource_t indices = nullptr;
            float3 *restPositions = nullptr;
            float3 *restNormals = nullptr;
            uint32_t vertexCount = 0;
            uint32_t indexCount = 0;
        };

        using MeshCallback = std::function<void(std::span<const DeviceMeshView>)>;

        // Maps every registered buffer, calls fn with the device views, unmaps.
        void withMappedMeshes(const MeshCallback &fn);
        void notifyModelLoaded();
        void fail(const std::string &what);

        bool m_available = false;
        std::string m_status;
        std::string m_deviceName;
        int m_device = -1;
        cudaStream_t m_stream = nullptr;
        cudaEvent_t m_stepStart = nullptr;
        cudaEvent_t m_stepStop = nullptr;
        bool m_timingPending = false;
        float m_lastStepMs = 0.0f;

        std::unique_ptr<ISimulation> m_simulation;
        std::vector<MeshResources> m_meshes;
        ModelInfo m_modelInfo{};

        bool m_running = false;
        bool m_stepRequested = false;
        float m_time = 0.0f;
        float m_timeScale = 1.0f;
        std::string m_lastError;
    };
} // namespace meshviewer
