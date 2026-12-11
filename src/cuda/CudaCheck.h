#pragma once

#include <cuda_runtime_api.h>

#include <stdexcept>
#include <string>

// Throws std::runtime_error with file/line context when a CUDA call fails.
#define CUDA_CHECK(expr) ::meshviewer::cudaCheck((expr), #expr, __FILE__, __LINE__)

// Checks for errors from the most recent kernel launch.
#define CUDA_CHECK_LAUNCH() ::meshviewer::cudaCheck(cudaGetLastError(), "kernel launch", __FILE__, __LINE__)

namespace meshviewer
{
    inline void cudaCheck(cudaError_t result, const char *expr, const char *file, int line)
    {
        if (result != cudaSuccess)
        {
            throw std::runtime_error(std::string("CUDA error ") + cudaGetErrorName(result) + " (" +
                                     cudaGetErrorString(result) + ") at " + file + ":" +
                                     std::to_string(line) + ": " + expr);
        }
    }
} // namespace meshviewer
