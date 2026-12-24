#include "engine/core/engine_core.h"

#include <algorithm>
#include <cmath>

namespace engine {

void EngineCore::Update(float deltaTime) {
    if (paused_) return;
    sim_.Advance(deltaTime * timeScale_);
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

void EngineCore::SetInertia(float kgMetresSquared) {
    if (kgMetresSquared > 0.0001f) sim_.inertia = kgMetresSquared;
}

void EngineCore::SetFriction(float coulombTorque, float viscousCoeff) {
    if (coulombTorque >= 0.0f) sim_.dryFriction = coulombTorque;
    if (viscousCoeff >= 0.0f) sim_.viscousFriction = viscousCoeff;
}

void EngineCore::ResetCold() {
    sim_.ResetCold();
    SetPaused(false);
}

void EngineCore::SetTimeScale(float scale) {
    if (scale == 1.f || scale == .25f || scale == .1f || scale == .025f) timeScale_ = scale;
}

void EngineCore::SetPaused(bool paused) {
    paused_ = paused;
    if (!paused) {
        angle_ = static_cast<float>(sim_.Angle());
        preview_ = false;
    }
}

void EngineCore::SetPartVisible(int part, bool visible) {
    if (part < 0 || part >= kPartCount) return;
    if (visible) visible_ |= 1u << part;
    else visible_ &= ~(1u << part);
}

bool EngineCore::PartVisible(int part) const {
    return part >= 0 && part < kPartCount && (visible_ & (1u << part));
}

void EngineCore::SetAngleDegrees(float degrees) {
    if (!paused_) return;
    angle_ = Radians(std::clamp(degrees, 0.f, 720.f));
    preview_ = true;
}

float EngineCore::AngleDegrees() const {
    return angle_ * 57.29577951f;
}

StartTelemetry EngineCore::Telemetry() const {
    auto t = sim_.Telemetry();
    if (preview_) {
        // Manual crank is geometry only: never invent pressure, ignition or gas flow.
        t.volumeCc = 1e6 * ColdStart::Volume(angle_);
        t.intakeMm = ColdStart::LiftMm(angle_, true);
        t.exhaustMm = ColdStart::LiftMm(angle_, false);
        t.spark = t.burn = t.intakeFlow = t.exhaustFlow = 0;
    }
    return t;
}

void EngineCore::SetPlaneOffset(float x, float z) {
    offsetX_ = std::clamp(x,-12.f,12.f);
    offsetZ_ = std::clamp(z,-12.f,12.f);
}

void EngineCore::Render(const Mat4& viewProj, const Vec3& cameraPos, int quality) {
    const auto t = Telemetry();
    const bool gas = PartVisible(6) && !preview_ && State() != RunState::Stopped && sim_.Omega() > 0;
    const auto poses = PositionMechanism(angle_, t, gas, quality);
    assembly_.Draw(viewProj, {offsetX_,0,offsetZ_}, cameraPos, poses, visible_, quality,
                   angle_, t.temperatureK);
}

} // namespace engine
