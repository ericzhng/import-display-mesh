#include "Window.h"
#include "Viewer.h"
#include "Platform.h"
#include "Style.h"

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

// ImGui
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#ifdef MESHVIEWER_WITH_CUDA
#include "cuda/WaveSimulation.h"
#endif

#ifdef _WIN32
// Ask hybrid-GPU laptops to run this program on the discrete GPU. CUDA-OpenGL
// interop needs OpenGL to run on the NVIDIA GPU.
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace
{
    int runViewer(int argc, char *argv[])
    {
        Window window(1280, 800, "MeshViewer");
        if (!window.init())
        {
            platform::showErrorMessage("MeshViewer",
                                       "Could not create an OpenGL 4.6 window. "
                                       "Make sure the GPU driver is up to date.");
            return -1;
        }

        window.initImGui();

        // The OS may scale the window on high-DPI monitors, so take the real
        // framebuffer size instead of the requested window size.
        int fbWidth = 0, fbHeight = 0;
        window.getFramebufferSize(fbWidth, fbHeight);

        Viewer viewer(fbWidth, fbHeight);
        window.setEventHandler(&viewer);
        viewer.init();

#ifdef MESHVIEWER_WITH_CUDA
        // Install the CUDA simulation that drives the model. Replace
        // WaveSimulation with your own meshviewer::ISimulation implementation.
        viewer.setSimulation(std::make_unique<meshviewer::WaveSimulation>());
#endif

        // Relative paths on the command line are resolved against the current
        // directory; the default sample is found next to the executable.
        const std::string modelPath = argc > 1
                                          ? std::string(argv[1])
                                          : platform::resourcePath("examples/skyscraper.obj").string();

        if (!std::filesystem::exists(modelPath))
        {
            std::cerr << "Warning: Could not find model: " << std::filesystem::absolute(modelPath).string() << std::endl;
            std::cerr << "Usage: " << argv[0] << " <path_to_model>" << std::endl;
        }
        else
        {
            viewer.loadModel(modelPath);
        }

        while (!window.shouldClose())
        {
            // Sleep while minimized instead of rendering into a 0x0 framebuffer.
            if (window.isMinimized())
            {
                window.waitEvents();
                continue;
            }

            if (updateThemeIfChanged())
            {
                viewer.setBackgroundTheme(g_isDarkMode);
            }
            window.pollEvents();

            // Start the Dear ImGui frame
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();

            viewer.render(); // Render scene and ImGui windows

            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            // Update and Render additional Platform Windows
            ImGuiIO &io = ImGui::GetIO();
            if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
            {
                GLFWwindow *backup_current_context = glfwGetCurrentContext();
                ImGui::UpdatePlatformWindows();
                ImGui::RenderPlatformWindowsDefault();
                glfwMakeContextCurrent(backup_current_context);
            }

            window.swapBuffers();
        }

        // Viewer (and its GL objects) is destroyed before Window tears down the
        // context, because it was declared after it.
        window.shutdownImGui();
        return 0;
    }
} // namespace

int main(int argc, char *argv[])
{
    try
    {
        return runViewer(argc, argv);
    }
    catch (const std::exception &e)
    {
        platform::showErrorMessage("MeshViewer - fatal error", e.what());
        return -2;
    }
    catch (...)
    {
        platform::showErrorMessage("MeshViewer - fatal error", "An unknown exception occurred.");
        return -3;
    }
}
