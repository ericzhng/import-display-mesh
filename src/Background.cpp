#include "Background.h"
#include <glad/glad.h>

Background::Background() : quadVAO(0), quadVBO(0)
{
    // Resolved next to the executable by Shader (see platform::resourcePath).
    bgShader = std::make_unique<Shader>("shaders/background.vs", "shaders/background.fs");
    initBackground();
}

Background::~Background()
{
    glDeleteVertexArrays(1, &quadVAO);
    glDeleteBuffers(1, &quadVBO);
}

void Background::Draw()
{
    if (bgShader)
    {
        glDisable(GL_DEPTH_TEST);
        bgShader->use();
        bgShader->setBool("isDarkTheme", m_isDarkTheme); // Pass theme state to shader
        glBindVertexArray(quadVAO);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);
        glEnable(GL_DEPTH_TEST);
    }
}

void Background::setDarkTheme(bool isDarkTheme)
{
    m_isDarkTheme = isDarkTheme;
}

void Background::initBackground()
{
    float quadVertices[] = {
        // positions
        -1.0f, 1.0f,
        -1.0f, -1.0f,
        1.0f, -1.0f,

        -1.0f, 1.0f,
        1.0f, -1.0f,
        1.0f, 1.0f};
    glCreateBuffers(1, &quadVBO);
    glNamedBufferStorage(quadVBO, sizeof(quadVertices), quadVertices, 0);

    glCreateVertexArrays(1, &quadVAO);
    glVertexArrayVertexBuffer(quadVAO, 0, quadVBO, 0, 2 * sizeof(float));
    glEnableVertexArrayAttrib(quadVAO, 0);
    glVertexArrayAttribFormat(quadVAO, 0, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(quadVAO, 0, 0);
}
