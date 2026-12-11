// glad must come before cuda_gl_interop.h so the GL declarations come from
// glad and the system <GL/gl.h> is skipped.
#include <glad/glad.h>

#include "CudaInteropHost.h"
#include "CudaCheck.h"
#include "MeshKernels.h"
#include "Model.h"

#include <cuda_gl_interop.h>
#include <cuda_runtime.h> // Typed cudaMalloc overload and make_float3

#include "imgui.h"

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>

namespace meshviewer
{
    namespace
    {
        cudaGraphicsResource_t registerBuffer(GLuint buffer, unsigned int flags)
        {
            cudaGraphicsResource_t resource = nullptr;
            CUDA_CHECK(cudaGraphicsGLRegisterBuffer(&resource, buffer, flags));
            return resource;
        }

        template <typename T>
        T *mappedPointer(cudaGraphicsResource_t resource)
        {
            void *ptr = nullptr;
            size_t size = 0;
            CUDA_CHECK(cudaGraphicsResourceGetMappedPointer(&ptr, &size, resource));
            return static_cast<T *>(ptr);
        }

        void unregisterAndFree(cudaGraphicsResource_t &resource)
        {
            if (resource)
            {
                cudaGraphicsUnregisterResource(resource); // Ignore errors during teardown
                resource = nullptr;
            }
        }

        template <typename T>
        void freeDevice(T *&ptr)
        {
            if (ptr)
            {
                cudaFree(ptr);
                ptr = nullptr;
            }
        }
    } // namespace

    CudaInteropHost::CudaInteropHost()
    {
        // Ask the driver which CUDA devices back the current OpenGL context.
        // On hybrid-GPU laptops OpenGL may run on the integrated GPU, in which
        // case no CUDA device can share its buffers.
        unsigned int glDeviceCount = 0;
        std::array<int, 8> glDevices{};
        const cudaError_t result = cudaGLGetDevices(&glDeviceCount, glDevices.data(),
                                                    static_cast<unsigned int>(glDevices.size()),
                                                    cudaGLDeviceListAll);
        if (result != cudaSuccess || glDeviceCount == 0)
        {
            cudaGetLastError(); // Clear the sticky error state
            m_status = std::string("No CUDA device shares the OpenGL context (") +
                       (result != cudaSuccess ? cudaGetErrorString(result) : "OpenGL is not on an NVIDIA GPU") +
                       "). Run the viewer on the NVIDIA GPU.";
            std::cerr << "CUDA interop disabled: " << m_status << std::endl;
            return;
        }

        try
        {
            m_device = glDevices[0];
            CUDA_CHECK(cudaSetDevice(m_device));

            cudaDeviceProp props{};
            CUDA_CHECK(cudaGetDeviceProperties(&props, m_device));
            m_deviceName = props.name;

            CUDA_CHECK(cudaStreamCreateWithFlags(&m_stream, cudaStreamNonBlocking));
            CUDA_CHECK(cudaEventCreate(&m_stepStart));
            CUDA_CHECK(cudaEventCreate(&m_stepStop));

            m_available = true;
            m_status = "CUDA device " + std::to_string(m_device) + ": " + m_deviceName +
                       " (compute " + std::to_string(props.major) + "." + std::to_string(props.minor) + ")";
            std::cout << m_status << std::endl;
        }
        catch (const std::exception &e)
        {
            m_status = e.what();
            std::cerr << "CUDA interop disabled: " << m_status << std::endl;
        }
    }

    CudaInteropHost::~CudaInteropHost()
    {
        detachModel();
        m_simulation.reset(); // Let the simulation free its device memory first
        if (m_stepStart)
            cudaEventDestroy(m_stepStart);
        if (m_stepStop)
            cudaEventDestroy(m_stepStop);
        if (m_stream)
            cudaStreamDestroy(m_stream);
    }

    void CudaInteropHost::fail(const std::string &what)
    {
        m_lastError = what;
        m_running = false;
        std::cerr << "Simulation stopped: " << what << std::endl;
    }

    void CudaInteropHost::setSimulation(std::unique_ptr<ISimulation> simulation)
    {
        m_simulation = std::move(simulation);
        m_time = 0.0f;
        m_lastError.clear();
        if (m_simulation && !m_meshes.empty())
        {
            notifyModelLoaded();
        }
    }

