#include "engine/core/engine_core.h"

#include <algorithm>
#include <cmath>

namespace engine {

void EngineCore::CancelThrottle() {
    ++throttleEpoch_; // reject refreshes from a gesture before a lifecycle change
    throttleUntil_ = {};
    sim_.SetPull(false, 0);
    sim_.CancelThrottle();
}

void EngineCore::SetThrottle(float demand, int epoch) {
    if (paused_ || Pull().Active() || epoch != throttleEpoch_ || State() != RunState::Running) return;
    sim_.SetThrottle(demand);
    throttleUntil_ = {};
    if (demand > 0 && std::isfinite(demand))
        throttleUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(350);
}

void EngineCore::AdvanceSimulation(double seconds) {
    if (paused_) return;
    if (throttleUntil_ != std::chrono::steady_clock::time_point{} &&
        std::chrono::steady_clock::now() >= throttleUntil_) CancelThrottle();
    const auto before = State();
    sim_.Advance(seconds, audioSink_, timeScale_);
    if (before == RunState::Running && State() != before) {
        CancelThrottle();
        sim_.SetBrake(0);
    }
    angle_ = static_cast<float>(sim_.Angle());
}

const char* EngineCore::StateName() const {
    switch (State()) {
        case RunState::Stopped: return "stopped";
        case RunState::Cranking: return "cranking";
        case RunState::Running: return "running";
        case RunState::Catching: return "catching";
        case RunState::Coasting: return "coasting";
        case RunState::Failed: return "failed";
    }
    return "unknown";
}

bool EngineCore::LoadStaticAssembly(const void* data, size_t size, int engineId) {
    if (engineId < 0 || engineId >= kEngineCount) return false;
    const bool loaded = (engineId == 1 ? assembly2_ : assembly_).Load(data, size, engineId);
    if (loaded && engineId == 1) geometryDirty_ = true;
    available_[engineId] = engineId == 1 ? assembly2_.Ready() : assembly_.Ready();
    return loaded;
}

void EngineCore::ReleaseGraphics() {
    assembly_.Destroy();
    assembly2_.Destroy();
    available_[0] = available_[1] = false;
    geometryDirty_ = true;
}

bool EngineCore::Available(int engineId) const {
    if (engineId < 0 || engineId >= kEngineCount) return false;
    return available_[engineId];
}

bool EngineCore::SetEngine(int engineId) {
    // Never mismatch a live simulation with an unavailable cutaway.
    if (!Available(engineId)) return false;
    if (engineId == engineId_) return true;
    CancelThrottle();
    RememberHealth();
    engineId_ = engineId;
    sim_ = ColdStart(engineId, engineId == 1 ? config2t_ : EngineConfig{});
    sim_.SetTune(tune2t_);
    ApplyAllHealth();
    SetIdle(true, .5);
    assembled_ = false;
    angle_ = 0;
    paused_ = false;
    preview_ = false;
    offsetX_ = offsetZ_ = 0;
    return true;
}

void EngineCore::SetInertia(float kgMetresSquared) {
    if (kgMetresSquared > 0.0001f) sim_.inertia = kgMetresSquared;
}

void EngineCore::SetFriction(float coulombTorque, float viscousCoeff) {
    if (coulombTorque >= 0.0f) sim_.dryFriction = coulombTorque;
    if (viscousCoeff >= 0.0f) sim_.viscousFriction = viscousCoeff;
}

void EngineCore::SetPull(bool active, double nm) {
    if (!active) {
        if (Pull().Active()) CancelThrottle();
        return;
    }
    if (paused_ || engineId_ != 1 || State() != RunState::Stopped || !std::isfinite(nm)) return;
    CancelThrottle();
    sim_.SetPull(true, nm);
    angle_ = 0;
}

void EngineCore::SetTune(const EngineTune& tune) {
    tune2t_ = tune.Clamped();
    if (engineId_ != 1) return;
    ResetCold();
    sim_.SetTune(tune2t_);
}

void EngineCore::SetConfig(const EngineConfig& config) {
    const EngineConfig clamped = config.Clamped();
    if (clamped == config2t_) return;
    config2t_ = clamped;
    if (engineId_ != 1) return;
    RememberHealth();
    const auto t = sim_.Telemetry();
    const int fault = t.fault;
    const bool mech = t.mechanicalIdle;
    const double screw = t.idleScrew;
    const int focus = sim_.FocusCylinder();
    CancelThrottle();
    sim_ = ColdStart(1, config2t_);
    sim_.SetTune(tune2t_);
    ApplyAllHealth();
    sim_.SetFocusCylinder(focus);
    sim_.SetFault(fault);
    sim_.SetIdle(mech, screw);
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    paused_ = false;
}

void EngineCore::Rebuild() {
    CancelThrottle();
    sim_.Rebuild();
    for (auto& h : health_[engineId_]) h = {};
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    SetPaused(false);
}

void EngineCore::ResetCold() {
    CancelThrottle();
    sim_.ResetCold();
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    SetPaused(false);
}

void EngineCore::SetTimeScale(float scale) {
    if (scale == 1.f || scale == .25f || scale == .1f || scale == .025f) timeScale_ = scale;
}

void EngineCore::SetPaused(bool paused) {
    if (paused) CancelThrottle();
    paused_ = paused;
    if (!paused) {
        angle_ = static_cast<float>(sim_.Angle());
        preview_ = false;
    }
}

void EngineCore::SetPartVisible(int part, bool visible) {
    if (part < 0 || part >= kPartCount) return;
    if (visible) visible_[engineId_] |= 1u << part;
    else visible_[engineId_] &= ~(1u << part);
}

bool EngineCore::PartVisible(int part) const {
    return part >= 0 && part < kPartCount && (visible_[engineId_] & (1u << part));
}

void EngineCore::SetAngleDegrees(float degrees) {
    if (!paused_) return;
    angle_ = Radians(std::clamp(degrees, 0.f, static_cast<float>(CycleDegrees())));
    preview_ = true;
}

float EngineCore::AngleDegrees() const {
    return angle_ * 57.29577951f;
}

StartTelemetry EngineCore::Telemetry() const {
    auto t = sim_.Telemetry();
    if (preview_) {
        // Manual crank is geometry only: never invent pressure, ignition, reed
        // motion or gas flow. Frozen thermodynamic values are left untouched.
        if (engineId_ == 0) {
            t.volumeCc = 1e6 * ColdStart::Volume(angle_);
            t.intakeMm = ColdStart::LiftMm(angle_, true);
            t.exhaustMm = ColdStart::LiftMm(angle_, false);
        } else {
            double local = angle_;
            if (engineId_ == 1) {
                const int n = sim_.CylinderCount();
                const int focus = sim_.FocusCylinder();
                local = std::fmod(local + focus * 2.0 * 3.14159265358979323846 / n,
                                  2.0 * 3.14159265358979323846);
                if (local < 0) local += 2.0 * 3.14159265358979323846;
            }
            t.volumeCc = 1e6 * sim_.VolumeAt(local);
            t.caseCc = 1e6 * sim_.CaseVolumeAt(local);
            t.intakeMm = t.exhaustMm = 0;
            t.reedMm = 0;
            sim_.PortAreasAt(local, &t.transferAreaMm2, &t.exhaustAreaMm2);
            t.volumeCc = 1e6 * sim_.VolumeAt(local);
        }
        t.spark = t.burn = t.burnProgress = t.intakeFlow = t.exhaustFlow = 0;
        t.reedFlow = t.transferFlow = 0;
    }
    return t;
}

float EngineCore::CylinderAngleDegrees(int slot) const {
    const int n = sim_.CylinderCount();
    const int i = std::clamp(slot, 0, n - 1);
    if (preview_) {
        double local = angle_ + i * 2.0 * 3.14159265358979323846 / n;
        const double cycle = 2.0 * 3.14159265358979323846;
        local = std::fmod(local, cycle);
        if (local < 0) local += cycle;
        return static_cast<float>(local * 57.29577951);
    }
    return static_cast<float>(sim_.LocalAngleFor(i) * 57.29577951);
}

void EngineCore::SetPlaneOffset(float x, float z) {
    offsetX_ = std::clamp(x,-12.f,12.f);
    offsetZ_ = std::clamp(z,-12.f,12.f);
}

EngineCore::Frame EngineCore::Capture() const {
    const bool gas = PartVisible(6) && !preview_ && State() != RunState::Stopped && sim_.Omega() != 0;
    Frame f;
    f.telemetry = Telemetry();
    f.geometry = sim_.Geometry();
    f.config = config2t_;
    f.offset = {offsetX_, 0, offsetZ_};
    f.angle = angle_;
    f.engine = engineId_;
    f.visible = visible_[engineId_];
    f.assembled = assembled_;
    f.gas = gas;
    f.cylinders = CylinderCount();
    f.focusCylinder = FocusCylinder();
    f.clipZ = clipZ_;
    if (engineId_ == 1) {
        const double cycle = 2.0 * 3.14159265358979323846;
        for (int i = 0; i < f.cylinders; ++i) {
            f.cylinderDisplay[i] = sim_.DisplayAt(i);
            if (preview_) {
                double local = angle_ + i * cycle / f.cylinders;
                local = std::fmod(local, cycle);
                if (local < 0) local += cycle;
                f.localAngle[i] = static_cast<float>(local);
                f.cylinderDisplay[i].angleDeg = local * 57.29577951;
                f.cylinderDisplay[i].volumeCc = 1e6 * sim_.VolumeAt(local);
                f.cylinderDisplay[i].caseCc = 1e6 * sim_.CaseVolumeAt(local);
                // Geometry-only scrub: freeze thermodynamics and close the reed.
                f.cylinderDisplay[i].reedMm = 0;
                f.cylinderDisplay[i].reedFlow = 0;
                f.cylinderDisplay[i].transferFlow = 0;
                f.cylinderDisplay[i].exhaustFlow = 0;
                f.cylinderDisplay[i].spark = 0;
                f.cylinderDisplay[i].burn = 0;
                f.cylinderDisplay[i].burnProgress = 0;
            } else {
                f.localAngle[i] = static_cast<float>(sim_.LocalAngleFor(i));
            }
        }
    }
    return f;
}

// Only the GL thread touches the meshes and the last uploaded config. Even a
// full procedural rebuild can safely overlap the next simulation tick.
void EngineCore::Render(const Frame& f, const Mat4& viewProj, const Vec3& cameraPos, int quality) {
    const auto& t = f.telemetry;
    if (f.engine == 1) {
        if (geometryDirty_ || drawnConfig_ != f.config) {
            assembly2_.SetCustomGeometry(&f.geometry, !f.config.IsStock(), f.cylinders);
            drawnConfig_ = f.config;
            geometryDirty_ = false;
        }
        if (f.cylinders <= 1) {
            const auto poses = PositionMechanism2T(f.angle, t, f.gas, quality, f.geometry);
            assembly2_.Draw(viewProj, f.offset, cameraPos, poses.data(), Joint2TCount, f.visible,
                            quality, f.angle, t.temperatureK, f.assembled, f.clipZ);
        } else {
            std::array<Pose, ColdStart::kMaxCylinders * Joint2TCount> poses{};
            std::array<GltfModel::InlineDrawInfo, ColdStart::kMaxCylinders> info{};
            for (int i = 0; i < f.cylinders; ++i) {
                View2T v;
                const auto& d = f.cylinderDisplay[i];
                v.reedMm = float(d.reedMm);
                v.pressureBar = float(d.pressureBar);
                v.caseBar = float(d.caseBar);
                v.reedFlow = float(d.reedFlow);
                v.transferFlow = float(d.transferFlow);
                v.exhaustFlow = float(d.exhaustFlow);
                v.burn = float(d.burn);
                v.burnProgress = float(d.burnProgress);
                v.spark = float(d.spark);
                auto module = PositionMechanism2TView(f.localAngle[i], f.geometry, f.gas, quality, v);
                const float z = (i - (f.cylinders - 1) * 0.5f) *
                                static_cast<float>(f.geometry.inlinePitchMm * 0.01);
                OffsetMechanism2T(module, z);
                for (int j = 0; j < Joint2TCount; ++j)
                    poses[static_cast<size_t>(i * Joint2TCount + j)] = module[j];
                info[i] = {z, float(d.temperatureK)};
            }
            assembly2_.DrawInline(viewProj, f.offset, cameraPos, poses.data(), f.cylinders,
                                  info.data(), f.visible, quality, f.angle, f.assembled, f.clipZ);
        }
    } else {
        const auto poses = PositionMechanism(f.angle, t, f.gas, quality);
        assembly_.Draw(viewProj, f.offset, cameraPos, poses.data(), JointCount, f.visible,
                       quality, f.angle, t.temperatureK, false, f.clipZ);
    }
}

void EngineCore::SetClipZ(float z) {
    if (!std::isfinite(z)) return;
    clipZ_ = std::clamp(z, -1.2f, 2.0f);
}

void EngineCore::HandCrank(float deltaDegrees) {
    if (!std::isfinite(deltaDegrees)) return;
    if (!paused_ && State() != RunState::Stopped) return;
    const float cycle = engineId_ == 1 ? 360.f : 720.f;
    float deg = AngleDegrees() + deltaDegrees;
    deg = std::fmod(deg, cycle);
    if (deg < 0.f) deg += cycle;
    angle_ = Radians(deg);
    preview_ = true;
}

int EngineCore::PickPart(const Vec3& rayOrigin, const Vec3& rayDir) const {
    const Frame f = Capture();
    const auto& t = f.telemetry;
    if (f.engine == 1) {
        if (f.cylinders <= 1) {
            const auto poses = PositionMechanism2T(f.angle, t, false, 0, f.geometry);
            return assembly2_.Pick(rayOrigin, rayDir, f.offset, poses.data(), Joint2TCount,
                                   f.visible, f.assembled, f.clipZ);
        }
        std::array<Pose, ColdStart::kMaxCylinders * Joint2TCount> poses{};
        for (int i = 0; i < f.cylinders; ++i) {
            View2T v;
            const auto& d = f.cylinderDisplay[i];
            v.reedMm = float(d.reedMm);
            auto module = PositionMechanism2TView(f.localAngle[i], f.geometry, false, 0, v);
            const float z = (i - (f.cylinders - 1) * 0.5f) *
                            static_cast<float>(f.geometry.inlinePitchMm * 0.01);
            OffsetMechanism2T(module, z);
            for (int j = 0; j < Joint2TCount; ++j)
                poses[static_cast<size_t>(i * Joint2TCount + j)] = module[j];
        }
        return assembly2_.PickInline(rayOrigin, rayDir, f.offset, poses.data(), f.cylinders,
                                     f.visible, f.assembled, f.clipZ);
    }
    const auto poses = PositionMechanism(f.angle, t, false, 0);
    return assembly_.Pick(rayOrigin, rayDir, f.offset, poses.data(), JointCount,
                          f.visible, false, f.clipZ);
}

} // namespace engine
