# MeshViewer

MeshViewer is a C++20 framework that loads 3D models and draws them with OpenGL 4.6. It also has an optional **CUDA-OpenGL interop** layer: your CUDA simulation writes vertex positions directly into the buffers OpenGL draws from, and the data never leaves the GPU. An optional **NVIDIA OptiX** path ray traces the same buffers, adding shadows and ambient occlusion.

- **Platforms:** Windows (MSVC, Visual Studio 2026) and Linux (GCC or Clang). macOS is not supported.
- **Libraries:** GLFW, Assimp, FreeType, GLM and Dear ImGui (docking branch) come from vcpkg. GLAD (an OpenGL 4.6 core loader) and tinyfiledialogs are included in `vendor/`.
- **GPU:** OpenGL 4.6 driver support is required. The CUDA interop layer additionally needs an NVIDIA GPU, and OpenGL must run on that GPU. Ray tracing needs an RTX-class GPU for speed. OptiX also runs on older NVIDIA GPUs, but slowly.

---

## 1. Prerequisites

### Windows

| Tool | Notes |
|------|-------|
| Visual Studio 2026 | Workload: **Desktop development with C++**. Its bundled CMake (4.2 or newer) is required for the `Visual Studio 18 2026` generator. |
| Git | |
| [vcpkg](https://github.com/microsoft/vcpkg) | Set the `VCPKG_ROOT` environment variable to its folder |
| CUDA Toolkit *(optional)* | Only for the CUDA interop build. Use a version that officially supports Visual Studio 2026. |
| [OptiX SDK](https://developer.nvidia.com/designworks/optix/download) 7.7 or newer *(optional)* | Only for the ray-tracing build. The installer puts it in `C:\ProgramData\NVIDIA Corporation\OptiX SDK <version>`, where CMake finds it. Elsewhere, set `OptiX_INSTALL_DIR` to its folder. |

```powershell
git clone https://github.com/microsoft/vcpkg $env:USERPROFILE\vcpkg
& $env:USERPROFILE\vcpkg\bootstrap-vcpkg.bat
setx VCPKG_ROOT "$env:USERPROFILE\vcpkg"   # open a new terminal afterwards
```

### Linux (Ubuntu/Debian shown)

```bash
sudo apt install build-essential ninja-build cmake git curl zip unzip tar pkg-config \
     libxinerama-dev libxcursor-dev xorg-dev libglu1-mesa-dev \
     libwayland-dev libxkbcommon-dev wayland-protocols extra-cmake-modules \
     zenity fontconfig
git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh
export VCPKG_ROOT=~/vcpkg      # add to ~/.bashrc
```

You need CMake 3.25 or newer. `zenity` provides the file-open dialog. The CUDA build also needs the CUDA Toolkit (`nvcc`). The OptiX build also needs the OptiX SDK: unpack it and set `OptiX_INSTALL_DIR` to its folder, or put it in `~/NVIDIA-OptiX-SDK-*` or `/opt`.

You don't need to run `vcpkg install` yourself. CMake reads [vcpkg.json](vcpkg.json) and builds the libraries on the first configure, which takes a while once. To pick up newer library versions, run `git pull` in your vcpkg folder.

## 2. Build

The build uses CMake presets from [CMakePresets.json](CMakePresets.json). Each preset builds into `build/<preset>/`.

| Configure preset | Platform | CUDA interop | OptiX ray tracing |
|------------------|----------|--------------|-------------------|
| `windows-msvc` | Windows, Visual Studio 2026 | off | off |
| `windows-msvc-cuda` | Windows, Visual Studio 2026 | **on** | off |
| `windows-msvc-optix` | Windows, Visual Studio 2026 | **on** | **on** |
| `linux-gcc` / `linux-clang` | Linux, Ninja Multi-Config | off | off |
| `linux-gcc-cuda` | Linux, GCC | **on** | off |
| `linux-gcc-optix` | Linux, GCC | **on** | **on** |

### Windows

From a **Developer PowerShell for VS 2026**:

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-debug        # or windows-release

# With CUDA interop:
cmake --preset windows-msvc-cuda
cmake --build --preset windows-cuda-debug   # or windows-cuda-release

# With CUDA interop and OptiX ray tracing:
cmake --preset windows-msvc-optix
cmake --build --preset windows-optix-debug  # or windows-optix-release
```

You can also open the solution that CMake generates in `build/windows-msvc/`, or open the repo folder in Visual Studio and pick a preset.

Debug builds open a console window for log output. Release builds are plain Windows GUI apps, so errors appear in a message box.

### Linux

```bash
cmake --preset linux-gcc
cmake --build --preset linux-debug          # or linux-release

# With CUDA interop:
cmake --preset linux-gcc-cuda
cmake --build --preset linux-cuda-debug

# With CUDA interop and OptiX ray tracing:
cmake --preset linux-gcc-optix
cmake --build --preset linux-optix-debug
```

### CUDA build options

- By default, CUDA code is compiled for the GPU in this machine (`CMAKE_CUDA_ARCHITECTURES=native`). To target other GPUs, set it explicitly, for example `cmake --preset windows-msvc-cuda -DCMAKE_CUDA_ARCHITECTURES="86;89"`.
- The OptiX device programs in [src/optix/device/](src/optix/device/) are compiled to PTX for `compute_75` (`MESHVIEWER_OPTIX_PTX_ARCH`), which OptiX compiles for your GPU at startup. The PTX is copied to `ptx/` next to the executable.
- The output folder, e.g. `build/windows-msvc/Debug/`, contains `MeshViewer.exe`, the vcpkg DLLs, and copies of `shaders/` and `examples/`.

## 3. Run

The viewer finds `shaders/` and `examples/` next to its executable, so you can start it from any folder.

```powershell
build\windows-msvc\Debug\MeshViewer.exe                       # loads examples/skyscraper.obj
build\windows-msvc\Debug\MeshViewer.exe examples\teapot.obj   # load a specific model
build\windows-msvc\Debug\MeshViewer.exe "D:\models\part.stl"
```

```bash
./build/linux-gcc/Debug/MeshViewer examples/teapot.obj
```

In VS Code, [.vscode/launch.json](.vscode/launch.json) has Debug and Release configurations for two builds:

- **Launch MeshViewer (CUDA Debug/Release)** runs the `windows-msvc-cuda` build.
- **Launch MeshViewer (OptiX Debug/Release)** runs the `windows-msvc-optix` build.

Build the matching preset first, for example `windows-optix-release`.

## 4. Loading models

There are three ways to load a model:

1. **Command line:** pass the file path as the first argument.
2. **Keyboard:** press **I** to open a file dialog.
3. **Context menu:** right-click empty space and choose **Import Model (I)**.

The dialog lists OBJ, STL, PLY, OFF, FBX, glTF/GLB, DAE and 3DS. Any other format Assimp can read can be opened from the command line. If a file has no triangles or can't be read, an error dialog appears and the current model stays loaded.

Sample models in `examples/`: `cube.obj`, `teapot.obj`, `airboat.obj`, `minicooper.obj`, `skyscraper.obj`, `skyscraper.stl`.

## 5. Driving the model from CUDA

With a `*-cuda` preset, the viewer maps the model's OpenGL vertex buffers into CUDA every frame. It hands your simulation raw device pointers to them, unmaps them, and draws. **No data is copied to or from the CPU.**

```
           +-------------------------- GPU memory ---------------------------+
  load --> | GL position buffer  <--- your CUDA kernels write here ---+      |
           | GL normal buffer    <--- normals recomputed on the GPU   |      |
           | GL index buffer     ---> read-only for CUDA              |      |
           +--------------------------------------------------------- | ----+
                 |  OpenGL draws the same buffers                     |
                 v                                                     |
              screen                         ISimulation::step(time, dt, meshes, stream)
```

### Writing your own simulation

1. Create a class that derives from `meshviewer::ISimulation` ([src/cuda/ISimulation.h](src/cuda/ISimulation.h)). Put the host code in `src/cuda/*.cpp` and the kernels in `src/cuda/*.cu`; CMake picks up new files in that folder automatically.
2. Implement the methods you need:
   - `onModelLoaded(meshes, info, stream)`: allocate your per-mesh device state, such as velocities.
   - `step(time, dt, meshes, stream)`: launch kernels that write `meshes[i].positions`.
   - `reset(meshes, stream)`: reset your state. The viewer has already restored the rest pose.
   - `drawUi()`: optional ImGui controls.
3. Install it in [src/main.cpp](src/main.cpp) in place of the example:
   ```cpp
   viewer.setSimulation(std::make_unique<MySimulation>());
   ```

Each `DeviceMeshView` ([src/cuda/DeviceMesh.h](src/cuda/DeviceMesh.h)) holds these fields:

| Field | Access | Meaning |
|-------|--------|---------|
| `positions` | read/write | `float3[vertexCount]`, the vertex positions OpenGL draws |
| `normals` | read/write | `float3[vertexCount]` |
| `indices` | read | `uint32_t[indexCount]`, a triangle list |
| `restPositions`, `restNormals` | read | the geometry as loaded |

Rules for simulation code:

- Enqueue all work on the `stream` you are given. Unmapping makes OpenGL wait for that stream, so you don't need `cudaDeviceSynchronize()`.
- The mapped pointers (`positions`, `normals`, `indices`) are only valid during the call that received them. Don't store them; keep your own buffers for persistent state.
- By default the viewer recomputes smooth normals after every step. If your `step()` writes normals itself, return `false` from `wantsNormalRecompute()`.
- Models are loaded with welded vertices, so neighboring triangles share vertices and the surface stays connected when it deforms. Hard edges stored in the file (different normals at the same position) stay as separate vertices.

[WaveSimulation](src/cuda/WaveSimulation.cpp) with [WaveKernels.cu](src/cuda/WaveKernels.cu) is a short, complete example to copy from.

## 6. Ray tracing with OptiX

With a `*-optix` preset, press **O** (or right-click → **Ray Tracing**) to switch between rasterization and ray tracing. The ray tracer uses the same OpenGL buffers as the simulation, mapped into CUDA, so a running simulation is ray traced live. No geometry is copied.

Each frame it does the following:

1. Maps the model's vertex and index buffers and two OpenGL pixel buffers into CUDA.
2. Builds the acceleration structure (BVH) when a model is loaded. When the simulation moves vertices, it **refits** the BVH, which is fast.
3. Traces one sample per pixel. It uses the same studio lights as the raster shader and adds a hard shadow from the key light and ambient occlusion.
4. Composites the result over the background and writes the surface depth, so the grid and axes widget still sort correctly against the model.

Samples accumulate while nothing changes. Moving the camera, changing a setting, or a simulation step restarts the accumulation. Tracing stops at the sample limit, after which the converged image costs nothing per frame.

A single sample per pixel is noisy, because each pixel's one ambient-occlusion ray is either blocked or not. The window therefore lets you choose what to show while things move: the raster view, a denoised ray-traced image, or the raw samples.

The **Ray Tracing (OptiX)** window has these settings (right-click → **Toggle Ray Tracing Window**):

| Setting | Effect |
|---------|--------|
| While the camera or model moves | **Ray trace + AI denoiser** (default): every frame is ray traced and cleaned by the OptiX denoiser, using albedo and normal guide images. **Rasterize, ray trace when still**: moving frames are rasterized. Once still, the denoised ray-traced image appears after *Show after samples* samples (4 by default). **Ray trace, raw samples**: no denoising, so moving frames show ambient-occlusion speckle. |
| Key-light shadows | Hard shadow from the main light |
| Ambient occlusion / AO radius | Darkens creases and contact areas. The radius is a fraction of the model's bounding-box size. |
| Max samples | Number of samples per pixel to accumulate (anti-aliasing and AO noise) |
| Rebuild BVH when geometry moves | Rebuilds the BVH instead of refitting it. Use this after large deformations, where a refit BVH traces slowly. |

The ray tracer always shows the shaded model; the wireframe view modes apply only to rasterization. The code is in [src/optix/](src/optix/):

- [RayTracedView](src/optix/RayTracedView.cpp) handles the OpenGL side: pixel buffers, accumulation, compositing and the UI.
- [OptixTracer](src/optix/OptixTracer.cpp) handles OptiX: the pipeline, the SBT, and building and refitting the BVH.
- [RayPrograms.cu](src/optix/device/RayPrograms.cu) holds the device programs.

## 7. Controls

### Mouse

| Input | Action |
|-------|--------|
| Left drag | Orbit camera |
| Middle drag | Pan camera |
| Scroll wheel | Zoom |
| Right-click | Context menu (view mode, theme, grid, axes, import, windows) |
| Click a label on the axes widget | Snap the view to that axis; click again to flip |

### Keyboard

| Key | Action |
|-----|--------|
| **I** | Import a model (file dialog) |
| **A** | Auto-center and orient the model |
| **V** | Cycle view mode: Shaded → Wireframe → Shaded with edges |
| **L** | Toggle lighting |
| **P** | Toggle perspective / orthographic projection |
| **C** | Toggle the axes widget |
| **B** | Toggle light / dark theme |
| **D** | Toggle the camera debug window |
| **T** | Toggle the camera control window |
| **S** | Toggle the Simulation window *(CUDA build)* |
| **Space** | Play / pause the simulation *(CUDA build)* |
| **R** | Reset the simulation to the rest pose *(CUDA build)* |
| **O** | Toggle OptiX ray tracing *(OptiX build)* |

## 8. Configuration

| Setting | Effect |
|---------|--------|
| `MESHVIEWER_FONT` environment variable | Path to a `.ttf` file for the axis labels. By default the viewer uses Segoe UI on Windows and the fontconfig sans-serif font on Linux. |
| Theme → Default | Follows the OS light/dark setting (the Windows app theme, or GNOME/GTK `color-scheme`) |

## 9. Troubleshooting

| Symptom | Fix |
|---------|-----|
| `Could not create an OpenGL 4.6 window` | Update the GPU driver. On Linux with Mesa, check `glxinfo -B` for the OpenGL core version. |
| `Could not find a package configuration file provided by "glfw3"` (or assimp, imgui, …) | `VCPKG_ROOT` isn't set, or the configure step didn't use a preset. Run `cmake --preset …`. |
| CMake doesn't know the `Visual Studio 18 2026` generator | Use the CMake bundled with Visual Studio 2026 (from the Developer PowerShell), or install CMake 4.2 or newer. |
| `nvcc` rejects the MSVC version | Install a CUDA Toolkit release that supports Visual Studio 2026. |
| Simulation window says *No CUDA device shares the OpenGL context* | OpenGL is running on the integrated GPU. In the NVIDIA Control Panel, set MeshViewer to use the high-performance NVIDIA processor. On Linux PRIME systems, run with `__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia`. |
| `OptiX SDK not found` when configuring | Set `OptiX_INSTALL_DIR` to the SDK folder (the one that contains `include/optix.h`), for example `cmake --preset windows-msvc-optix -DOptiX_INSTALL_DIR="C:/ProgramData/NVIDIA Corporation/OptiX SDK 9.0.0"`. |
| Ray Tracing window says *optixInit failed* | The NVIDIA driver is too old for the OptiX SDK you built against. Update the driver. |
| Ray Tracing window says *ptx/RayPrograms.ptx not found* | The PTX wasn't copied next to the executable. Rebuild the `*-optix` preset. |
| Axis labels are missing | No font was found. Set `MESHVIEWER_FONT`, or install `fonts-dejavu-core` on Linux. |
| Missing `glfw3.dll` / `assimp-*.dll` | Run the executable from its build folder, where vcpkg copies the DLLs. |
