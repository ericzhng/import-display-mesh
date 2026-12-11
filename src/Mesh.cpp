#include "Mesh.h"
#include <utility>

namespace
{
    void splitAttributes(const std::vector<Vertex> &vertices,
                         std::vector<glm::vec3> &positions,
                         std::vector<glm::vec3> &normals)
    {
        positions.resize(vertices.size());
        normals.resize(vertices.size());
        for (size_t i = 0; i < vertices.size(); ++i)
        {
            positions[i] = vertices[i].Position;
            normals[i] = vertices[i].Normal;
        }
    }
} // namespace

Mesh::Mesh(std::vector<Vertex> vertices, std::vector<unsigned int> indices)
    : vertices(std::move(vertices)), indices(std::move(indices))
{
    setupMesh();
}

Mesh::~Mesh()
{
    release();
}

Mesh::Mesh(Mesh &&other) noexcept
    : vertices(std::move(other.vertices)),
      indices(std::move(other.indices)),
      VAO(std::exchange(other.VAO, 0)),
      positionVBO(std::exchange(other.positionVBO, 0)),
      normalVBO(std::exchange(other.normalVBO, 0)),
      EBO(std::exchange(other.EBO, 0))
{
}

Mesh &Mesh::operator=(Mesh &&other) noexcept
{
    if (this != &other)
    {
        release();
        vertices = std::move(other.vertices);
        indices = std::move(other.indices);
        VAO = std::exchange(other.VAO, 0);
        positionVBO = std::exchange(other.positionVBO, 0);
        normalVBO = std::exchange(other.normalVBO, 0);
        EBO = std::exchange(other.EBO, 0);
    }
    return *this;
}

void Mesh::release()
{
    // glDelete* silently ignores the name 0.
    glDeleteVertexArrays(1, &VAO);
    glDeleteBuffers(1, &positionVBO);
    glDeleteBuffers(1, &normalVBO);
    glDeleteBuffers(1, &EBO);
    VAO = positionVBO = normalVBO = EBO = 0;
}

void Mesh::Draw() const
{
    if (VAO == 0)
    {
        return;
    }
    glBindVertexArray(VAO);
    glDrawElements(GL_TRIANGLES, getIndexCount(), GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void Mesh::resetToRestPose()
{
    if (VAO == 0)
    {
        return;
    }
    std::vector<glm::vec3> positions, normals;
    splitAttributes(vertices, positions, normals);
    glNamedBufferSubData(positionVBO, 0, positions.size() * sizeof(glm::vec3), positions.data());
    glNamedBufferSubData(normalVBO, 0, normals.size() * sizeof(glm::vec3), normals.data());
}

void Mesh::setupMesh()
{
    // glNamedBufferStorage rejects zero-sized buffers.
    if (vertices.empty() || indices.empty())
    {
        return;
    }

    std::vector<glm::vec3> positions, normals;
    splitAttributes(vertices, positions, normals);

    // Immutable storage. GL_DYNAMIC_STORAGE_BIT allows resetToRestPose() to
    // update positions/normals from the CPU; CUDA writes them on the GPU.
    glCreateBuffers(1, &positionVBO);
    glNamedBufferStorage(positionVBO, positions.size() * sizeof(glm::vec3), positions.data(), GL_DYNAMIC_STORAGE_BIT);

    glCreateBuffers(1, &normalVBO);
    glNamedBufferStorage(normalVBO, normals.size() * sizeof(glm::vec3), normals.data(), GL_DYNAMIC_STORAGE_BIT);

    glCreateBuffers(1, &EBO);
    glNamedBufferStorage(EBO, indices.size() * sizeof(unsigned int), indices.data(), 0);

    glCreateVertexArrays(1, &VAO);
    glVertexArrayVertexBuffer(VAO, 0, positionVBO, 0, sizeof(glm::vec3));
    glVertexArrayVertexBuffer(VAO, 1, normalVBO, 0, sizeof(glm::vec3));
    glVertexArrayElementBuffer(VAO, EBO);

    // Attribute 0: position
    glEnableVertexArrayAttrib(VAO, 0);
    glVertexArrayAttribFormat(VAO, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(VAO, 0, 0);

    // Attribute 1: normal
    glEnableVertexArrayAttrib(VAO, 1);
    glVertexArrayAttribFormat(VAO, 1, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(VAO, 1, 1);
}
