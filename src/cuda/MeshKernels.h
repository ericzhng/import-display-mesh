#pragma once

#include "DeviceMesh.h"

#include <cuda_runtime_api.h>

namespace meshviewer
{
    // Recomputes area-weighted smooth vertex normals from mesh.positions and
    // mesh.indices into mesh.normals, entirely on the GPU.
    void launchRecomputeNormals(const DeviceMeshView &mesh, cudaStream_t stream);

    // Copies the rest pose (restPositions/restNormals) into positions/normals.
    void copyRestPose(const DeviceMeshView &mesh, cudaStream_t stream);
} // namespace meshviewer
