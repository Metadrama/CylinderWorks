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
    // GL thread, after SetCustomGeometry. -1 restores normal rendering; 0 intact,
    // 1 head off, 2 barrel off, 3/4 loose rings squared up in the removed liner.
    void SetWorkbench(const Geometry2T& geo, const EngineAssemblySpec& spec,
                      int stage, int cylinder, double wear);
    struct Bounds { Vec3 min, max; float yaw, pitch; };
    // Selected module's already-offset poses, or unshifted TDC if null. Bounds
    // in app units before plane offset, angles in degrees. -1 = whole top end.
    static Bounds WorkbenchBounds(const Geometry2T& geo, const EngineAssemblySpec& spec,
                                  int stage, int cylinder, int part, const Pose* poses = nullptr);
    bool CustomGeometry() const { return custom_; }
    bool InlineGeometry() const { return inline_; }
    int ProceduralTriangles() const { return proceduralTriangles_; }
    void Draw(const Mat4& viewProj, const Vec3& offset, const Vec3& cameraPos,
              const Pose* poses, int poseCount, unsigned visible, int quality,
              float phase, float temperature, bool assembled = false, float clipZ = 2.0f);
    // Inline draw: poses is [cylinder * Joint2TCount + joint], one module per
    // cylinder, with shared outer shaft ends and chassis drawn once. Heat,
    // spark, temperature and bore-local shader coordinates follow each module.
    struct InlineDrawInfo { float z = 0, temperatureK = 293.15f; };
    void DrawInline(const Mat4& viewProj, const Vec3& offset, const Vec3& cameraPos,
                    const Pose* poses, int cylinders, const InlineDrawInfo* info,
                    unsigned visible, int quality, float phase, bool assembled = false,
                    float clipZ = 2.0f);

    // CPU ray-triangle picking against visible opaque parts (ignores gas and stand).
    // Returns control group (0..6), or (cylinder+1)*100 + group/TopPart2T
    // while in Build. A miss is always -1.
    int Pick(const Vec3& rayOrigin, const Vec3& rayDir, const Vec3& offset,
             const Pose* poses, int poseCount, unsigned visible,
             bool assembled = false, float clipZ = 2.0f) const;
    int PickInline(const Vec3& rayOrigin, const Vec3& rayDir, const Vec3& offset,
                   const Pose* poses, int cylinders, unsigned visible,
                   bool assembled = false, float clipZ = 2.0f) const;

    // Selection highlight: part is a TopPart2T id (or -1 to clear), cylinder
    // gates the highlight to one module (-1 = every module), groupMask bits
    // mark related parts for a fainter sibling highlight.
    void SetSelection(int part, int cylinder, unsigned groupMask);
    // Centers of the two filed end faces of the selected ring (TopRing2 when
    // the selection is not a ring), in module-local scene units (100 mm per
    // unit) — the same space as part anchors before the bank-z and plane
    // offsets. True only in Build stage >= 3 for the serviced cylinder, where
    // the loose ring is squared up in the removed liner and the gap exposed.
    bool RingGapEndpoints(int cylinder, Vec3& a, Vec3& b) const;

private:
    struct Batch {
        GLuint vao{}, vbo{}, ebo{};
        GLsizei count{};
        int joint{};
        int gas{};
        int tag{};          // 1 sleeve/liner, 2 head casting; 0 other GLB parts
        bool procedural{};
        bool bench{};
        int part = -1;
        bool pipe{};        // exhaust expansion chamber; drawn for stock and custom
        bool stand{};       // workshop bench stand; always drawn grounded under case
        unsigned modes{};   // section / closed assembly variants
        float albedo[3]{};
        float metal{}, rough{};
        // Retained CPU geometry (metres) for fast <0.2ms ray-triangle picking.
        std::vector<float> cpuPos;
        std::vector<uint32_t> cpuIdx;
        float aabbMin[3]{0, 0, 0};
        float aabbMax[3]{0, 0, 0};
    };
    bool CreateBatch(Batch& batch, const void* vertices, size_t vertexCount,
                     const uint32_t* indices, size_t indexCount);
    void Append(const std::vector<ProceduralBatch>& batches, bool bench = false);
    void ReleaseProcedural(bool benchOnly = false);
    bool Active(const Batch& batch) const;
    Mat4 Model(const Batch& batch, const Pose* poses, int cylinder, int count) const;
    void Material(const Batch& batch, int cylinder) const;
    int PickModules(const Vec3& origin, const Vec3& direction, const Pose* poses,
                    int poseCount, int cylinders, unsigned visible, unsigned mode, float clipZ) const;
    int stage_ = -1, cylinder_ = 0;
    float wear_ = 0;
    double crownY_ = 0, deckDelta_ = 0;
    std::array<double, 16> benchKey_{};
    std::vector<Batch> meshes_;
    ShaderProgram shader_;
    GLint vp_{}, model_{}, eye_{}, material_{}, color_{}, tier_{}, gas_{}, cycle_{}, offset_{}, engine_{};
    GLint boreRoof_{}, sparkY_{}, boreZ_{}, clipPlane_{}, selected_{}, group_{};
    int selectedPart_ = -1, selectedCylinder_ = 0;
    unsigned groupMask_ = 0;
    // Ring pack dimensions cached by SetWorkbench for the gap dimension callout.
    double ringRadiusMm_ = 27., ringGapMm_ = 0;
    int ringCount_ = 2;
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
