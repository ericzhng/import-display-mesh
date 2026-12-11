cmake_minimum_required(VERSION 3.25)

option(MESHVIEWER_ENABLE_CUDA "Build the CUDA-OpenGL interop layer and the example simulation" OFF)
option(MESHVIEWER_ENABLE_OPTIX "Build the OptiX ray-tracing path (needs MESHVIEWER_ENABLE_CUDA and the OptiX SDK)" OFF)

project(MeshViewer VERSION 0.2.0 LANGUAGES C CXX)

if(APPLE)
    message(FATAL_ERROR "MeshViewer supports Windows and Linux only (OpenGL 4.6 is not available on macOS).")
endif()

if(MESHVIEWER_ENABLE_OPTIX AND NOT MESHVIEWER_ENABLE_CUDA)
    message(FATAL_ERROR "MESHVIEWER_ENABLE_OPTIX requires MESHVIEWER_ENABLE_CUDA=ON.")
endif()

# --- Optional CUDA language setup ---
# Must run before any target is created: targets copy CMAKE_CUDA_ARCHITECTURES
# into their CUDA_ARCHITECTURES property when they are created.
if(MESHVIEWER_ENABLE_CUDA)
    # "native" = the GPUs in this machine. NOT (rather than NOT DEFINED) also
    # replaces an empty value cached by an earlier configure.
    if(NOT CMAKE_CUDA_ARCHITECTURES)
        set(CMAKE_CUDA_ARCHITECTURES native CACHE STRING "CUDA architectures to compile for" FORCE)
    endif()
    enable_language(CUDA)
    find_package(CUDAToolkit REQUIRED)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Third-party packages (provided by vcpkg, see vcpkg.json) ---
