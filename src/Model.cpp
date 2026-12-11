#include "Model.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <algorithm>
#include <iostream>

Model::Model(const char *path)
{
    loadModel(path);
}

void Model::Draw() const
{
    for (const Mesh &mesh : meshes)
        mesh.Draw();
}

glm::vec3 Model::GetCenter() const
{
    return (BoundingBoxMin + BoundingBoxMax) / 2.0f;
}

glm::vec3 Model::GetSize() const
{
    return BoundingBoxMax - BoundingBoxMin;
}

void Model::resetToRestPose()
{
    for (Mesh &mesh : meshes)
        mesh.resetToRestPose();
}

void Model::loadModel(const std::string &path)
{
    Assimp::Importer importer;
    // JoinIdenticalVertices welds duplicated corners so neighboring triangles
    // share vertices. This keeps the mesh connected when a simulation moves it.
    const aiScene *scene = importer.ReadFile(path,
                                             aiProcess_Triangulate |
                                                 aiProcess_JoinIdenticalVertices |
                                                 aiProcess_GenSmoothNormals |
                                                 aiProcess_SortByPType);

    if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode)
    {
        std::cerr << "ERROR::ASSIMP::" << importer.GetErrorString() << std::endl;
        return;
    }
    processNode(scene->mRootNode, scene);
}

void Model::processNode(aiNode *node, const aiScene *scene)
{
    for (unsigned int i = 0; i < node->mNumMeshes; i++)
    {
        processMesh(scene->mMeshes[node->mMeshes[i]]);
    }
    for (unsigned int i = 0; i < node->mNumChildren; i++)
    {
        processNode(node->mChildren[i], scene);
    }
}

void Model::processMesh(aiMesh *mesh)
{
    // Points and lines are split into their own meshes by SortByPType; only
    // triangles are rendered.
    if (!(mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE) || mesh->mNumVertices == 0)
    {
        return;
    }
    if (!mesh->HasNormals())
    {
        std::cerr << "WARNING: Mesh '" << mesh->mName.C_Str() << "' has no normals, using (0,0,1)." << std::endl;
    }

    std::vector<Vertex> vertices;
    vertices.reserve(mesh->mNumVertices);
    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(mesh->mNumFaces) * 3);

    for (unsigned int i = 0; i < mesh->mNumVertices; i++)
    {
        Vertex vertex;
        vertex.Position = glm::vec3(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
        vertex.Normal = mesh->HasNormals()
                            ? glm::vec3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z)
                            : glm::vec3(0.0f, 0.0f, 1.0f);

        BoundingBoxMin = glm::min(BoundingBoxMin, vertex.Position);
        BoundingBoxMax = glm::max(BoundingBoxMax, vertex.Position);
        vertices.push_back(vertex);
    }
    for (unsigned int i = 0; i < mesh->mNumFaces; i++)
    {
        const aiFace &face = mesh->mFaces[i];
        if (face.mNumIndices != 3)
        {
            continue;
        }
        indices.insert(indices.end(), face.mIndices, face.mIndices + 3);
    }
    if (indices.empty())
    {
        return;
    }
    meshes.emplace_back(std::move(vertices), std::move(indices));
}
