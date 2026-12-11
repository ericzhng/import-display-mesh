#ifndef MESH_H
#define MESH_H

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <vector>

struct Vertex
{
    glm::vec3 Position;
    glm::vec3 Normal;
};

// A triangle mesh on the GPU.
//
// Positions and normals live in separate, tightly packed GL buffers
// (structure of arrays, 12 bytes per element). A CUDA kernel can therefore
// map them through CUDA-OpenGL interop and treat them as plain float3 arrays.
// Binding points: attribute 0 = position, attribute 1 = normal.
class Mesh
{
public:
    Mesh(std::vector<Vertex> vertices, std::vector<unsigned int> indices);
    ~Mesh();

    Mesh(const Mesh &) = delete;
    Mesh &operator=(const Mesh &) = delete;
    Mesh(Mesh &&other) noexcept;
    Mesh &operator=(Mesh &&other) noexcept;

    void Draw() const;

    // Re-uploads the positions and normals the mesh was loaded with.
    void resetToRestPose();

    // CPU copy of the geometry as loaded (the "rest pose").
    const std::vector<Vertex> &getVertices() const { return vertices; }
    const std::vector<unsigned int> &getIndices() const { return indices; }

    // GL object names, e.g. for registering the buffers with CUDA.
    GLuint getVAO() const { return VAO; }
    GLuint getPositionBuffer() const { return positionVBO; }
    GLuint getNormalBuffer() const { return normalVBO; }
    GLuint getIndexBuffer() const { return EBO; }
    GLsizei getVertexCount() const { return static_cast<GLsizei>(vertices.size()); }
    GLsizei getIndexCount() const { return static_cast<GLsizei>(indices.size()); }

private:
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
    GLuint VAO = 0;
    GLuint positionVBO = 0;
    GLuint normalVBO = 0;
    GLuint EBO = 0;

    void setupMesh();
    void release();
};
#endif
