#pragma once

#include <GLES3/gl3.h>
#include <vector>
#include "engine/core/mechanism.h"
#include "engine/core/shader_program.h"

namespace engine {

// A Cutaway GLB is a compact bundle of joint-local batches, not a scene animation.
class GltfModel {
public:
    ~GltfModel() { Destroy(); }
    bool Load(const void* data, size_t size);
    void Destroy();
    void Draw(const Mat4& viewProj, const Vec3& offset, const Vec3& cameraPos,
              const Mechanism& poses, unsigned visible, int quality, float phase, float temperature);

private:
    struct Batch {
        GLuint vao{}, vbo{}, ebo{};
        GLsizei count{};
        int joint{};
        float albedo[3]{};
        float metal{}, rough{};
    };
    std::vector<Batch> meshes_;
    ShaderProgram shader_;
    GLint vp_{}, model_{}, eye_{}, material_{}, color_{}, tier_{}, gas_{}, cycle_{}, offset_{};
};

} // namespace engine
