#pragma once

#include "DeviceMesh.h"

#include <cuda_runtime_api.h> // cudaStream_t
#include <span>

namespace meshviewer
{
    // Implement this interface to drive the displayed model from CUDA.
    //
    // The viewer maps the model's OpenGL vertex buffers into CUDA, calls the
    // simulation with device pointers to them, unmaps, and draws. All data
    // stays on the GPU. Enqueue all work on the given stream; the viewer
    // synchronizes that stream with OpenGL when it unmaps the buffers, so no
    // cudaDeviceSynchronize() is needed.
    //
    // Install a simulation with Viewer::setSimulation() (see main.cpp).
    class ISimulation
    {
    public:
        virtual ~ISimulation() = default;

        // Shown in the Simulation window.
        virtual const char *name() const = 0;

        // Called after a model is loaded (and when the simulation is installed
        // while a model is loaded). Allocate per-mesh device state here, sized
        // from meshes[i].vertexCount / indexCount. Release state that belonged
        // to a previous model.
        virtual void onModelLoaded(std::span<const DeviceMeshView> meshes, const ModelInfo &info, cudaStream_t stream)
        {
            (void)meshes;
            (void)info;
            (void)stream;
        }

        // Advances the simulation by dt seconds (time is the simulated time
        // before this step) and writes the new geometry into meshes[i].positions
        // (and normals, if wantsNormalRecompute() returns false).
        virtual void step(float time, float dt, std::span<const DeviceMeshView> meshes, cudaStream_t stream) = 0;

        // Called after the viewer has restored the rest pose into the GL buffers.
        // Reset the simulation's own state (velocities, etc.) here.
        virtual void reset(std::span<const DeviceMeshView> meshes, cudaStream_t stream)
        {
            (void)meshes;
            (void)stream;
        }

        // If true, the viewer recomputes smooth vertex normals on the GPU after
        // every step. Return false if step() writes the normals itself.
        virtual bool wantsNormalRecompute() const { return true; }

        // Optional ImGui controls, drawn inside the Simulation window.
        virtual void drawUi() {}
    };
} // namespace meshviewer
