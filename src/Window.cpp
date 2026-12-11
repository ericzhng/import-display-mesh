#include "Window.h"
#include "Style.h"

#include <iostream>
#include <iterator>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

namespace
{
    void glfwErrorCallback(int code, const char *description)
    {
        std::cerr << "GLFW error " << code << ": " << description << std::endl;
    }

    void APIENTRY glDebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
                                  GLsizei /*length*/, const GLchar *message, const void * /*userParam*/)
    {
        if (severity == GL_DEBUG_SEVERITY_NOTIFICATION)
        {
            return;
        }
        const char *severityText = severity == GL_DEBUG_SEVERITY_HIGH     ? "HIGH"
                                   : severity == GL_DEBUG_SEVERITY_MEDIUM ? "MEDIUM"
                                                                          : "LOW";
        std::cerr << "[GL " << severityText << "] source=0x" << std::hex << source
                  << " type=0x" << type << std::dec << " id=" << id << ": " << message << std::endl;
    }
} // namespace

Window::Window(int width, int height, const std::string &title)
    : window(nullptr), eventHandler(nullptr), width(width), height(height), title(title) {}

Window::~Window()
{
    if (imguiInitialized)
    {
        shutdownImGui();
    }
    if (window)
    {
        glfwDestroyWindow(window);
    }
    if (glfwInitialized)
    {
        glfwTerminate();
    }
}

bool Window::init()
{
    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit())
    {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return false;
    }
    glfwInitialized = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE); // Grow the window on high-DPI monitors
#ifndef NDEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window)
    {
        std::cerr << "Failed to create a GLFW window with an OpenGL 4.6 core context. "
                     "Update the GPU driver; OpenGL 4.6 is required."
                  << std::endl;
        return false;
    }
    glfwMakeContextCurrent(window);
    glfwSetWindowUserPointer(window, this);
    glfwSwapInterval(1); // vsync

    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetScrollCallback(window, scroll_callback);
    glfwSetKeyCallback(window, key_callback);
    glfwSetMouseButtonCallback(window, mouse_button_callback);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        std::cerr << "Failed to initialize GLAD" << std::endl;
        return false;
    }
    if (!GLAD_GL_VERSION_4_6)
    {
        std::cerr << "OpenGL 4.6 is required, but the driver reports " << glGetString(GL_VERSION) << std::endl;
        return false;
    }

    std::cout << "OpenGL " << glGetString(GL_VERSION) << " on " << glGetString(GL_RENDERER) << std::endl;
    enableDebugOutput();
    return true;
}

void Window::enableDebugOutput()
{
    GLint flags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    if (!(flags & GL_CONTEXT_FLAG_DEBUG_BIT))
    {
        return;
    }
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS); // Report errors on the call that caused them
    glDebugMessageCallback(glDebugCallback, nullptr);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);

    // Mute known-harmless driver messages.
    // 131139 (NVIDIA): "A non-fullscreen clear caused a fallback from CSAA to
    // MSAA", triggered by the axes widget clearing depth in its small viewport.
    const GLuint mutedIds[] = {131139};
    glDebugMessageControl(GL_DEBUG_SOURCE_API, GL_DEBUG_TYPE_PERFORMANCE, GL_DONT_CARE,
                          static_cast<GLsizei>(std::size(mutedIds)), mutedIds, GL_FALSE);
}

void Window::initImGui()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();

    io.IniFilename = nullptr; // Do not write imgui.ini next to the executable

    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

    setOSFriendlyStyle();

    ImGuiStyle &style = ImGui::GetStyle();
    // When viewports are enabled, platform windows should look identical to regular ones.
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        style.WindowRounding = 0.0f;
        style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    }

    // Scale the UI for the monitor's DPI (e.g. 1.5 at 150% Windows scaling).
    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(window, &xscale, &yscale);
    if (xscale > 0.0f && xscale != 1.0f)
    {
        style.ScaleAllSizes(xscale);
#if IMGUI_VERSION_NUM >= 19200
        style.FontScaleDpi = xscale;
#else
        io.FontGlobalScale = xscale;
#endif
    }

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");
    imguiInitialized = true;
}

void Window::shutdownImGui()
{
    if (!imguiInitialized)
    {
        return;
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    imguiInitialized = false;
}

bool Window::shouldClose() const { return glfwWindowShouldClose(window); }
void Window::swapBuffers() { glfwSwapBuffers(window); }
void Window::pollEvents() { glfwPollEvents(); }
void Window::waitEvents() { glfwWaitEvents(); }
void Window::close() { glfwSetWindowShouldClose(window, true); }
void Window::setEventHandler(IEventHandler *handler) { eventHandler = handler; }

void Window::getFramebufferSize(int &outWidth, int &outHeight) const
{
    glfwGetFramebufferSize(window, &outWidth, &outHeight);
}

bool Window::isMinimized() const
{
    int w = 0, h = 0;
    glfwGetFramebufferSize(window, &w, &h);
    return w == 0 || h == 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED);
}

// Static Callbacks
void Window::framebuffer_size_callback(GLFWwindow *w, int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return; // Minimized: keep the last valid size
    }
    glViewport(0, 0, width, height);
    Window *win = static_cast<Window *>(glfwGetWindowUserPointer(w));
    if (win)
    {
        win->width = width;
        win->height = height;
        if (win->eventHandler)
            win->eventHandler->onResize(width, height);
    }
}

void Window::key_callback(GLFWwindow *w, int key, int /*scancode*/, int action, int /*mods*/)
{
    if (ImGui::GetIO().WantCaptureKeyboard)
    {
        return;
    }

    Window *win = static_cast<Window *>(glfwGetWindowUserPointer(w));
    if (win && win->eventHandler)
        win->eventHandler->onKey(key, action);
}

void Window::mouse_callback(GLFWwindow *w, double xpos, double ypos)
{
    if (ImGui::GetIO().WantCaptureMouse)
    {
        return;
    }

    Window *win = static_cast<Window *>(glfwGetWindowUserPointer(w));
    if (win && win->eventHandler)
    {
        bool left = glfwGetMouseButton(w, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        bool middle = glfwGetMouseButton(w, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
        win->eventHandler->onMouseMove(static_cast<float>(xpos), static_cast<float>(ypos), left, middle);
    }
}

void Window::scroll_callback(GLFWwindow *w, double /*xoffset*/, double yoffset)
{
    if (ImGui::GetIO().WantCaptureMouse)
    {
        return;
    }

    Window *win = static_cast<Window *>(glfwGetWindowUserPointer(w));
    if (win && win->eventHandler)
        win->eventHandler->onScroll(static_cast<float>(yoffset));
}

void Window::mouse_button_callback(GLFWwindow *w, int button, int action, int /*mods*/)
{
    if (ImGui::GetIO().WantCaptureMouse)
    {
        return;
    }

    Window *win = static_cast<Window *>(glfwGetWindowUserPointer(w));
    if (win && win->eventHandler)
    {
        double xpos, ypos;
        glfwGetCursorPos(w, &xpos, &ypos);
        win->eventHandler->onMouseButton(button, action, xpos, ypos);
    }
}
