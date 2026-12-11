#pragma once

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <memory>
#include <string>

#include "Camera.h"
#include "Shader.h"
#include "Model.h"
#include "Background.h"
#include "AxesWidget.h"
#include "IEventHandler.h"
#include "UiRenderer.h"
#include "CameraAnimator.h"

#ifdef MESHVIEWER_WITH_CUDA
namespace meshviewer
{
    class CudaInteropHost;
    class ISimulation;
}
#endif
#ifdef MESHVIEWER_WITH_OPTIX
namespace meshviewer::optix
{
    class RayTracedView;
}
#endif

class Viewer : public IEventHandler, public IAxesWidgetListener
{
public:
    Viewer(int width, int height);
    ~Viewer();

    void init();
    // Loads a model; on failure the current model stays and false is returned.
    bool loadModel(const std::string &path);
    void render();

    // Input Handling - implementing IEventHandler
    void onResize(int width, int height) override;
    void onKey(int key, int action) override;
    void onMouseMove(float xpos, float ypos, bool leftButton, bool middleButton) override;
    void onScroll(float yoffset) override;
    void onMouseButton(int button, int action, double xpos, double ypos) override;
    void setPerspective(bool enable) { usePerspective = enable; }
    void setBackgroundTheme(bool isDarkTheme);

    // IAxesWidgetListener implementation
    void OnAxesWidgetClick(Axis axis) override;

#ifdef MESHVIEWER_WITH_CUDA
    // Installs the CUDA simulation that drives the model's vertex buffers
    // through CUDA-OpenGL interop. Call after init().
    void setSimulation(std::unique_ptr<meshviewer::ISimulation> simulation);
#endif

private:
    int width, height;
    Camera camera;
    bool m_isDarkTheme = false;

    std::unique_ptr<Shader> mainShader;
    std::unique_ptr<Model> model;
    std::unique_ptr<Background> background;
    std::unique_ptr<AxesWidget> axesWidget;
    std::unique_ptr<UiRenderer> uiRenderer;

    // Enum for model view modes
    enum class ModelViewMode
    {
        Shaded,
        Wireframe,
        ShadedWithEdges
    };

    // State
    bool usePerspective;
    float lastX, lastY;
    bool firstMouse;
    ModelViewMode m_modelViewMode = ModelViewMode::Shaded; // Replaced m_show_edges
    bool m_lightingEnabled;                                // New: To toggle lighting
    float m_ambientStrength;                               // New: To control ambient light strength
    bool m_showAxesWidget = true;                          // New: To toggle axes widget visibility
    bool m_showDebugWindow = false;                        // New: To toggle debug window visibility
    bool m_showCameraWindow = false;                       // New: To toggle camera window visibility
    bool m_showGridControlWindow = false;
    bool m_showSummaryWindow = false;                      // New: To toggle summary window visibility
    bool m_cameraControlWindowFirstOpen = true; // New: To track if Camera Control window is opened for the first time
    bool m_cameraDebugWindowFirstOpen = true;   // New: To track if Camera Debug window is opened for the first time

    // Time tracking for animation
    float m_lastFrameTime = 0.0f;
    float m_deltaTime = 0.0f;

    // Model Drop Animation State

    glm::vec3 m_modelAnimEndPosition; // Ending position (actual center)
    glm::vec3 m_currentModelPosition; // The model's current animated position

    // Grid properties
    std::unique_ptr<Shader> m_gridShader; // Shader for the grid
    std::unique_ptr<CameraAnimator> m_cameraAnimator; // NEW: Camera Animator
    bool m_showGrid = true;
    float m_gridSpacing = 10.0f;
    int m_gridExtent = 10; // Number of major grid lines from the center (e.g., 10 means from -10 to +10)
    glm::vec4 m_gridColor = glm::vec4(0.7f, 0.7f, 0.7f, 1.0f);
    unsigned int m_xAxisVAO = 0, m_xAxisVBO = 0;
    unsigned int m_yAxisVAO = 0, m_yAxisVBO = 0;
    unsigned int m_majorGridVAO = 0, m_majorGridVBO = 0;
    GLsizei m_majorGridVertexCount = 0;

    // Camera control variables
    float m_focalLength = 50.0f;
    float m_sensorHeight = 24.0f; // Assuming 35mm full-frame equivalent sensor height

    float m_customAspectRatio = 16.0f / 9.0f;
    bool m_useCustomAspectRatio = false;          // Re-added: Flag to use custom aspect ratio
    float m_lastWindowAspectRatio = 16.0f / 9.0f; // New: Stores the last calculated window aspect ratio
    float m_summaryWindowHeight = 50.0f;          // New: Height reserved for the summary window

    void autoCenterAndOrientModel();
    void openModelDialog();
    void drawGrid(int viewportWidth, int viewportHeight);
    void setupGrid();
    Axis m_lastAlignedAxis; // New: Stores the last intended aligned axis
    bool m_showSimulationWindow = false;

#ifdef MESHVIEWER_WITH_CUDA
    // Declared last so it is destroyed first: it must unregister the model's
    // GL buffers from CUDA before the model deletes them.
    std::unique_ptr<meshviewer::CudaInteropHost> m_cuda;
#endif
#ifdef MESHVIEWER_WITH_OPTIX
    // Declared after m_cuda so it is destroyed before it: it maps the model's
    // buffers through m_cuda.
    std::unique_ptr<meshviewer::optix::RayTracedView> m_rayTracer;
    bool m_showRayTracingWindow = false;
    void toggleRayTracing();
#endif
    // ... existing members ...
    float getUiScale() const;
};
