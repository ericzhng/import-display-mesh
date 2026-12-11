#include "UiRenderer.h"
#include <glm/gtc/matrix_transform.hpp>

UiRenderer::UiRenderer()
{
    uiShader = std::make_unique<Shader>("shaders/ui.vs", "shaders/ui.fs");
    setupQuad();
}

UiRenderer::~UiRenderer()
{
    if (quadVAO != 0)
    {
        glDeleteVertexArrays(1, &quadVAO);
        glDeleteBuffers(1, &quadVBO);
    }
}

void UiRenderer::setupQuad()
{
    float quadVertices[] = {
        // positions
        0.0f, 1.0f,
        0.0f, 0.0f,
        1.0f, 0.0f,

        0.0f, 1.0f,
        1.0f, 0.0f,
        1.0f, 1.0f
    };

    glCreateBuffers(1, &quadVBO);
    glNamedBufferStorage(quadVBO, sizeof(quadVertices), quadVertices, 0);

    glCreateVertexArrays(1, &quadVAO);
    glVertexArrayVertexBuffer(quadVAO, 0, quadVBO, 0, 2 * sizeof(float));
    glEnableVertexArrayAttrib(quadVAO, 0);
    glVertexArrayAttribFormat(quadVAO, 0, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(quadVAO, 0, 0);
}

void UiRenderer::drawQuad(float x, float y, float width, float height, const glm::vec4& color, const glm::mat4& projection)
{
    glDisable(GL_DEPTH_TEST); // Disable depth test for 2D UI elements
    uiShader->use();
    uiShader->setMat4("projection", projection);
    uiShader->setVec4("uColor", color);

    glBindVertexArray(quadVAO);
    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(x, y, 0.0f));
    model = glm::scale(model, glm::vec3(width, height, 1.0f));
    uiShader->setMat4("model", model);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST); // Re-enable depth test
}

void UiRenderer::drawCircle(float x, float y, float radius, const glm::vec4& color, const glm::mat4& projection)
{
    glDisable(GL_DEPTH_TEST); // Disable depth test for 2D UI elements
    uiShader->use();
    uiShader->setMat4("projection", projection);
    uiShader->setVec4("uColor", color);
    uiShader->setBool("u_isCircle", true); // Tell the shader to draw a circle

    glBindVertexArray(quadVAO);
    glm::mat4 model = glm::mat4(1.0f);
    // Adjust x, y to be the center of the circle, as the quad's origin is top-left
    model = glm::translate(model, glm::vec3(x - radius, y - radius, 0.0f));
    model = glm::scale(model, glm::vec3(radius * 2.0f, radius * 2.0f, 1.0f)); // Quad will have side length 2*radius
    uiShader->setMat4("model", model);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    
    uiShader->setBool("u_isCircle", false); // Reset for subsequent drawings
    glEnable(GL_DEPTH_TEST); // Re-enable depth test
}