#pragma once

#include "ISimulation.h"
#include "WaveKernels.h"

namespace meshviewer
{
    // Example ISimulation: a travelling sine wave that pushes every vertex
    // along its rest normal. Replace it with your own simulation; the parts
    // to copy are the ISimulation overrides and the kernel launch in step().
    class WaveSimulation final : public ISimulation
    {
    public:
        const char *name() const override { return "Example: travelling wave"; }

        void onModelLoaded(std::span<const DeviceMeshView> meshes, const ModelInfo &info, cudaStream_t stream) override;
        void step(float time, float dt, std::span<const DeviceMeshView> meshes, cudaStream_t stream) override;
        void drawUi() override;

    private:
        WaveParams m_params{{1.0f, 0.0f, 0.0f}, 0.1f, 1.0f, 0.5f};
        float m_modelSize = 1.0f;
        float m_relativeAmplitude = 0.02f;  // fraction of the model size
        float m_relativeWavelength = 0.25f; // fraction of the model size
    };
} // namespace meshviewer
