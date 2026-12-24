#pragma once

#include "engine/core/cold_start.h"
#include "engine/core/gltf_model.h"

namespace engine {

class EngineCore {
public:
    using RunState = engine::RunState;
    static constexpr float kMaxRpm = ColdStart::kMaxRpm;
    static constexpr int kPartCount = 7;

    void Update(float deltaTime);
    void Render(const Mat4& viewProj, const Vec3& cameraPos, int quality);
    bool LoadStaticAssembly(const void* data, size_t size) { return assembly_.Load(data, size); }
    void ReleaseGraphics() { assembly_.Destroy(); }

    void SetRpm(float rpm) { sim_.SetRpm(rpm); }
    void SetFault(int fault) { sim_.SetFault(fault); }
    void ResetCold();
    void SetPaused(bool paused);
    void SetTimeScale(float scale);
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    void SetInertia(float kgMetresSquared);
    void SetFriction(float coulombTorque, float viscousCoeff);
    float Inertia() const { return sim_.inertia; }
    float CoulombFriction() const { return sim_.dryFriction; }
    float ViscousFriction() const { return sim_.viscousFriction; }
    float Omega() const { return sim_.Omega(); }
    float ActualRpm() const { return sim_.ActualRpm(); }
    float Rpm() const { return sim_.Target(); }
    bool Paused() const { return paused_; }
    float TimeScale() const { return timeScale_; }
    RunState State() const { return sim_.State(); }
    StartTelemetry Telemetry() const;
    const char* StateName() const;
    bool PartVisible(int part) const;
    float AngleDegrees() const;
    float CrankRadius() const { return ColdStart::kRadius*10; }
    float RodLength() const { return ColdStart::kRod*10; }

    void SetPlaneOffset(float x, float z);
    float PlaneOffsetX() const { return offsetX_; }
    float PlaneOffsetZ() const { return offsetZ_; }

private:
    GltfModel assembly_;
    ColdStart sim_;
    float angle_ = 0;
    float timeScale_ = 1;
    bool paused_ = false;
    bool preview_ = false;
    unsigned visible_ = (1u << kPartCount) - 1;
    float offsetX_ = 0, offsetZ_ = 0;
};
} // namespace engine
