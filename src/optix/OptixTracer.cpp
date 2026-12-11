#include "OptixTracer.h"
#include "cuda/CudaCheck.h"

// optix_stubs.h loads the OptiX implementation from the NVIDIA driver. On
// Windows it includes <windows.h>, which is why this file uses no OpenGL.
#include <optix.h>
#include <optix_stubs.h>
// Defines the function table that optix_stubs.h fills in. Exactly one
// translation unit of the program must include it.
#include <optix_function_table_definition.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

#if OPTIX_VERSION < 70700
#error "MeshViewer needs OptiX SDK 7.7 or newer."
#endif

namespace meshviewer::optix
{
    namespace
    {
        void optixCheck(OptixResult result, const char *expr, const char *file, int line,
                        const char *log = nullptr)
        {
            if (result == OPTIX_SUCCESS)
            {
                return;
            }
            std::string message = std::string("OptiX error ") + optixGetErrorName(result) + " (" +
                                  optixGetErrorString(result) + ") at " + file + ":" +
                                  std::to_string(line) + ": " + expr;
            if (log && *log)
            {
                message += "\n";
                message += log;
            }
            throw std::runtime_error(message);
        }

#define OPTIX_CHECK(expr) optixCheck((expr), #expr, __FILE__, __LINE__)
// For calls that take a log buffer named `log`: the log explains compile errors.
#define OPTIX_CHECK_LOG(expr) optixCheck((expr), #expr, __FILE__, __LINE__, log)

        struct alignas(OPTIX_SBT_RECORD_ALIGNMENT) HeaderOnlyRecord
        {
            char header[OPTIX_SBT_RECORD_HEADER_SIZE];
        };

        struct alignas(OPTIX_SBT_RECORD_ALIGNMENT) HitRecord
        {
            char header[OPTIX_SBT_RECORD_HEADER_SIZE];
            HitGroupData data;
        };

        // OptiX keeps the address of the flags array, so it must outlive the build.
        const unsigned int kGeometryFlags[1] = {OPTIX_GEOMETRY_FLAG_DISABLE_ANYHIT};

        void logCallback(unsigned int level, const char *tag, const char *message, void *)
        {
            std::cerr << "[OptiX " << level << "][" << tag << "] " << message << std::endl;
        }

        std::string readFile(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            if (!file)
            {
                throw std::runtime_error("Cannot open OptiX programs: " + path.string());
            }
            return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }

        void freeDevice(CUdeviceptr &ptr)
        {
            if (ptr)
            {
                cudaFree(reinterpret_cast<void *>(ptr));
                ptr = 0;
            }
        }

