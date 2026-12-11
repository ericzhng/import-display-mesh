// glad must come before cuda_gl_interop.h so the GL declarations come from
// glad and the system <GL/gl.h> is skipped.
#include <glad/glad.h>

#include "RayTracedView.h"

#include "LaunchParams.h"
#include "OptixTracer.h"
#include "Platform.h"
#include "Shader.h"
#include "cuda/CudaCheck.h"
#include "cuda/CudaInteropHost.h"

#include <cuda_gl_interop.h>
#include <cuda_runtime.h>
#include <optix.h> // OPTIX_VERSION

#include "imgui.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <iostream>

namespace meshviewer::optix
{
    namespace
    {
        float4 row(const glm::mat4 &m, int r)
        {
            // glm is column-major: m[column][row]
            return make_float4(m[0][r], m[1][r], m[2][r], m[3][r]);
        }

        float3 toFloat3(const glm::vec3 &v)
        {
            return make_float3(v.x, v.y, v.z);
        }

        // ptx/ is copied next to the executable. Visual Studio names the file
        // RayPrograms.ptx; some generators keep the source extension.
        std::filesystem::path findPtx()
        {
            for (const char *name : {"ptx/RayPrograms.ptx", "ptx/RayPrograms.cu.ptx"})
            {
                const std::filesystem::path path = platform::resourcePath(name);
                if (std::filesystem::exists(path))
                {
                    return path;
                }
            }
            throw std::runtime_error("ptx/RayPrograms.ptx not found next to the executable. "
                                     "Rebuild with MESHVIEWER_ENABLE_OPTIX=ON.");
        }

        template <typename T>
        T *mappedPointer(cudaGraphicsResource_t resource)
        {
            void *ptr = nullptr;
            size_t size = 0;
            CUDA_CHECK(cudaGraphicsResourceGetMappedPointer(&ptr, &size, resource));
            return static_cast<T *>(ptr);
        }
    } // namespace

    RayTracedView::RayTracedView(CudaInteropHost &cuda) : m_cuda(cuda)
    {
    }

    RayTracedView::~RayTracedView()
    {
        if (m_cuda.stream())
        {
            cudaStreamSynchronize(m_cuda.stream());
        }
        releaseTargets();
        if (m_traceStart)
            cudaEventDestroy(m_traceStart);
        if (m_traceStop)
            cudaEventDestroy(m_traceStop);
        if (m_emptyVao)
            glDeleteVertexArrays(1, &m_emptyVao);
        m_tracer.reset();
    }

    bool RayTracedView::ensureInitialized()
    {
        if (m_tracer)
        {
            return true;
        }
        if (m_initFailed)
        {
            return false;
        }
        if (!m_cuda.isAvailable())
        {
            m_status = "Ray tracing needs CUDA interop, which is unavailable: " + m_cuda.statusMessage();
            m_initFailed = true;
            return false;
        }

        try
        {
            m_tracer = std::make_unique<OptixTracer>(findPtx());
            CUDA_CHECK(cudaEventCreate(&m_traceStart));
            CUDA_CHECK(cudaEventCreate(&m_traceStop));
            m_compositeShader = std::make_unique<Shader>("shaders/rt_composite.vs", "shaders/rt_composite.fs");
            glCreateVertexArrays(1, &m_emptyVao); // Core profile draws need a VAO, even without attributes

            m_status = "OptiX " + std::to_string(OPTIX_VERSION / 10000) + "." +
                       std::to_string((OPTIX_VERSION % 10000) / 100) + "." + std::to_string(OPTIX_VERSION % 100) +
                       " ready.";
            std::cout << m_status << std::endl;
            return true;
        }
        catch (const std::exception &e)
        {
            m_tracer.reset();
            m_status = std::string("OptiX unavailable: ") + e.what();
            m_initFailed = true;
            std::cerr << m_status << std::endl;
            return false;
        }
    }

