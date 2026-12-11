#include "Shader.h"
#include "Platform.h"

#include <glm/gtc/type_ptr.hpp>

#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

std::string Shader::readFile(const char *relativePath)
{
    const auto path = platform::resourcePath(relativePath);
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file)
    {
        std::cerr << "ERROR::SHADER::FILE_NOT_FOUND: " << path.string() << std::endl;
        return {};
    }
    std::stringstream stream;
    stream << file.rdbuf();
    return stream.str();
}

GLuint Shader::compileStage(GLenum stage, const std::string &source, const char *path)
{
    const GLuint shader = glCreateShader(stage);
    const char *code = source.c_str();
    glShaderSource(shader, 1, &code, nullptr);
    glCompileShader(shader);

    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1));
        glGetShaderInfoLog(shader, logLength, nullptr, log.data());
        std::cerr << "ERROR::SHADER_COMPILATION_ERROR in " << path << "\n"
                  << log.data() << std::endl;
    }
    return shader;
}

Shader::Shader(const char *vertexPath, const char *fragmentPath)
{
    const GLuint vertex = compileStage(GL_VERTEX_SHADER, readFile(vertexPath), vertexPath);
    const GLuint fragment = compileStage(GL_FRAGMENT_SHADER, readFile(fragmentPath), fragmentPath);

    ID = glCreateProgram();
    glAttachShader(ID, vertex);
    glAttachShader(ID, fragment);
    glLinkProgram(ID);

    GLint success = GL_FALSE;
    glGetProgramiv(ID, GL_LINK_STATUS, &success);
    if (!success)
    {
        GLint logLength = 0;
        glGetProgramiv(ID, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1));
        glGetProgramInfoLog(ID, logLength, nullptr, log.data());
        std::cerr << "ERROR::PROGRAM_LINKING_ERROR (" << vertexPath << ", " << fragmentPath << ")\n"
                  << log.data() << std::endl;
    }

    glDetachShader(ID, vertex);
    glDetachShader(ID, fragment);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
}

Shader::~Shader()
{
    if (ID != 0)
    {
        glDeleteProgram(ID);
    }
}

void Shader::use() const
{
    glUseProgram(ID);
}

void Shader::setMat4(const std::string &name, const glm::mat4 &mat) const
{
    glProgramUniformMatrix4fv(ID, getUniformLocation(name), 1, GL_FALSE, glm::value_ptr(mat));
}

void Shader::setVec4(const std::string &name, const glm::vec4 &value) const
{
    glProgramUniform4fv(ID, getUniformLocation(name), 1, glm::value_ptr(value));
}

void Shader::setVec4(const std::string &name, float x, float y, float z, float w) const
{
    glProgramUniform4f(ID, getUniformLocation(name), x, y, z, w);
}

void Shader::setVec3(const std::string &name, const glm::vec3 &value) const
{
    glProgramUniform3fv(ID, getUniformLocation(name), 1, glm::value_ptr(value));
}

void Shader::setVec3(const std::string &name, float x, float y, float z) const
{
    glProgramUniform3f(ID, getUniformLocation(name), x, y, z);
}

void Shader::setBool(const std::string &name, bool value) const
{
    glProgramUniform1i(ID, getUniformLocation(name), value ? 1 : 0);
}

void Shader::setInt(const std::string &name, int value) const
{
    glProgramUniform1i(ID, getUniformLocation(name), value);
}

void Shader::setFloat(const std::string &name, float value) const
{
    glProgramUniform1f(ID, getUniformLocation(name), value);
}

GLint Shader::getUniformLocation(const std::string &name) const
{
    if (auto it = uniformLocationCache.find(name); it != uniformLocationCache.end())
    {
        return it->second;
    }

    const GLint location = glGetUniformLocation(ID, name.c_str());
    if (location == -1)
    {
        std::cerr << "Warning: uniform '" << name << "' doesn't exist!" << std::endl;
    }
    uniformLocationCache[name] = location;
    return location;
}