        // Grows a device buffer; contents are not preserved.
        void reserveDevice(CUdeviceptr &ptr, size_t &capacity, size_t bytes)
        {
            if (bytes <= capacity && ptr)
            {
                return;
            }
            freeDevice(ptr);
            CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&ptr), bytes));
            capacity = bytes;
        }

        template <typename T>
        CUdeviceptr toDevicePtr(T *ptr)
        {
            return reinterpret_cast<CUdeviceptr>(ptr);
        }
    } // namespace

    OptixTracer::OptixTracer(const std::filesystem::path &ptxFile)
    {
        try
        {
            createContext();
            createPipeline(ptxFile);
            createStaticSbtRecords();
            CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_launchParams), sizeof(LaunchParams)));
        }
        catch (...)
        {
            release(); // The destructor does not run when the constructor throws
            throw;
        }
    }

    OptixTracer::~OptixTracer()
    {
        release();
    }

    void OptixTracer::release()
    {
        if (!m_context)
        {
            return;
        }
        cudaDeviceSynchronize(); // No launch or build may still use the buffers below

        freeDevice(m_launchParams);
        freeDevice(m_raygenRecord);
        freeDevice(m_missRecords);
        freeDevice(m_hitRecords);
        freeDevice(m_gasBuffer);
        freeDevice(m_tempBuffer);
        freeDevice(m_denoiserState);
        freeDevice(m_denoiserScratch);
        freeDevice(m_denoiserIntensity);

        if (m_denoiser)
            optixDenoiserDestroy(m_denoiser);
        m_denoiser = nullptr;

        if (m_pipeline)
            optixPipelineDestroy(m_pipeline);
        if (m_hitGroup)
            optixProgramGroupDestroy(m_hitGroup);
        for (OptixProgramGroup &group : m_missGroups)
        {
            if (group)
                optixProgramGroupDestroy(group);
            group = nullptr;
        }
        if (m_raygenGroup)
            optixProgramGroupDestroy(m_raygenGroup);
        if (m_module)
            optixModuleDestroy(m_module);
        optixDeviceContextDestroy(m_context);

        m_pipeline = nullptr;
        m_hitGroup = nullptr;
        m_raygenGroup = nullptr;
        m_module = nullptr;
        m_context = nullptr;
    }

    void OptixTracer::createContext()
    {
        CUDA_CHECK(cudaFree(nullptr)); // Make sure the runtime's primary context exists and is current

        const OptixResult init = optixInit();
        if (init != OPTIX_SUCCESS)
        {
            // optixGetErrorName needs the function table, so do not use OPTIX_CHECK here.
            throw std::runtime_error("optixInit failed with code " + std::to_string(static_cast<int>(init)) +
                                     ". The NVIDIA driver is missing or too old for OptiX " +
                                     std::to_string(OPTIX_VERSION / 10000) + "." +
                                     std::to_string((OPTIX_VERSION % 10000) / 100) + ".");
        }

        OptixDeviceContextOptions options{};
        options.logCallbackFunction = &logCallback;
#ifdef NDEBUG
        options.logCallbackLevel = 2; // Errors only
#else
        options.logCallbackLevel = 3; // Errors and warnings
#endif
        OPTIX_CHECK(optixDeviceContextCreate(nullptr, &options, &m_context)); // nullptr = current CUDA context
    }

    void OptixTracer::createPipeline(const std::filesystem::path &ptxFile)
    {
        const std::string ptx = readFile(ptxFile);

        char log[4096];
        size_t logSize = sizeof(log);

        OptixModuleCompileOptions moduleOptions{};
        moduleOptions.maxRegisterCount = OPTIX_COMPILE_DEFAULT_MAX_REGISTER_COUNT;
        moduleOptions.optLevel = OPTIX_COMPILE_OPTIMIZATION_DEFAULT;
        moduleOptions.debugLevel = OPTIX_COMPILE_DEBUG_LEVEL_DEFAULT;

        OptixPipelineCompileOptions pipelineOptions{};
        pipelineOptions.usesMotionBlur = 0;
        pipelineOptions.traversableGraphFlags = OPTIX_TRAVERSABLE_GRAPH_FLAG_ALLOW_SINGLE_GAS;
        pipelineOptions.numPayloadValues = 7;   // t, shading normal, geometric normal
        pipelineOptions.numAttributeValues = 2; // Triangle barycentrics
        pipelineOptions.exceptionFlags = OPTIX_EXCEPTION_FLAG_NONE;
        pipelineOptions.pipelineLaunchParamsVariableName = "params";
        pipelineOptions.usesPrimitiveTypeFlags = OPTIX_PRIMITIVE_TYPE_FLAGS_TRIANGLE;

        log[0] = '\0';
        OPTIX_CHECK_LOG(optixModuleCreate(m_context, &moduleOptions, &pipelineOptions, ptx.data(), ptx.size(),
                                          log, &logSize, &m_module));

        OptixProgramGroupDesc descs[4] = {};
        descs[0].kind = OPTIX_PROGRAM_GROUP_KIND_RAYGEN;
        descs[0].raygen.module = m_module;
        descs[0].raygen.entryFunctionName = "__raygen__render";
        descs[1].kind = OPTIX_PROGRAM_GROUP_KIND_MISS;
        descs[1].miss.module = m_module;
        descs[1].miss.entryFunctionName = "__miss__radiance";
        descs[2].kind = OPTIX_PROGRAM_GROUP_KIND_MISS;
        descs[2].miss.module = m_module;
        descs[2].miss.entryFunctionName = "__miss__occlusion";
        descs[3].kind = OPTIX_PROGRAM_GROUP_KIND_HITGROUP;
        descs[3].hitgroup.moduleCH = m_module;
        descs[3].hitgroup.entryFunctionNameCH = "__closesthit__radiance";

        OptixProgramGroupOptions groupOptions{};
        OptixProgramGroup groups[4] = {};
        log[0] = '\0';
        logSize = sizeof(log);
        OPTIX_CHECK_LOG(optixProgramGroupCreate(m_context, descs, 4, &groupOptions, log, &logSize, groups));
        m_raygenGroup = groups[0];
        m_missGroups[RAY_TYPE_RADIANCE] = groups[1];
        m_missGroups[RAY_TYPE_OCCLUSION] = groups[2];
        m_hitGroup = groups[3];

        OptixPipelineLinkOptions linkOptions{};
        linkOptions.maxTraceDepth = 1; // Only the ray generation program traces rays
        log[0] = '\0';
        logSize = sizeof(log);
        OPTIX_CHECK_LOG(optixPipelineCreate(m_context, &pipelineOptions, &linkOptions, groups, 4, log, &logSize,
                                            &m_pipeline));
    }

    void OptixTracer::createStaticSbtRecords()
    {
        HeaderOnlyRecord raygen{};
        OPTIX_CHECK(optixSbtRecordPackHeader(m_raygenGroup, &raygen));
        CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_raygenRecord), sizeof(raygen)));
        CUDA_CHECK(cudaMemcpy(reinterpret_cast<void *>(m_raygenRecord), &raygen, sizeof(raygen),
                              cudaMemcpyHostToDevice));

        HeaderOnlyRecord miss[RAY_TYPE_COUNT]{};
        for (uint32_t i = 0; i < RAY_TYPE_COUNT; ++i)
        {
            OPTIX_CHECK(optixSbtRecordPackHeader(m_missGroups[i], &miss[i]));
        }
        CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_missRecords), sizeof(miss)));
        CUDA_CHECK(cudaMemcpy(reinterpret_cast<void *>(m_missRecords), miss, sizeof(miss), cudaMemcpyHostToDevice));

        m_sbt.raygenRecord = m_raygenRecord;
        m_sbt.missRecordBase = m_missRecords;
        m_sbt.missRecordStrideInBytes = sizeof(HeaderOnlyRecord);
        m_sbt.missRecordCount = RAY_TYPE_COUNT;
    }

    void OptixTracer::clearGeometry()
    {
        m_traversable = 0;
        m_meshIndices.clear();
        m_builtMeshCount = 0;
    }

    void OptixTracer::updateGeometry(std::span<const DeviceMeshView> meshes, GeometryUpdate update,
                                     cudaStream_t stream)
    {
        const bool rebuild = update == GeometryUpdate::Rebuild || m_traversable == 0 ||
                             meshes.size() != m_builtMeshCount;
        if (rebuild || update == GeometryUpdate::Refit)
        {
            buildAccel(meshes, rebuild, stream);
        }
        if (m_traversable)
        {
            writeHitGroupRecords(meshes, stream);
        }
    }

    void OptixTracer::buildAccel(std::span<const DeviceMeshView> meshes, bool rebuild, cudaStream_t stream)
    {
        if (rebuild)
        {
            clearGeometry();
            for (size_t i = 0; i < meshes.size(); ++i)
            {
                if (meshes[i].vertexCount > 0 && meshes[i].indexCount >= 3)
                {
                    m_meshIndices.push_back(i);
                }
            }
            if (m_meshIndices.empty())
            {
                return; // Nothing to trace
            }
        }

        // One triangle build input per mesh, each with its own SBT record, so
        // the closest-hit program receives that mesh's buffers.
        const size_t inputCount = m_meshIndices.size();
        std::vector<OptixBuildInput> inputs(inputCount);
        m_vertexBufferPointers.resize(inputCount);
        for (size_t k = 0; k < inputCount; ++k)
        {
            const DeviceMeshView &mesh = meshes[m_meshIndices[k]];
            m_vertexBufferPointers[k] = toDevicePtr(mesh.positions);

            OptixBuildInput &input = inputs[k];
            input = {};
            input.type = OPTIX_BUILD_INPUT_TYPE_TRIANGLES;
            OptixBuildInputTriangleArray &triangles = input.triangleArray;
            triangles.vertexFormat = OPTIX_VERTEX_FORMAT_FLOAT3;
            triangles.vertexStrideInBytes = sizeof(float3);
            triangles.numVertices = mesh.vertexCount;
            triangles.vertexBuffers = &m_vertexBufferPointers[k];
            triangles.indexFormat = OPTIX_INDICES_FORMAT_UNSIGNED_INT3;
            triangles.indexStrideInBytes = 3 * sizeof(uint32_t);
            triangles.numIndexTriplets = mesh.indexCount / 3;
            triangles.indexBuffer = toDevicePtr(mesh.indices);
            triangles.flags = kGeometryFlags;
            triangles.numSbtRecords = 1;
        }

        OptixAccelBuildOptions options{};
        options.buildFlags = OPTIX_BUILD_FLAG_ALLOW_UPDATE | OPTIX_BUILD_FLAG_PREFER_FAST_TRACE;
        options.operation = rebuild ? OPTIX_BUILD_OPERATION_BUILD : OPTIX_BUILD_OPERATION_UPDATE;

        if (rebuild)
        {
            OptixAccelBufferSizes sizes{};
            OPTIX_CHECK(optixAccelComputeMemoryUsage(m_context, &options, inputs.data(),
                                                     static_cast<unsigned int>(inputCount), &sizes));
            // Keep a temp buffer big enough for both builds and refits.
            reserveDevice(m_tempBuffer, m_tempBufferSize,
                          std::max(sizes.tempSizeInBytes, sizes.tempUpdateSizeInBytes));
            reserveDevice(m_gasBuffer, m_gasBufferSize, sizes.outputSizeInBytes);
        }

        OPTIX_CHECK(optixAccelBuild(m_context, stream, &options, inputs.data(), static_cast<unsigned int>(inputCount),
                                    m_tempBuffer, m_tempBufferSize, m_gasBuffer, m_gasBufferSize, &m_traversable,
                                    nullptr, 0));
        m_builtMeshCount = meshes.size();
    }

    void OptixTracer::writeHitGroupRecords(std::span<const DeviceMeshView> meshes, cudaStream_t stream)
    {
        const size_t count = m_meshIndices.size();
        m_hitRecordStaging.resize(count * sizeof(HitRecord));
        for (size_t k = 0; k < count; ++k)
        {
            const DeviceMeshView &mesh = meshes[m_meshIndices[k]];
            HitRecord record{};
            OPTIX_CHECK(optixSbtRecordPackHeader(m_hitGroup, &record));
            record.data.positions = mesh.positions;
            record.data.normals = mesh.normals;
            record.data.indices = mesh.indices;
            std::memcpy(m_hitRecordStaging.data() + k * sizeof(HitRecord), &record, sizeof(HitRecord));
        }

        size_t capacityBytes = m_hitRecordCapacity * sizeof(HitRecord);
        reserveDevice(m_hitRecords, capacityBytes, count * sizeof(HitRecord));
        m_hitRecordCapacity = capacityBytes / sizeof(HitRecord);

        // The staging buffer is pageable, so this copy completes on the host
        // side before returning and the buffer can be reused next frame.
        CUDA_CHECK(cudaMemcpyAsync(reinterpret_cast<void *>(m_hitRecords), m_hitRecordStaging.data(),
                                   count * sizeof(HitRecord), cudaMemcpyHostToDevice, stream));

        m_sbt.hitgroupRecordBase = m_hitRecords;
        m_sbt.hitgroupRecordStrideInBytes = sizeof(HitRecord);
        m_sbt.hitgroupRecordCount = static_cast<unsigned int>(count);
    }

    void OptixTracer::launch(LaunchParams &params, cudaStream_t stream)
    {
        if (!m_traversable || params.width == 0 || params.height == 0)
        {
            return;
        }
        params.traversable = m_traversable;
        CUDA_CHECK(cudaMemcpyAsync(reinterpret_cast<void *>(m_launchParams), &params, sizeof(LaunchParams),
                                   cudaMemcpyHostToDevice, stream));
        OPTIX_CHECK(optixLaunch(m_pipeline, stream, m_launchParams, sizeof(LaunchParams), &m_sbt, params.width,
                                params.height, 1));
    }

    void OptixTracer::prepareDenoiser(uint32_t width, uint32_t height, cudaStream_t stream)
    {
        if (!m_denoiser)
        {
            // The HDR model also handles our tone-mapped [0, 1] input; albedo
            // and normal guides preserve edges and flat shading.
            OptixDenoiserOptions options{};
            options.guideAlbedo = 1;
            options.guideNormal = 1;
            OPTIX_CHECK(optixDenoiserCreate(m_context, OPTIX_DENOISER_MODEL_KIND_HDR, &options, &m_denoiser));
            CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_denoiserIntensity), sizeof(float)));
        }
        if (width == m_denoiserWidth && height == m_denoiserHeight)
        {
            return;
        }

        OptixDenoiserSizes sizes{};
        OPTIX_CHECK(optixDenoiserComputeMemoryResources(m_denoiser, width, height, &sizes));

        CUDA_CHECK(cudaStreamSynchronize(stream)); // The old buffers may still be in use
        freeDevice(m_denoiserState);
        freeDevice(m_denoiserScratch);
        m_denoiserStateSize = sizes.stateSizeInBytes;
        m_denoiserScratchSize = std::max(sizes.withoutOverlapScratchSizeInBytes, sizes.computeIntensitySizeInBytes);
        CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_denoiserState), m_denoiserStateSize));
        CUDA_CHECK(cudaMalloc(reinterpret_cast<void **>(&m_denoiserScratch), m_denoiserScratchSize));

        OPTIX_CHECK(optixDenoiserSetup(m_denoiser, stream, width, height, m_denoiserState, m_denoiserStateSize,
                                       m_denoiserScratch, m_denoiserScratchSize));
        m_denoiserWidth = width;
        m_denoiserHeight = height;
    }

    void OptixTracer::denoise(const DenoiseImages &images, cudaStream_t stream)
    {
        if (!m_denoiser || m_denoiserWidth == 0 || m_denoiserHeight == 0)
        {
            throw std::runtime_error("denoise() called before prepareDenoiser()");
        }

        auto image = [this](const float4 *data)
        {
            OptixImage2D img{};
            img.data = toDevicePtr(data);
            img.width = m_denoiserWidth;
            img.height = m_denoiserHeight;
            img.rowStrideInBytes = m_denoiserWidth * static_cast<unsigned int>(sizeof(float4));
            img.pixelStrideInBytes = static_cast<unsigned int>(sizeof(float4));
            img.format = OPTIX_PIXEL_FORMAT_FLOAT4;
            return img;
        };

        OptixDenoiserLayer layer{};
        layer.input = image(images.noisy);
        layer.output = image(images.output);

        OptixDenoiserGuideLayer guide{};
        guide.albedo = image(images.albedo);
        guide.normal = image(images.normal);

        OPTIX_CHECK(optixDenoiserComputeIntensity(m_denoiser, stream, &layer.input, m_denoiserIntensity,
                                                  m_denoiserScratch, m_denoiserScratchSize));

        OptixDenoiserParams params{};
        params.hdrIntensity = m_denoiserIntensity;
        params.blendFactor = 0.0f; // Fully denoised
        OPTIX_CHECK(optixDenoiserInvoke(m_denoiser, stream, &params, m_denoiserState, m_denoiserStateSize, &guide,
                                        &layer, 1, 0, 0, m_denoiserScratch, m_denoiserScratchSize));
    }
} // namespace meshviewer::optix