    void CudaInteropHost::attachModel(Model &model)
    {
        detachModel();
        if (!m_available)
        {
            return;
        }

        try
        {
            for (const Mesh &mesh : model.getMeshes())
            {
                if (mesh.getVAO() == 0)
                {
                    continue; // Empty mesh without GL buffers
                }
                MeshResources res;
                res.vertexCount = static_cast<uint32_t>(mesh.getVertexCount());
                res.indexCount = static_cast<uint32_t>(mesh.getIndexCount());
                // Push before registering so detachModel() cleans up on failure.
                m_meshes.push_back(res);
                MeshResources &r = m_meshes.back();
                r.positions = registerBuffer(mesh.getPositionBuffer(), cudaGraphicsRegisterFlagsNone);
                r.normals = registerBuffer(mesh.getNormalBuffer(), cudaGraphicsRegisterFlagsNone);
                r.indices = registerBuffer(mesh.getIndexBuffer(), cudaGraphicsRegisterFlagsReadOnly);
                CUDA_CHECK(cudaMalloc(&r.restPositions, sizeof(float3) * r.vertexCount));
                CUDA_CHECK(cudaMalloc(&r.restNormals, sizeof(float3) * r.vertexCount));
            }

            const glm::vec3 bmin = model.GetBoundingBoxMin();
            const glm::vec3 bmax = model.GetBoundingBoxMax();
            m_modelInfo.boundsMin = make_float3(bmin.x, bmin.y, bmin.z);
            m_modelInfo.boundsMax = make_float3(bmax.x, bmax.y, bmax.z);

            // Snapshot the rest pose GPU-to-GPU from the freshly uploaded buffers.
            // restPositions/restNormals are const in the view, so copy from the
            // resource list directly.
            withMappedMeshes([this](std::span<const DeviceMeshView> views)
                             {
                for (size_t i = 0; i < views.size(); ++i)
                {
                    const size_t bytes = sizeof(float3) * views[i].vertexCount;
                    CUDA_CHECK(cudaMemcpyAsync(m_meshes[i].restPositions, views[i].positions, bytes,
                                               cudaMemcpyDeviceToDevice, m_stream));
                    CUDA_CHECK(cudaMemcpyAsync(m_meshes[i].restNormals, views[i].normals, bytes,
                                               cudaMemcpyDeviceToDevice, m_stream));
                } });

            m_time = 0.0f;
            m_lastError.clear();
            ++m_topologyVersion;
            ++m_geometryVersion;
            if (m_simulation)
            {
                notifyModelLoaded();
            }
        }
        catch (const std::exception &e)
        {
            detachModel();
            fail(std::string("Could not register the model with CUDA: ") + e.what());
        }
    }

    void CudaInteropHost::detachModel()
    {
        if (m_stream)
        {
            cudaStreamSynchronize(m_stream); // Finish work that uses these buffers
        }
        for (MeshResources &r : m_meshes)
        {
            unregisterAndFree(r.positions);
            unregisterAndFree(r.normals);
            unregisterAndFree(r.indices);
            freeDevice(r.restPositions);
            freeDevice(r.restNormals);
        }
        if (!m_meshes.empty())
        {
            ++m_topologyVersion;
            ++m_geometryVersion;
        }
        m_meshes.clear();
        m_timingPending = false;
    }

    void CudaInteropHost::notifyModelLoaded()
    {
        try
        {
            withMappedMeshes([this](std::span<const DeviceMeshView> views)
                             { m_simulation->onModelLoaded(views, m_modelInfo, m_stream); });
            ++m_geometryVersion;
        }
        catch (const std::exception &e)
        {
            fail(std::string("onModelLoaded failed: ") + e.what());
        }
    }

    void CudaInteropHost::withMappedMeshes(const MeshCallback &fn)
    {
        if (m_meshes.empty())
        {
            return;
        }

        std::vector<cudaGraphicsResource_t> resources;
        resources.reserve(m_meshes.size() * 3);
        for (const MeshResources &r : m_meshes)
        {
            resources.push_back(r.positions);
            resources.push_back(r.normals);
            resources.push_back(r.indices);
        }

        // One map call for all buffers; it waits for pending OpenGL work on them.
        CUDA_CHECK(cudaGraphicsMapResources(static_cast<int>(resources.size()), resources.data(), m_stream));

        // Unmap even if the callback throws, so OpenGL can use the buffers again.
        struct UnmapGuard
        {
            std::vector<cudaGraphicsResource_t> &resources;
            cudaStream_t stream;
            ~UnmapGuard()
            {
                cudaGraphicsUnmapResources(static_cast<int>(resources.size()), resources.data(), stream);
            }
        } guard{resources, m_stream};

        std::vector<DeviceMeshView> views;
        views.reserve(m_meshes.size());
        for (const MeshResources &r : m_meshes)
        {
            DeviceMeshView view{};
            view.positions = mappedPointer<float3>(r.positions);
            view.normals = mappedPointer<float3>(r.normals);
            view.indices = mappedPointer<const uint32_t>(r.indices);
            view.restPositions = r.restPositions;
            view.restNormals = r.restNormals;
            view.vertexCount = r.vertexCount;
            view.indexCount = r.indexCount;
            views.push_back(view);
        }

        fn(views);
    }

