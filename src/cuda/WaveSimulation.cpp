#include "WaveSimulation.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>

namespace meshviewer
{
    void WaveSimulation::onModelLoaded(std::span<const DeviceMeshView> /*meshes*/, const ModelInfo &info, cudaStream_t /*stream*/)
    {
        // A real simulation would allocate its device state here (e.g. one
        // velocity per vertex with cudaMallocAsync on the given stream).
        const float sx = info.boundsMax.x - info.boundsMin.x;
        const float sy = info.boundsMax.y - info.boundsMin.y;
        const float sz = info.boundsMax.z - info.boundsMin.z;
        m_modelSize = std::max({sx, sy, sz, 1e-6f});

        // Travel along the longest axis of the model.
        m_params.direction = sx >= sy && sx >= sz ? float3{1.0f, 0.0f, 0.0f}
                             : sy >= sz           ? float3{0.0f, 1.0f, 0.0f}
                                                  : float3{0.0f, 0.0f, 1.0f};
    }

    void WaveSimulation::step(float time, float dt, std::span<const DeviceMeshView> meshes, cudaStream_t stream)
    {
        // The wave is a pure function of time, so it is evaluated at the end
        // of the step. Physics-style simulations would integrate with dt here.
        m_params.amplitude = m_relativeAmplitude * m_modelSize;
        m_params.wavelength = m_relativeWavelength * m_modelSize;
        for (const DeviceMeshView &mesh : meshes)
        {
            launchWaveDeform(mesh, m_params, time + dt, stream);
        }
    }

    void WaveSimulation::drawUi()
    {
        ImGui::SliderFloat("Amplitude", &m_relativeAmplitude, 0.0f, 0.2f, "%.3f x size");
        ImGui::SliderFloat("Wavelength", &m_relativeWavelength, 0.02f, 2.0f, "%.2f x size");
        ImGui::SliderFloat("Frequency", &m_params.frequency, 0.0f, 5.0f, "%.2f Hz");
    }
} // namespace meshviewer
