#ifndef SHADER_H
#define SHADER_H

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>

class Shader
{
public:
    // Paths are resolved with platform::resourcePath(), so "shaders/x.vs"
    // works regardless of the current working directory.
    Shader(const char *vertexPath, const char *fragmentPath);
    ~Shader();

    Shader(const Shader &) = delete;
    Shader &operator=(const Shader &) = delete;

    void use() const;
    GLuint GetID() const { return ID; }

    // Uniform setters use glProgramUniform* (direct state access), so they
    // do not require the program to be bound.
    void setMat4(const std::string &name, const glm::mat4 &mat) const;
    void setVec4(const std::string &name, const glm::vec4 &value) const;
    void setVec4(const std::string &name, float x, float y, float z, float w) const;
    void setVec3(const std::string &name, const glm::vec3 &value) const;
    void setVec3(const std::string &name, float x, float y, float z) const;
    void setBool(const std::string &name, bool value) const;
    void setInt(const std::string &name, int value) const;
    void setFloat(const std::string &name, float value) const;

private:
    GLuint ID = 0;
    mutable std::unordered_map<std::string, GLint> uniformLocationCache;

    static std::string readFile(const char *relativePath);
    static GLuint compileStage(GLenum stage, const std::string &source, const char *path);
    GLint getUniformLocation(const std::string &name) const;
};
#endif