    void CudaInteropHost::update(float frameSeconds)
    {
        if (!m_available || !m_simulation || m_meshes.empty())
        {
            return;
        }

        // Read the GPU time of the previous step without stalling the CPU.
        if (m_timingPending && cudaEventQuery(m_stepStop) == cudaSuccess)
        {
            cudaEventElapsedTime(&m_lastStepMs, m_stepStart, m_stepStop);
            m_timingPending = false;
        }

        if (!m_running && !m_stepRequested)
        {
            return;
        }

        // Clamp long frames (window drags, breakpoints) so the simulation does
        // not jump; a single step uses a nominal 60 Hz frame.
        const float dt = m_stepRequested && !m_running
                             ? (1.0f / 60.0f) * m_timeScale
                             : std::min(frameSeconds, 1.0f / 30.0f) * m_timeScale;
        m_stepRequested = false;

        try
        {
            withMappedMeshes([this, dt](std::span<const DeviceMeshView> views)
                             {
                CUDA_CHECK(cudaEventRecord(m_stepStart, m_stream));
                m_simulation->step(m_time, dt, views, m_stream);
                if (m_simulation->wantsNormalRecompute())
                {
                    for (const DeviceMeshView &view : views)
                    {
                        launchRecomputeNormals(view, m_stream);
                    }
                }
                CUDA_CHECK(cudaEventRecord(m_stepStop, m_stream)); });
            m_timingPending = true;
            m_time += dt;
            ++m_geometryVersion;
        }
        catch (const std::exception &e)
        {
            fail(e.what());
        }
    }

    void CudaInteropHost::reset()
    {
        if (!m_available || m_meshes.empty())
        {
            return;
        }
        try
        {
            withMappedMeshes([this](std::span<const DeviceMeshView> views)
                             {
                for (const DeviceMeshView &view : views)
                {
                    copyRestPose(view, m_stream);
                }
                if (m_simulation)
                {
                    m_simulation->reset(views, m_stream);
                } });
            m_time = 0.0f;
            m_lastError.clear();
            ++m_geometryVersion;
        }
        catch (const std::exception &e)
        {
            fail(std::string("Reset failed: ") + e.what());
        }
    }

    void CudaInteropHost::drawUi(bool *open)
    {
        ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Simulation (CUDA)", open))
        {
            ImGui::End();
            return;
        }

        ImGui::TextWrapped("%s", m_status.c_str());
        if (!m_available)
        {
            ImGui::End();
            return;
        }

        ImGui::Separator();
        ImGui::Text("Simulation: %s", m_simulation ? m_simulation->name() : "(none installed)");
        ImGui::Text("Meshes: %zu", m_meshes.size());

        const bool canRun = m_simulation && !m_meshes.empty();
        ImGui::BeginDisabled(!canRun);
        if (ImGui::Button(m_running ? "Pause (Space)" : "Play (Space)"))
        {
            m_running = !m_running;
            if (m_running)
                m_lastError.clear();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_running);
        if (ImGui::Button("Step"))
        {
            stepOnce();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Reset"))
        {
            reset();
        }
        ImGui::SliderFloat("Speed", &m_timeScale, 0.0f, 4.0f, "%.2fx");
        ImGui::EndDisabled();

        ImGui::Text("Time: %.3f s", m_time);
        ImGui::Text("GPU step + normals: %.3f ms", m_lastStepMs);

        if (!m_lastError.empty())
        {
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
            ImGui::TextWrapped("%s", m_lastError.c_str());
            ImGui::PopStyleColor();
        }

        if (m_simulation)
        {
            ImGui::Separator();
            m_simulation->drawUi();
        }
        ImGui::End();
    }
} // namespace meshviewer
