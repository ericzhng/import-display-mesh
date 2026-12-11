#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>

class Shader;
struct cudaGraphicsResource;
struct CUevent_st;

namespace meshviewer
{
    class CudaInteropHost;
}

namespace meshviewer::optix
{
    class OptixTracer;

    // OpenGL half of the OptiX ray-tracing path.
    //
    // Each frame it maps the model's vertex/index buffers (through
    // CudaInteropHost) and two OpenGL pixel buffers into CUDA, refits or
    // rebuilds the acceleration structure, traces one sample per pixel into
    // the pixel buffers, and copies them into textures. A full-screen pass
    // then composites the image over the background and writes gl_FragDepth,
    // so the grid and axes still depth-sort against the traced model.
    //
    // Samples accumulate while the camera, settings and geometry stay the
    // same, and tracing stops once maxSamples is reached.
    //
    // OptiX is initialized lazily the first time ray tracing is enabled.
    // Create and destroy with the OpenGL context current, and destroy before
    // the CudaInteropHost it uses.
    class RayTracedView
    {
    public:
        explicit RayTracedView(CudaInteropHost &cuda);
        ~RayTracedView();

        RayTracedView(const RayTracedView &) = delete;
        RayTracedView &operator=(const RayTracedView &) = delete;

        // Returns false (and stays disabled) if OptiX cannot be initialized;
        // statusMessage() explains why.
        bool setEnabled(bool enabled);
        bool isEnabled() const { return m_enabled; }
        const std::string &statusMessage() const { return m_status; }

        struct Frame
        {
            glm::mat4 view{1.0f};
            glm::mat4 projection{1.0f};
            int viewportWidth = 0; // Size of the current glViewport
            int viewportHeight = 0;
            glm::vec3 baseColor{0.95f};
            bool lightingEnabled = true;
            float ambientStrength = 0.1f;
            glm::vec3 boundsMin{0.0f}; // Model bounds, used to scale AO and ray offsets
            glm::vec3 boundsMax{0.0f};
        };

        // Traces (while not converged) and composites into the current
        // viewport. Returns false if nothing was drawn: disabled, no geometry,
        // or an error (which also disables ray tracing). The caller should
        // then rasterize the model instead.
        bool render(const Frame &frame);

        void resetAccumulation() { m_frameIndex = 0; }

        // What is shown while the camera, settings or geometry change.
        enum class MotionMode : int
        {
            Rasterize = 0, // Rasterize; once still, ray trace + denoise and show after m_revealSamples
            Denoise = 1,   // Ray trace every frame and run the OptiX AI denoiser
            Raw = 2,       // Ray trace every frame, never denoise (noisy at 1 sample)
        };
        void setMotionMode(MotionMode mode) { m_motionMode = mode; }
        MotionMode motionMode() const { return m_motionMode; }

        // ImGui window with status and settings.
        void drawUi(bool *open);

    private:
        // Everything that restarts accumulation when it changes.
        struct Signature
        {
            glm::mat4 view{0.0f};
            glm::mat4 projection{0.0f};
            int width = 0;
            int height = 0;
            glm::vec3 baseColor{0.0f};
            bool lightingEnabled = false;
            float ambientStrength = 0.0f;
            bool shadows = false;
            bool ambientOcclusion = false;
            float ambientOcclusionRadius = 0.0f;
            MotionMode motionMode = MotionMode::Rasterize;

            bool operator==(const Signature &) const = default;
        };

        bool ensureInitialized();
        void resizeTargets(int width, int height);
        void releaseTargets();
        void trace(const Frame &frame, int geometryUpdate, bool denoise);
        void composite();

        CudaInteropHost &m_cuda;
        std::unique_ptr<OptixTracer> m_tracer;
        bool m_initFailed = false;
        bool m_enabled = false;
        std::string m_status = "Not initialized. Enable ray tracing to start OptiX.";
        std::string m_lastError;

        // Settings
        bool m_shadows = true;
        bool m_ambientOcclusion = true;
        float m_ambientOcclusionRadius = 0.15f; // Fraction of the model's bounding-box diagonal
        int m_maxSamples = 256;
        bool m_rebuildEveryFrame = false; // Rebuild instead of refit when the geometry moves
        MotionMode m_motionMode = MotionMode::Denoise;
        int m_revealSamples = 4;       // Rasterize mode: samples to accumulate before showing the traced image
        bool m_denoiserFailed = false; // Set if the denoiser cannot be created; tracing continues without it

        // Progressive accumulation state
        uint32_t m_frameIndex = 0;
        Signature m_lastSignature{};
        uint64_t m_seenTopologyVersion = ~0ull;
        uint64_t m_seenGeometryVersion = ~0ull;
        int m_pendingGeometryUpdate = 0; // OptixTracer::GeometryUpdate not yet applied

        // Render targets: CUDA writes the pixel buffers, OpenGL copies them
        // into the textures that the composite pass samples.
        int m_width = 0;
        int m_height = 0;
        GLuint m_colorPbo = 0;
        GLuint m_depthPbo = 0;
        GLuint m_colorTexture = 0;
        GLuint m_depthTexture = 0;
        cudaGraphicsResource *m_colorResource = nullptr;
        cudaGraphicsResource *m_depthResource = nullptr;
        void *m_accumulation = nullptr;  // float4[width * height]
        void *m_firstHitDepth = nullptr; // float[width * height]
        void *m_albedo = nullptr;        // float4[width * height], denoiser guide
        void *m_normal = nullptr;        // float4[width * height], denoiser guide

        std::unique_ptr<Shader> m_compositeShader;
        GLuint m_emptyVao = 0;

        // GPU timing of the last trace (read back without stalling)
        CUevent_st *m_traceStart = nullptr;
        CUevent_st *m_traceStop = nullptr;
        bool m_timingPending = false;
        float m_lastTraceMs = 0.0f;
    };
} // namespace meshviewer::optix