    bool RayTracedView::setEnabled(bool enabled)
    {
        if (enabled && !ensureInitialized())
        {
            m_enabled = false;
            return false;
        }
        m_enabled = enabled;
        if (enabled)
        {
            m_lastError.clear();
            resetAccumulation();
            // Force a rebuild: the geometry may have changed while disabled.
            m_seenTopologyVersion = ~0ull;
        }
        return true;
    }

    void RayTracedView::releaseTargets()
    {
        if (m_colorResource)
            cudaGraphicsUnregisterResource(m_colorResource);
        if (m_depthResource)
            cudaGraphicsUnregisterResource(m_depthResource);
        m_colorResource = nullptr;
        m_depthResource = nullptr;
        if (m_accumulation)
            cudaFree(m_accumulation);
        if (m_firstHitDepth)
            cudaFree(m_firstHitDepth);
        if (m_albedo)
            cudaFree(m_albedo);
        if (m_normal)
            cudaFree(m_normal);
        m_accumulation = nullptr;
        m_firstHitDepth = nullptr;
        m_albedo = nullptr;
        m_normal = nullptr;

        const GLuint buffers[] = {m_colorPbo, m_depthPbo};
        const GLuint textures[] = {m_colorTexture, m_depthTexture};
        glDeleteBuffers(2, buffers); // Zero names are ignored
        glDeleteTextures(2, textures);
        m_colorPbo = m_depthPbo = m_colorTexture = m_depthTexture = 0;
        m_width = m_height = 0;
    }

    void RayTracedView::resizeTargets(int width, int height)
    {
        if (width == m_width && height == m_height)
        {
            return;
        }
        cudaStreamSynchronize(m_cuda.stream());
        releaseTargets();

        const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);

        glCreateBuffers(1, &m_colorPbo);
        glNamedBufferData(m_colorPbo, pixels * sizeof(float4), nullptr, GL_STREAM_DRAW);
        glCreateBuffers(1, &m_depthPbo);
        glNamedBufferData(m_depthPbo, pixels * sizeof(float), nullptr, GL_STREAM_DRAW);

        auto createTexture = [width, height](GLenum format)
        {
            GLuint texture = 0;
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            glTextureStorage2D(texture, 1, format, width, height);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            return texture;
        };
        m_colorTexture = createTexture(GL_RGBA32F);
        m_depthTexture = createTexture(GL_R32F);

        // CUDA overwrites every pixel each launch, so it never reads them.
        CUDA_CHECK(cudaGraphicsGLRegisterBuffer(&m_colorResource, m_colorPbo, cudaGraphicsRegisterFlagsWriteDiscard));
        CUDA_CHECK(cudaGraphicsGLRegisterBuffer(&m_depthResource, m_depthPbo, cudaGraphicsRegisterFlagsWriteDiscard));
        CUDA_CHECK(cudaMalloc(&m_accumulation, pixels * sizeof(float4)));
        CUDA_CHECK(cudaMalloc(&m_firstHitDepth, pixels * sizeof(float)));
        CUDA_CHECK(cudaMalloc(&m_albedo, pixels * sizeof(float4)));
        CUDA_CHECK(cudaMalloc(&m_normal, pixels * sizeof(float4)));

