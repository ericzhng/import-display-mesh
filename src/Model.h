#ifndef MODEL_H
#define MODEL_H

#include "Mesh.h"
#include <vector>
#include <string>
#include <glm/glm.hpp>
#include <limits>

// Forward declarations for Assimp types
struct aiNode;
struct aiScene;
struct aiMesh;

class Model
{
public:
    explicit Model(const char *path);
    void Draw() const;
    glm::vec3 GetCenter() const;
    glm::vec3 GetSize() const;
    glm::vec3 GetBoundingBoxMin() const { return BoundingBoxMin; }
    glm::vec3 GetBoundingBoxMax() const { return BoundingBoxMax; }

    // True if loading failed or the file contained no triangles.
    bool isEmpty() const { return meshes.empty(); }

    // The GPU meshes, e.g. for registering their buffers with CUDA.
    std::vector<Mesh> &getMeshes() { return meshes; }
    const std::vector<Mesh> &getMeshes() const { return meshes; }

    // Re-uploads the original geometry of every mesh.
    void resetToRestPose();

private:
    std::vector<Mesh> meshes;
    glm::vec3 BoundingBoxMin = glm::vec3(std::numeric_limits<float>::max());
    glm::vec3 BoundingBoxMax = glm::vec3(std::numeric_limits<float>::lowest());

    void loadModel(const std::string &path);
    void processNode(aiNode *node, const aiScene *scene);
    void processMesh(aiMesh *mesh);
};
#endif
