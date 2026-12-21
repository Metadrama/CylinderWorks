#pragma once

#include <vector>
#include <string>
#include <GLES3/gl3.h>
#include "engine/core/math_types.h"
#include "engine/core/shader_program.h"

namespace engine {

struct GltfMesh {
    GLuint vao{0};
    std::vector<GLuint> vbos;
    GLuint ebo{0};
    GLsizei count{0};
    float baseColor[3]{1.0f, 1.0f, 1.0f};  // glTF material baseColorFactor (RGB)
};

class GltfModel {
public:
    GltfModel();
    ~GltfModel();

    bool Load(const void* data, size_t size);
    void Destroy();
    void Draw(const Mat4& viewProj, const Mat4& model, const Vec3& cameraPos);

    // Local-space bounds of the loaded geometry (valid once Load succeeds).
    bool HasBounds() const { return hasBounds_; }
    const Vec3& BoundsMin() const { return boundsMin_; }
    const Vec3& BoundsMax() const { return boundsMax_; }

private:
    std::vector<GltfMesh> meshes_;
    bool isLoaded_{false};
    bool hasBounds_{false};
    Vec3 boundsMin_{0.0f, 0.0f, 0.0f};
    Vec3 boundsMax_{0.0f, 0.0f, 0.0f};

    static const char* kVertexShader;
    static const char* kFragmentShader;
    static ShaderProgram shader_;
    static int shaderRefCount_;

    void InitializeShader();
    void ReleaseShader();
};

}  // namespace engine
