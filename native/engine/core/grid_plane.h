#pragma once

#include <GLES3/gl3.h>
#include "engine/core/math_types.h"
#include "engine/core/shader_program.h"

namespace engine {

// Studio workbench floor plane beneath the engine stand. Renders a soft
// charcoal studio bench surface with subtle 10 mm / 100 mm cutting-mat grid
// lines and a grounded contact AO shadow beneath the engine footprint.
class GridPlane {
public:
    GridPlane() = default;
    ~GridPlane();

    void Initialize();
    void Destroy();
    void Draw(const Mat4& vp, const Vec3& center, float floorY,
              const Vec3& eye, float shadowRx, float shadowRz, int quality) const;

private:
    GLuint vao_{0};
    GLuint vbo_{0};
    ShaderProgram shader_{};
    GLint vp_{-1};
    GLint center_{-1};
    GLint floorY_{-1};
    GLint eye_{-1};
    GLint shadowR_{-1};
    GLint tier_{-1};
};

}  // namespace engine
