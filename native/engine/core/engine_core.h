#pragma once

#include "engine/core/cold_start.h"
#include "engine/core/gltf_model.h"
#include <array>
#include <chrono>
#include <memory>

namespace engine {

class EngineCore {
public:
    using RunState = engine::RunState;
    static constexpr float kMaxRpm = ColdStart::kMaxRpm;
    static constexpr int kPartCount = 7;
    static constexpr int kEngineCount = 2;

    // App presets use a fixed idle opening. The governor is opt-in on the bench.
    EngineCore() { SetIdle(true, .5); }
    void Update(double deltaTime) { AdvanceSimulation(deltaTime * timeScale_); }
    void AdvanceSimulation(double seconds);
    struct Frame {
        StartTelemetry telemetry;
        Geometry2T geometry;
        EngineConfig config;
        EngineAssemblySpec benchSpec{};
        int benchStage = -1;
        bool benchPreview = false;
        int wearPercent = 0;
        Vec3 offset;
        float angle;
        int engine;
        unsigned visible;
        bool assembled, gas;
        int cylinders = 1, focusCylinder = 0;
        float clipZ = 2.0f;
        std::array<CylinderDisplay, ColdStart::kMaxCylinders> cylinderDisplay{};
        std::array<float, ColdStart::kMaxCylinders> localAngle{};
    };
    Frame Capture() const;
    void Render(const Frame& frame, const Mat4& viewProj, const Vec3& cameraPos, int quality);
    // Assets are preloaded per graphics context before startup. Engine 0 is the
    // OHV four-stroke, engine 1 the reed two-stroke; defaults keep 4T callers.
    bool LoadStaticAssembly(const void* data, size_t size, int engineId = 0);
    void ReleaseGraphics();
    bool Available(int engineId) const;
    bool SetEngine(int engineId);
    int EngineId() const { return engineId_; }
    // Refreshed during Render; true when the parameterised 2T build is drawn.
    bool ProceduralGeometry() const { return assembly2_.CustomGeometry() || assembly2_.InlineGeometry(); }
    int ProceduralTriangles() const { return assembly2_.ProceduralTriangles(); }
    int AvailableMask() const { return (Available(0) ? 1 : 0) | (Available(1) ? 2 : 0); }
    std::array<double, 73> CaseTrace() const { return sim_.CaseTrace(); }

