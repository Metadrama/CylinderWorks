#pragma once

#include "engine/core/gltf_model.h"
#include "engine/core/math_types.h"

namespace engine {

class EngineCore {
public:
    EngineCore();
    ~EngineCore();

    void Update(float deltaTime);
    void Render(const Mat4& viewProj, const Vec3& cameraPos);

    bool LoadCrankshaft(const void* data, size_t size);
    bool LoadPiston(const void* data, size_t size);
    bool LoadConnectingRod(const void* data, size_t size);

    // --- Interactive controls (evaluation harness) -------------------------
    // rpm: crank speed, clamped to [0, kMaxRpm]. 0 is equivalent to paused.
    void SetRpm(float rpm);
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);  // 0 crank, 1 rod, 2 piston
    void SetAngleDegrees(float degrees);

    float Rpm() const { return rpm_; }
    bool Paused() const { return paused_; }
    bool PartVisible(int part) const;
    float AngleDegrees() const;
    float CrankRadius() const { return crankRadius_; }
    float RodLength() const { return rodLength_; }

    static constexpr float kMaxRpm = 3000.0f;

private:
    GltfModel crankshaft_;
    GltfModel piston_;
    GltfModel connectingRod_;

    float angle_{0.0f};
    float rpm_{1200.0f};
    bool paused_{false};
    bool partVisible_[3]{true, true, true};

    // Measured off the real CAD assembly (Assem1.glb, GrabCAD "Single-Cylinder
    // Engine With Turbine"), then baked into the canonical GLBs at x10 scale.
    //   crank radius r  = 39.78 mm -> 0.398 world units
    //   rod length  L   = 120.69 mm -> 1.207 world units
    //   bore 60 mm, stroke 79.6 mm -> ~225 cc displacement
    static constexpr float kCrankRadius = 0.3978f;
    static constexpr float kRodLength = 1.2069f;

    const float crankRadius_{kCrankRadius};
    const float rodLength_{kRodLength};
};

}  // namespace engine
