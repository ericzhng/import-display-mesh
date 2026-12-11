# MeshViewer

A small C++17 / OpenGL 3.3 3D model viewer. It uses Assimp to load meshes, GLFW for the window, and Dear ImGui (docking branch) for the UI.

> The build is currently set up for **Windows + Visual Studio 2022 + vcpkg**. `CMakeLists.txt` links Windows system libraries (`Comdlg32`, `Shell32`, `User32`), and the text renderer loads `C:/Windows/Fonts/calibri.ttf`.

---

## 1. Prerequisites

| Tool | Notes |
|------|-------|
| Visual Studio 2022 (or Build Tools) | Install the "Desktop development with C++" workload |
| CMake ≥ 3.10 | The version bundled with VS works |
| Git | |
| [vcpkg](https://github.com/microsoft/vcpkg) | Set the `VCPKG_ROOT` environment variable to its folder |

### Install the system libraries with vcpkg

```powershell
git clone https://github.com/microsoft/vcpkg $env:USERPROFILE\vcpkg
& $env:USERPROFILE\vcpkg\bootstrap-vcpkg.bat
setx VCPKG_ROOT "$env:USERPROFILE\vcpkg"     # open a new terminal afterwards

& $env:VCPKG_ROOT\vcpkg install glfw3 assimp freetype --triplet x64-windows
```

## 2. Third-party sources in `vendor/`

The build compiles these libraries from source out of `vendor/`:

| Folder | Library | In git? |
|--------|---------|---------|
| `vendor/glad` | GLAD (OpenGL 3.3 core loader) | yes |
| `vendor/tinyfiledialogs` | tinyfiledialogs | yes |
| `vendor/glm` | GLM | **no**, you must fetch it |
| `vendor/imgui` | Dear ImGui, **docking** branch | **no**, you must fetch it |

On a fresh clone, run these from the repo root:

```powershell
git clone --depth 1 https://github.com/g-truc/glm.git vendor/glm
git clone --depth 1 -b docking https://github.com/ocornut/imgui.git vendor/imgui
```

You need the docking branch: the app enables `ImGuiConfigFlags_DockingEnable` and multi-viewports, and the `master` branch does not have them.

## 3. Build

### Option A: CMake preset (recommended)

`CMakePresets.json` defines a `vcpkg` preset. It uses the Visual Studio 17 2022 generator, writes to `build/`, and takes the vcpkg toolchain from `VCPKG_ROOT`.

```powershell
cmake --preset vcpkg
cmake --build build --config Debug      # or --config Release
```

### Option B: manual

```powershell
mkdir build
cd build
cmake .. -G "Visual Studio 17 2022" -A x64 `
      -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build . --config Debug
```

You can also open `build/MeshViewer.sln` in Visual Studio and build from there.

After a build, `build/Debug/` (or `build/Release/`) contains:

```
MeshViewer.exe
shaders/      <- copied automatically after each build
examples/     <- sample models, copied automatically
*.dll         <- glfw / assimp / freetype, copied by vcpkg
```

## 4. Run

The app loads `shaders/...` and `examples/...` relative to the **current working directory**. Run it from the folder that contains the exe:

```powershell
cd build\Debug
.\MeshViewer.exe                          # loads examples/skyscraper.obj by default
.\MeshViewer.exe examples\teapot.obj      # load a specific model
.\MeshViewer.exe "D:\models\part.stl"     # absolute paths work too
```

In VS Code, the **Launch MeshViewer** configuration in `.vscode/launch.json` runs `build/Debug/MeshViewer.exe` with `examples/cube.obj`, with the working directory set to the repo root. This works because the repo root also has `shaders/` and `examples/` folders.

## 5. Loading models

There are three ways to load a model:

1. **Command line:** pass the path as the first argument (see above).
2. **Keyboard:** press **I** to open a file dialog.
3. **Context menu:** right-click empty space and choose **Import Model (I)**.

The file dialog filters for `*.obj` and `*.stl`. Assimp can read many other formats (FBX, PLY, glTF, 3DS, …), and you can open them by passing the path on the command line.

Sample models in `examples/`: `cube.obj`, `teapot.obj`, `airboat.obj`, `minicooper.obj`, `skyscraper.obj`, `skyscraper.stl`.

## 6. Controls

### Mouse

| Input | Action |
|-------|--------|
| Left drag | Orbit camera |
| Middle drag | Pan camera |
| Scroll wheel | Zoom |
| Right-click | Context menu (view mode, theme, grid, axes, import, …) |
| Click an axis on the axes widget | Snap the view to that axis |

### Keyboard

| Key | Action |
|-----|--------|
| **I** | Import a model (file dialog) |
| **A** | Auto-center and orient the model |
| **V** | Cycle view mode: Shaded → Wireframe → Shaded with edges |
| **L** | Toggle lighting |
| **P** | Toggle perspective / orthographic projection |
| **C** | Toggle the axes widget |
| **B** | Toggle light / dark background theme |
| **D** | Toggle the debug window |
| **T** | Toggle the camera window |

## 7. Troubleshooting

| Symptom | Fix |
|---------|-----|
| `Could not find package glfw3 / assimp / Freetype` | Check that `VCPKG_ROOT` is set and the toolchain file is passed. Run `vcpkg install` for the x64 triplet. |
| `add_subdirectory given source "vendor/glm" which is not an existing directory` | Clone GLM into `vendor/glm` (section 2). |
| `imgui.cpp` not found, or `ImGuiConfigFlags_DockingEnable` undeclared | Clone the ImGui **docking** branch into `vendor/imgui`. |
| Window opens but the model is missing, with shader errors in the console | All shaders load from `shaders/` relative to the working directory. Run from the exe's folder or the repo root. |
| `Could not find specified model path` | The path is resolved against the working directory. Use an absolute path, or `cd` into `build\Debug`. |
| Missing `glfw3.dll` / `assimp-*.dll` | Run the exe from `build\Debug`, where vcpkg copies the DLLs. |