    void SetRpm(float rpm) {
        if (rpm <= 0) {
            CancelThrottle();
            sim_.SetBrake(0);
        } else if (Pull().Active() || job_) return;
        sim_.SetRpm(rpm);
    }
    void SetIdle(bool mechanical, double screw) {
        if (!Pull().Active()) sim_.SetIdle(mechanical, screw);
    }
    void SetAssembled(bool assembled) { assembled_ = engineId_ == 1 && assembled; }
    bool Assembled() const { return assembled_; }
    void SetThrottle(float demand, int epoch);
    void CancelThrottle();
    int ThrottleEpoch() const { return throttleEpoch_; }
    void SetFault(int fault) { if (!job_ && !Pull().Active()) sim_.SetFault(fault); }
    const EngineTune& Tune() const { return tune2t_; }
    void SetTune(const EngineTune& tune);
    void SetBrake(double nm) {
        if (!paused_ && !Pull().Active() && State() == RunState::Running) sim_.SetBrake(nm);
    }
    void SetPull(bool active, double nm);
    const DynoPull& Pull() const { return sim_.Pull(); }
    // Two-stroke configuration is validated (clamped) here; the live solver and
    // procedural cutaway geometry are rebuilt while wear/damage are preserved.
    void SetConfig(const EngineConfig& config);
    const EngineConfig& Config() const { return config2t_; }
    const Geometry2T& Geometry() const { return sim_.Geometry(); }
    void SetHealth(double wear, double fouling, int knocks, double knockDamage,
                   double overRevDamage, double heatDamage) {
        sim_.SetHealth(wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
        RememberHealth();
    }
    void SetCylinderHealth(int slot, double wear, double fouling, int knocks,
                           double knockDamage, double overRevDamage, double heatDamage) {
        if (engineId_ != 1 || slot < 0 || slot >= ColdStart::kMaxCylinders) return;
        if (slot < sim_.CylinderCount()) {
            sim_.SetCylinderHealth(slot, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
            health_[1][slot] = sim_.HealthAt(slot);
        } else {
            // Inactive slots still carry stored damage into later count changes.
            const auto unit = [](double v) {
                return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
            };
            health_[1][slot] = {unit(wear), unit(fouling), unit(knockDamage),
                                unit(overRevDamage), unit(heatDamage), std::max(0, knocks)};
        }
    }
    int CylinderCount() const { return engineId_ == 1 ? sim_.CylinderCount() : 1; }
    int FocusCylinder() const { return engineId_ == 1 ? sim_.FocusCylinder() : 0; }
    // Focus changes readouts, trace and camera only; never physics or timing.
    void SetFocusCylinder(int slot) { if (engineId_ == 1) sim_.SetFocusCylinder(slot); }
    void SetCylinderAngleDegrees(int slot, float degrees) {
        if (!paused_ || engineId_ != 1) return;
        const int n = sim_.CylinderCount();
        const int i = std::clamp(slot, 0, n - 1);
        float shaft = degrees - i * 360.f / n;
        while (shaft < 0) shaft += 360.f;
        while (shaft >= 360.f) shaft -= 360.f;
        angle_ = Radians(shaft);
        preview_ = true;
        sim_.SetFocusCylinder(i);
    }
    float CylinderAngleDegrees(int slot) const;
    CylinderDisplay DisplayAt(int slot) const { return sim_.DisplayAt(slot); }
    HealthState HealthAt(int slot) const { return sim_.HealthAt(slot); }
    double TotalDisplacementCc() const { return sim_.TotalDisplacementCc(); }
    double BrakeLimit() const { return sim_.BrakeLimit(); }
    void Rebuild();
    void ResetCold();
    std::string BenchCommand(const std::string& json);
    std::string WorkshopState() const;
    bool RestoreWorkshopState(const std::string& json);
    bool CanService() const {
        return engineId_ == 1 && !Pull().Active() &&
               (State() == RunState::Stopped || State() == RunState::Failed);
    }
    void SetAssemblyJson(const std::string& json) {
        if (!CanService() || job_) return;
        sim_.SetSpec(EngineAssemblySpec::FromJson(json));
        RememberHealth();
    }
    std::string GetAssemblyJson() const { return sim_.Spec().ToJson(); }
    void ServicePart(int action) {
        if (!CanService() || job_) return;
        sim_.ServicePart(action);
        RememberHealth();
    }
    std::string RunShopDiagnosticsJson() const { return sim_.RunDiagnostics().ToJson(); }
    void SetPaused(bool paused);
    void SetTimeScale(float scale);
    // Non-owning; detach with nullptr before destroying the sink.
    void SetAudioSink(AudioSink* sink) { audioSink_ = sink; }
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    // Interactive thumb hand-cranking when Stopped or Paused.
    void HandCrank(float deltaDegrees);
    // Interactive cutaway section plane along local Z (>= 1.9 disables).
    void SetClipZ(float z);
    float ClipZ() const { return clipZ_; }
    // CPU ray-triangle pick against visible opaque parts; returns 0..6 or -1.
    int PickPart(const Vec3& rayOrigin, const Vec3& rayDir) const;
    // Selection highlight state; part=-1 clears. Stored scalars only, safe to
    // call from the control thread like the other live commands.
    void SetSelection(int part, int cylinder, unsigned groupMask) {
        assembly_.SetSelection(part, cylinder, groupMask);
        assembly2_.SetSelection(part, cylinder, groupMask);
    }
    // Filed ring end-face centers for the gap dimension; see GltfModel.
    bool RingGapEndpoints(int cylinder, Vec3& a, Vec3& b) const {
        return assembly2_.RingGapEndpoints(cylinder, a, b);
    }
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
    int CycleDegrees() const { return engineId_ == 1 ? 360 : 720; }
    float CrankRadius() const { return ColdStart::kRadius*10; }
    float RodLength() const { return ColdStart::kRod*10; }

    void SetPlaneOffset(float x, float z);
    float PlaneOffsetX() const { return offsetX_; }
    float PlaneOffsetZ() const { return offsetZ_; }

private:
    // Wear and damage survive engine switching and count changes by cylinder
    // slot; only an explicit Rebuild clears one engine's slots.
    using Health = HealthState;
    void ApplyHealth(int slot, const Health& h) {
        if (engineId_ == 1)
            sim_.RestoreHealthAt(slot, h);
        else
            sim_.SetHealth(h.wear, h.fouling, h.knocks, h.knockDamage, h.overRevDamage, h.heatDamage);
    }
    void ApplyAllHealth() {
        if (engineId_ == 1) {
            for (int i = 0; i < sim_.CylinderCount(); ++i) ApplyHealth(i, health_[1][i]);
        } else {
            ApplyHealth(0, health_[0][0]);
        }
    }
    void RememberHealth() {
        if (engineId_ == 1) {
            installedSpec_ = sim_.Spec();
            for (int i = 0; i < sim_.CylinderCount(); ++i) health_[1][i] = sim_.HealthAt(i);
        } else {
            const auto& h = sim_.HealthAt(0);
            health_[0][0] = h;
        }
    }

    GltfModel assembly_;
    GltfModel assembly2_;
    ColdStart sim_;
    // A service session is an isolated copy. Only Finish may install its rings.
    std::unique_ptr<ColdStart> job_;
    bool practice_ = false, fitted_ = false, retested_ = false;
    int stage_ = -1;
    EngineAssemblySpec installedSpec_{};
    struct Draft {
        EngineConfig config;
        EngineAssemblySpec spec;
        Geometry2T geometry;
        int slot = 0;
    };
    std::unique_ptr<Draft> draft_;
    double drawnHead_ = -1, drawnExhaust_ = -1;
    std::array<std::array<Health, ColdStart::kMaxCylinders>, kEngineCount> health_{};
    int throttleEpoch_ = 0;
    std::chrono::steady_clock::time_point throttleUntil_{};
    AudioSink* audioSink_ = nullptr;
    int engineId_ = 0;
    float angle_ = 0;
    float timeScale_ = 1;
    bool paused_ = false;
    bool preview_ = false;
    bool assembled_ = false;
    unsigned visible_[kEngineCount] = {
        (1u << kPartCount) - 1, (1u << kPartCount) - 1
    };
    float offsetX_ = 0, offsetZ_ = 0;
    float clipZ_ = 2.0f;
    EngineConfig config2t_{};
    EngineTune tune2t_{};
    bool available_[kEngineCount]{};  // Live commands must never inspect GL mesh vectors.
    EngineConfig drawnConfig_{};      // GL-thread only; invalidated on context recreation.
    bool geometryDirty_ = true;
};
} // namespace engine
