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
    // Remaining assembly, baked into the same world frame (scripts/bake_assembly.py).
    bool LoadStaticAssembly(const void* data, size_t size);
    bool LoadWristPin(const void* data, size_t size);
    bool LoadDrivingGear(const void* data, size_t size);
    bool LoadCamTrain(const void* data, size_t size);

    // --- Interactive controls (evaluation harness) -------------------------
    // rpm: crank speed, clamped to [0, kMaxRpm]. 0 is equivalent to paused.
    void SetRpm(float rpm);
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);  // 0 crank, 1 rod, 2 piston
    void SetAngleDegrees(float degrees);

    // Where the whole assembly sits on the ground plane (X/Z offset, world units).
    void SetPlaneOffset(float x, float z);
    float PlaneOffsetX() const { return offsetX_; }
    float PlaneOffsetZ() const { return offsetZ_; }

    float Rpm() const { return rpm_; }
    bool Paused() const { return paused_; }
    bool PartVisible(int part) const;
    float AngleDegrees() const;
    float CrankRadius() const { return crankRadius_; }
    float RodLength() const { return rodLength_; }

    // Union of the rest-pose bounds of every loaded part, in the assembly's
    // own frame (no plane offset). Returns false when nothing is loaded.
    bool RestBounds(Vec3* outMin, Vec3* outMax) const;

    static constexpr float kMaxRpm = 3000.0f;

private:
    GltfModel crankshaft_;
    GltfModel piston_;
    GltfModel connectingRod_;
    GltfModel staticAssembly_;
    GltfModel wristPin_;
    GltfModel drivingGear_;
    GltfModel camTrain_;

    float angle_{0.0f};
    float rpm_{90.0f};
    bool paused_{false};
    bool partVisible_[3]{true, true, true};

    float offsetX_{0.0f};
    float offsetZ_{0.0f};

    // Measured off the real CAD assembly (Assem1.glb, GrabCAD "Single-Cylinder
    // Engine With Turbine"), then baked into the canonical GLBs at x10 scale.
    //   crank radius r  = 39.78 mm -> 0.398 world units
    //   rod length  L   = 120.69 mm -> 1.207 world units
    //   bore 60 mm, stroke 79.6 mm -> ~225 cc displacement
    static constexpr float kCrankRadius = 0.3978f;
    static constexpr float kRodLength = 1.2069f;
    // Assembly-pose constants (see scripts/bake_assembly.py measurements):
    //   wrist pin Y in the baked rest pose (the assembly was captured at ~9.5 deg)
    //   cam/propeller shaft axis in the ground plane
    static constexpr float kWristPinRestY = 1.59f;
    static constexpr float kCamAxisX = 0.65f;
    static constexpr float kCamAxisY = 0.72f;

    const float crankRadius_{kCrankRadius};
    const float rodLength_{kRodLength};
};

}  // namespace engine