find_package(glfw3 CONFIG REQUIRED)
find_package(assimp CONFIG REQUIRED)
find_package(Freetype REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

# --- Vendored C libraries ---
# GLAD: OpenGL 4.6 core loader, generated with glad 0.1.36.
add_library(glad STATIC vendor/glad/src/glad.c)
target_include_directories(glad PUBLIC vendor/glad/include)
target_link_libraries(glad PUBLIC ${CMAKE_DL_LIBS})

# tinyfiledialogs: native file/message dialogs (Win32 on Windows, zenity/kdialog on Linux).
add_library(tinyfiledialogs STATIC vendor/tinyfiledialogs/tinyfiledialogs.c)
target_include_directories(tinyfiledialogs PUBLIC vendor/tinyfiledialogs)
if(WIN32)
    target_link_libraries(tinyfiledialogs PRIVATE comdlg32 ole32 shell32 user32)
endif()

# --- Viewer executable ---
file(GLOB MESHVIEWER_SOURCES CONFIGURE_DEPENDS src/*.cpp)
file(GLOB MESHVIEWER_HEADERS CONFIGURE_DEPENDS src/*.h)

add_executable(MeshViewer ${MESHVIEWER_SOURCES} ${MESHVIEWER_HEADERS})

target_include_directories(MeshViewer PRIVATE src)

target_link_libraries(MeshViewer PRIVATE
    glad
    tinyfiledialogs
    glfw
    glm::glm
    assimp::assimp
    Freetype::Freetype
    imgui::imgui
)

# GLAD provides the GL declarations; stop GLFW from including system GL headers.
target_compile_definitions(MeshViewer PRIVATE GLFW_INCLUDE_NONE)

if(WIN32)
    # _CRT_SECURE_NO_WARNINGS: std::getenv is used read-only and is portable.
    target_compile_definitions(MeshViewer PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
endif()

if(MSVC)
    target_compile_options(MeshViewer PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:/W3;/permissive-;/utf-8;/Zc:__cplusplus>")
    # Debug builds keep a console for log output; other configurations are
    # plain Win32 GUI apps that still use the standard main() entry point.
    target_link_options(MeshViewer PRIVATE
        $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>
        $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>
    )
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT MeshViewer)
else()
    target_compile_options(MeshViewer PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>")
endif()

# --- Optional CUDA-OpenGL interop layer (target part) ---
if(MESHVIEWER_ENABLE_CUDA)
    file(GLOB MESHVIEWER_CUDA_SOURCES CONFIGURE_DEPENDS src/cuda/*.cpp src/cuda/*.cu src/cuda/*.h)
    target_sources(MeshViewer PRIVATE ${MESHVIEWER_CUDA_SOURCES})
    target_link_libraries(MeshViewer PRIVATE CUDA::cudart)
    target_compile_definitions(MeshViewer PRIVATE MESHVIEWER_WITH_CUDA=1)
    set_target_properties(MeshViewer PROPERTIES
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}"
        CUDA_STANDARD 20
        CUDA_STANDARD_REQUIRED ON)
    if(MSVC)
        # Forward the host-compiler flags that nvcc does not understand directly.
        target_compile_options(MeshViewer PRIVATE $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/utf-8>)
    endif()
endif()

# --- Optional OptiX ray-tracing path ---
if(MESHVIEWER_ENABLE_OPTIX)
    # The OptiX SDK is header-only; the implementation ships with the NVIDIA
    # driver. Point OptiX_INSTALL_DIR (CMake or environment variable) at the
    # SDK, or let the search below find the newest default install.
    set(_optix_hints "${OptiX_INSTALL_DIR}" "$ENV{OptiX_INSTALL_DIR}" "$ENV{OPTIX_ROOT}")
    if(WIN32)
        file(GLOB _optix_sdks "C:/ProgramData/NVIDIA Corporation/OptiX SDK *")
    else()
        file(GLOB _optix_sdks "$ENV{HOME}/NVIDIA-OptiX-SDK-*" "/opt/NVIDIA-OptiX-SDK-*" "/opt/optix*")
    endif()
    list(SORT _optix_sdks COMPARE NATURAL ORDER DESCENDING)
    find_path(OptiX_INCLUDE_DIR
        NAMES optix.h optix_stubs.h optix_function_table_definition.h
        HINTS ${_optix_hints}
        PATHS ${_optix_sdks}
        PATH_SUFFIXES include
        NO_DEFAULT_PATH)
    if(NOT OptiX_INCLUDE_DIR)
        message(FATAL_ERROR
            "OptiX SDK not found. Install it from https://developer.nvidia.com/designworks/optix/download "
            "and set OptiX_INSTALL_DIR to its folder (the one that contains include/optix.h).")
    endif()
    message(STATUS "OptiX headers: ${OptiX_INCLUDE_DIR}")

    # Device programs are compiled to PTX, which OptiX compiles for the GPU
    # at startup. A virtual architecture keeps one PTX valid on newer GPUs.
    set(MESHVIEWER_OPTIX_PTX_ARCH "75-virtual" CACHE STRING
        "CUDA architecture for the OptiX PTX (a single virtual architecture)")
    add_library(MeshViewerOptixPrograms OBJECT src/optix/device/RayPrograms.cu)
    target_include_directories(MeshViewerOptixPrograms PRIVATE "${OptiX_INCLUDE_DIR}" src)
    set_target_properties(MeshViewerOptixPrograms PROPERTIES
        CUDA_PTX_COMPILATION ON
        CUDA_ARCHITECTURES "${MESHVIEWER_OPTIX_PTX_ARCH}"
        CUDA_STANDARD 17
        CUDA_STANDARD_REQUIRED ON)
    target_compile_options(MeshViewerOptixPrograms PRIVATE --use_fast_math -lineinfo)

    file(GLOB MESHVIEWER_OPTIX_SOURCES CONFIGURE_DEPENDS src/optix/*.cpp src/optix/*.h)
    target_sources(MeshViewer PRIVATE ${MESHVIEWER_OPTIX_SOURCES})
    target_include_directories(MeshViewer PRIVATE "${OptiX_INCLUDE_DIR}")
    target_compile_definitions(MeshViewer PRIVATE MESHVIEWER_WITH_OPTIX=1)
    # optix_stubs.h loads the driver's OptiX library at runtime.
    target_link_libraries(MeshViewer PRIVATE ${CMAKE_DL_LIBS})
    add_dependencies(MeshViewer MeshViewerOptixPrograms)

    add_custom_command(TARGET MeshViewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MeshViewer>/ptx"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_OBJECTS:MeshViewerOptixPrograms>" "$<TARGET_FILE_DIR:MeshViewer>/ptx"
        COMMAND_EXPAND_LISTS
        COMMENT "Copying OptiX PTX to the output directory..."
    )
endif()

# --- Runtime resources ---
# The viewer locates shaders/ and examples/ next to its executable.
add_custom_command(TARGET MeshViewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:MeshViewer>/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/examples" "$<TARGET_FILE_DIR:MeshViewer>/examples"
    COMMENT "Copying shaders and example models to the output directory..."
)
