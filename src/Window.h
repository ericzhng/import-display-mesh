#pragma once

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <string>
#include "IEventHandler.h"

class Window
{
public:
    Window(int width, int height, const std::string &title);
    ~Window();

    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    bool init();
    void initImGui();
    void shutdownImGui();
    bool shouldClose() const;
    void swapBuffers();
    void pollEvents();
    void waitEvents();
    void close();

    int getWidth() const { return width; }
    int getHeight() const { return height; }
    GLFWwindow *getHandle() const { return window; }

    // Size of the drawable area in pixels; differs from the requested window
    // size when the OS scales the window for a high-DPI monitor.
    void getFramebufferSize(int &outWidth, int &outHeight) const;
    bool isMinimized() const;

    // Sets the handler for input and window events.
    void setEventHandler(IEventHandler *handler);

private:
    GLFWwindow *window;
    IEventHandler *eventHandler;
    int width;
    int height;
    std::string title;
    bool glfwInitialized = false;
    bool imguiInitialized = false;

    void enableDebugOutput();

    // Static callbacks
    static void framebuffer_size_callback(GLFWwindow *window, int width, int height);
    static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mods);
    static void mouse_callback(GLFWwindow *window, double xpos, double ypos);
    static void scroll_callback(GLFWwindow *window, double xoffset, double yoffset);
    static void mouse_button_callback(GLFWwindow *window, int button, int action, int mods);
};