        m_width = width;
        m_height = height;
        resetAccumulation();
    }

    bool RayTracedView::render(const Frame &frame)
    {
        if (!m_enabled || !m_tracer || m_cuda.meshCount() == 0 || frame.viewportWidth <= 0 ||
            frame.viewportHeight <= 0)
        {
            return false;
        }

        try
        {
            // Read the GPU time of the previous trace without stalling the CPU.
            if (m_timingPending && cudaEventQuery(m_traceStop) == cudaSuccess)
            {
                cudaEventElapsedTime(&m_lastTraceMs, m_traceStart, m_traceStop);
                m_timingPending = false;
            }

            resizeTargets(frame.viewportWidth, frame.viewportHeight);

            const float diagonal = glm::length(frame.boundsMax - frame.boundsMin);
            Signature signature;
            signature.view = frame.view;
            signature.projection = frame.projection;
            signature.width = frame.viewportWidth;
            signature.height = frame.viewportHeight;
            signature.baseColor = frame.baseColor;
            signature.lightingEnabled = frame.lightingEnabled;
            signature.ambientStrength = frame.ambientStrength;
            signature.shadows = m_shadows;
            signature.ambientOcclusion = m_ambientOcclusion;
            signature.ambientOcclusionRadius = m_ambientOcclusionRadius * diagonal;
            signature.motionMode = m_motionMode;

            // Did anything change since the last frame?
            bool changed = false;
            if (!(signature == m_lastSignature))
            {
                m_lastSignature = signature;
                changed = true;
            }
            using Update = OptixTracer::GeometryUpdate;
            if (m_cuda.topologyVersion() != m_seenTopologyVersion)
            {
                m_pendingGeometryUpdate = static_cast<int>(Update::Rebuild);
                changed = true;
            }
            else if (m_cuda.geometryVersion() != m_seenGeometryVersion)
            {
                const Update update = m_rebuildEveryFrame ? Update::Rebuild : Update::Refit;
                m_pendingGeometryUpdate = std::max(m_pendingGeometryUpdate, static_cast<int>(update));
                changed = true;
            }
            m_seenTopologyVersion = m_cuda.topologyVersion();
            m_seenGeometryVersion = m_cuda.geometryVersion();
            if (changed)
            {
                resetAccumulation();
            }

            const bool rasterizeWhileMoving = m_motionMode == MotionMode::Rasterize;
            if (rasterizeWhileMoving && changed)
            {
                return false; // Still moving: rasterize and spend no time tracing
            }

            // Denoise in every mode except Raw: in Rasterize mode this makes the
            // image clean as soon as it replaces the raster view.
            bool denoise = m_motionMode != MotionMode::Raw && !m_denoiserFailed;
            if (denoise)
            {
                try
                {
                    m_tracer->prepareDenoiser(static_cast<uint32_t>(m_width), static_cast<uint32_t>(m_height),
                                              m_cuda.stream());
                }
                catch (const std::exception &e)
                {
                    m_denoiserFailed = true;
                    denoise = false;
                    m_lastError = std::string("Denoiser unavailable: ") + e.what();
                    std::cerr << m_lastError << std::endl;
                    if (m_motionMode == MotionMode::Denoise)
                    {
                        m_motionMode = MotionMode::Rasterize;
                        m_lastSignature.motionMode = m_motionMode; // Not a change worth a raster frame
                    }
                }
            }

            if (m_frameIndex < static_cast<uint32_t>(m_maxSamples))
            {
                trace(frame, m_pendingGeometryUpdate, denoise);
                m_pendingGeometryUpdate = static_cast<int>(Update::None);
                ++m_frameIndex;
            }

            if (!m_tracer->hasGeometry())
            {
                return false;
            }
            if (rasterizeWhileMoving &&
                m_frameIndex < static_cast<uint32_t>(std::min(m_revealSamples, m_maxSamples)))
            {
                return false; // Keep showing the raster image until the trace has converged a bit
            }
            composite();
            return true;
        }
        catch (const std::exception &e)
        {
            m_lastError = e.what();
            m_enabled = false;
            std::cerr << "Ray tracing disabled: " << m_lastError << std::endl;
            return false;
        }
    }

    void RayTracedView::trace(const Frame &frame, int geometryUpdate, bool denoise)
    {
        const cudaStream_t stream = m_cuda.stream();

        LaunchParams params{};
        params.accumulation = static_cast<float4 *>(m_accumulation);
        params.firstHitDepth = static_cast<float *>(m_firstHitDepth);
        params.albedo = static_cast<float4 *>(m_albedo);
        params.normal = static_cast<float4 *>(m_normal);
        params.width = static_cast<uint32_t>(m_width);
        params.height = static_cast<uint32_t>(m_height);
        params.frameIndex = m_frameIndex;

        const glm::mat4 viewProjection = frame.projection * frame.view;
        const glm::mat4 inverseViewProjection = glm::inverse(viewProjection);
        for (int r = 0; r < 4; ++r)
        {
            params.viewProjection[r] = row(viewProjection, r);
            params.inverseViewProjection[r] = row(inverseViewProjection, r);
        }
        for (int r = 0; r < 3; ++r)
        {
            params.worldToViewRotation[r] = make_float4(frame.view[0][r], frame.view[1][r], frame.view[2][r], 0.0f);
        }

        // The studio lights of shaders/shader.fs are fixed to the camera:
        // rotate their view-space directions into world space.
        struct ViewLight
        {
            glm::vec3 direction, diffuse, specular;
        };
        const ViewLight viewLights[kLightCount] = {
            {{0.577f, 0.577f, 0.577f}, glm::vec3(1.0f) * 0.8f, glm::vec3(1.0f) * 0.8f},              // Key
            {{-0.577f, 0.0f, 0.577f}, glm::vec3(0.5f, 0.55f, 0.6f) * 0.5f, glm::vec3(0.5f) * 0.5f}, // Fill
            {{-0.3f, 1.0f, -1.0f}, glm::vec3(0.7f) * 0.6f, glm::vec3(0.8f) * 0.6f},                  // Rim
            {{0.0f, -1.0f, 0.0f}, glm::vec3(0.35f) * 0.3f, glm::vec3(0.0f)},                          // Bounce
        };
        const glm::mat3 viewToWorld = glm::mat3(glm::inverse(frame.view));
        for (int i = 0; i < kLightCount; ++i)
        {
            params.lights[i].direction = toFloat3(glm::normalize(viewToWorld * viewLights[i].direction));
            params.lights[i].diffuse = toFloat3(viewLights[i].diffuse);
            params.lights[i].specular = toFloat3(viewLights[i].specular);
        }

        const float diagonal = std::max(glm::length(frame.boundsMax - frame.boundsMin), 1e-6f);
        params.baseColor = toFloat3(frame.baseColor);
        params.ambientStrength = frame.ambientStrength;
        params.lightingEnabled = frame.lightingEnabled ? 1 : 0;
        params.shadowsEnabled = m_shadows ? 1 : 0;
        params.ambientOcclusionEnabled = m_ambientOcclusion ? 1 : 0;
        params.ambientOcclusionRadius = m_ambientOcclusionRadius * diagonal;
        params.rayEpsilon = 1e-4f * diagonal;

        // Map the output pixel buffers for the duration of the launch.
        cudaGraphicsResource_t targets[2] = {m_colorResource, m_depthResource};
        CUDA_CHECK(cudaGraphicsMapResources(2, targets, stream));
        struct UnmapGuard
        {
            cudaGraphicsResource_t *resources;
            cudaStream_t stream;
            ~UnmapGuard() { cudaGraphicsUnmapResources(2, resources, stream); }
        } guard{targets, stream};

        params.colorOut = mappedPointer<float4>(m_colorResource);
        params.depthOut = mappedPointer<float>(m_depthResource);

        // The geometry is read straight from the OpenGL buffers that the
        // simulation writes: no copies, everything stays on the GPU.
        const auto update = static_cast<OptixTracer::GeometryUpdate>(geometryUpdate);
        m_cuda.withMappedMeshes([&](std::span<const DeviceMeshView> meshes)
                                {
            m_tracer->updateGeometry(meshes, update, stream);
            CUDA_CHECK(cudaEventRecord(m_traceStart, stream));
            m_tracer->launch(params, stream);
            if (denoise)
            {
                // Denoise the running average straight into the OpenGL pixel buffer.
                OptixTracer::DenoiseImages images{};
                images.noisy = params.accumulation;
                images.albedo = params.albedo;
                images.normal = params.normal;
                images.output = params.colorOut;
                m_tracer->denoise(images, stream);
            }
            CUDA_CHECK(cudaEventRecord(m_traceStop, stream)); });
        m_timingPending = true;
    }

    void RayTracedView::composite()
    {
        // Copy the pixel buffers into the textures (GPU-side copy). Unmapping
        // in trace() ordered the CUDA writes before these commands.
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_colorPbo);
        glTextureSubImage2D(m_colorTexture, 0, 0, 0, m_width, m_height, GL_RGBA, GL_FLOAT, nullptr);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_depthPbo);
        glTextureSubImage2D(m_depthTexture, 0, 0, 0, m_width, m_height, GL_RED, GL_FLOAT, nullptr);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

        const GLboolean blendWasEnabled = glIsEnabled(GL_BLEND);
        GLint depthFunc = GL_LESS;
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);

        // Premultiplied alpha: anti-aliased silhouettes blend over the background.
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

        m_compositeShader->use();
        glBindTextureUnit(0, m_colorTexture);
        glBindTextureUnit(1, m_depthTexture);
        glBindVertexArray(m_emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);

        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // The viewer's default
        if (!blendWasEnabled)
        {
            glDisable(GL_BLEND);
        }
        glDepthFunc(static_cast<GLenum>(depthFunc));
    }

    void RayTracedView::drawUi(bool *open)
    {
        ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Ray Tracing (OptiX)", open))
        {
            ImGui::End();
            return;
        }

        ImGui::TextWrapped("%s", m_status.c_str());

        bool enabled = m_enabled;
        if (ImGui::Checkbox("Ray tracing (O)", &enabled))
        {
            setEnabled(enabled);
        }

        if (m_tracer)
        {
            ImGui::Separator();
            ImGui::Text("Samples: %u / %d", std::min<uint32_t>(m_frameIndex, static_cast<uint32_t>(m_maxSamples)),
                        m_maxSamples);
            const bool denoising = m_motionMode != MotionMode::Raw && !m_denoiserFailed;
            ImGui::Text(denoising ? "GPU trace + denoise: %.3f ms" : "GPU trace: %.3f ms", m_lastTraceMs);

            ImGui::SeparatorText("While the camera or model moves");
            int mode = static_cast<int>(m_motionMode);
            ImGui::RadioButton("Rasterize, ray trace when still", &mode, static_cast<int>(MotionMode::Rasterize));
            ImGui::BeginDisabled(m_denoiserFailed);
            ImGui::RadioButton("Ray trace + AI denoiser", &mode, static_cast<int>(MotionMode::Denoise));
            ImGui::EndDisabled();
            ImGui::RadioButton("Ray trace, raw samples", &mode, static_cast<int>(MotionMode::Raw));
            if (mode != static_cast<int>(m_motionMode))
            {
                m_motionMode = static_cast<MotionMode>(mode);
                m_lastError.clear();
            }
            if (m_motionMode == MotionMode::Rasterize)
            {
                ImGui::SliderInt("Show after samples", &m_revealSamples, 1, 64);
                ImGui::SetItemTooltip("Once still, keep rasterizing until this many samples\n"
                                      "have accumulated. The image is denoised, so a few suffice.");
            }

            ImGui::SeparatorText("Quality");

            ImGui::Checkbox("Key-light shadows", &m_shadows);
            ImGui::Checkbox("Ambient occlusion", &m_ambientOcclusion);
            ImGui::BeginDisabled(!m_ambientOcclusion);
            ImGui::SliderFloat("AO radius", &m_ambientOcclusionRadius, 0.01f, 0.5f, "%.2f x size");
            ImGui::EndDisabled();
            ImGui::SliderInt("Max samples", &m_maxSamples, 1, 4096, "%d", ImGuiSliderFlags_Logarithmic);
            ImGui::Checkbox("Rebuild BVH when geometry moves", &m_rebuildEveryFrame);
            ImGui::SetItemTooltip("Off: refit the BVH (fast). On: rebuild it (slower, but keeps\n"
                                  "tracing fast after large deformations).");
            if (ImGui::Button("Restart accumulation"))
            {
                resetAccumulation();
            }
        }

        if (!m_lastError.empty())
        {
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
            ImGui::TextWrapped("%s", m_lastError.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::End();
    }
} // namespace meshviewer::optix
