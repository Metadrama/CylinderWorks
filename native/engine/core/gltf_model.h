#pragma once

#include <GLES3/gl3.h>
#include <vector>
#include "engine/core/mechanism.h"
#include "engine/core/parametric_2t.h"
#include "engine/core/shader_program.h"

namespace engine {

// A Cutaway GLB is a compact bundle of joint-local batches, not a scene animation.
class GltfModel {
public:
    ~GltfModel() { Destroy(); }
    bool Load(const void* data, size_t size, int engineId = 0);
    void Destroy();
    bool Ready() const { return !meshes_.empty(); }
    // Rebuilds the two-stroke moving parts, sleeve and head casting from a
    // configured geometry. With custom=false (or stock geometry) the bundled
    // GLB parts are drawn unchanged. Multi-cylinder builds additionally get the
    // shared inline chassis (base rails, crossmembers, bearing collars).
    void SetCustomGeometry(const Geometry2T* geometry, bool custom, int cylinders = 1);
    bool CustomGeometry() const { return custom_; }
    bool InlineGeometry() const { return inline_; }
    int ProceduralTriangles() const { return proceduralTriangles_; }
    void Draw(const Mat4& viewProj, const Vec3& offset, const Vec3& cameraPos,
              const Pose* poses, int poseCount, unsigned visible, int quality,
              float phase, float temperature, bool assembled = false);
    // Inline draw: poses is [cylinder * Joint2TCount + joint], one module per
    // cylinder, with shared outer shaft ends and chassis drawn once. Heat,
    // spark, temperature and bore-local shader coordinates follow each module.
    struct InlineDrawInfo { float z = 0, temperatureK = 293.15f; };
    void DrawInline(const Mat4& viewProj, const Vec3& offset, const Vec3& cameraPos,
                    const Pose* poses, int cylinders, const InlineDrawInfo* info,
                    unsigned visible, int quality, float phase, bool assembled = false);

private:
    struct Batch {
        GLuint vao{}, vbo{}, ebo{};
        GLsizei count{};
        int joint{};
        int gas{};
        int tag{};          // 1 sleeve/liner, 2 head casting; 0 other GLB parts
        bool procedural{};
        bool pipe{};        // exhaust expansion chamber; drawn for stock and custom
        unsigned modes{};   // section / closed assembly variants
        float albedo[3]{};
        float metal{}, rough{};
    };
    bool CreateBatch(Batch& batch, const void* vertices, size_t vertexCount,
                     const uint32_t* indices, size_t indexCount);
    void ReleaseProcedural();
    std::vector<Batch> meshes_;
    ShaderProgram shader_;
    GLint vp_{}, model_{}, eye_{}, material_{}, color_{}, tier_{}, gas_{}, cycle_{}, offset_{}, engine_{};
    GLint boreRoof_{}, sparkY_{}, boreZ_{};
    const Binding* bindings_ = kBinding;
    int joints_ = JointCount;
    int engineId_ = 0;
    bool custom_ = false;
    bool fullShell_ = false;
    bool inline_ = false;
    float boreRadius_ = 0.27f, roofY_ = 1.655f, sparkPosY_ = 1.615f;
    float pipePivotX_ = 1.06f, pipePivotY_ = 1.1415f;
    int proceduralTriangles_ = 0;
};

} // namespace engine
