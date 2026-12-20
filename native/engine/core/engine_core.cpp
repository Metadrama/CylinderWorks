#include "engine/core/engine_core.h"
#include <cmath>

namespace engine {

EngineCore::EngineCore() = default;
EngineCore::~EngineCore() = default;

void EngineCore::Update(float deltaTime) {
    if (paused_) {
        return;
    }
    // rpm = rotations per minute.
    // rotations per second = rpm / 60
    // radians per second = (rpm / 60) * 2 * PI
    const float radiansPerSecond = (rpm_ / 60.0f) * 6.283185307f;
    angle_ += radiansPerSecond * deltaTime;
    while (angle_ > 6.283185307f) {
        angle_ -= 6.283185307f;
    }
    while (angle_ < 0.0f) {
        angle_ += 6.283185307f;
    }
}

void EngineCore::SetRpm(float rpm) {
    if (rpm < 0.0f) rpm = 0.0f;
    if (rpm > kMaxRpm) rpm = kMaxRpm;
    rpm_ = rpm;
}

void EngineCore::SetPaused(bool paused) {
    paused_ = paused;
}

void EngineCore::SetPartVisible(int part, bool visible) {
    if (part >= 0 && part < 3) {
        partVisible_[part] = visible;
    }
}

bool EngineCore::PartVisible(int part) const {
    if (part < 0 || part >= 3) {
        return false;
    }
    return partVisible_[part];
}

void EngineCore::SetAngleDegrees(float degrees) {
    float rad = degrees * 0.01745329252f;
    while (rad > 6.283185307f) rad -= 6.283185307f;
    while (rad < 0.0f) rad += 6.283185307f;
    angle_ = rad;
}

float EngineCore::AngleDegrees() const {
    return angle_ * 57.29577951f;
}

void EngineCore::Render(const Mat4& viewProj, const Vec3& cameraPos) {
    // The three GLBs were re-baked in Blender (see assets/3d/) so the meshes
    // are already in world units (x10 of CAD metres) and oriented for this code:
    //   crankshaft     - shaft axis is Z, origin on the shaft axis, crank pin on +Y
    //   connecting_rod - big-end bore at origin, rod axis along +Y
    //   piston         - wrist pin at origin, crown on +Y
    // No per-part scale or axis fix-up is needed any more.

    // Crankshaft: rotation about its own shaft (Z).
    Mat4 crankModel = Mat4::RotateZ(angle_);
    if (partVisible_[0]) {
        crankshaft_.Draw(viewProj, crankModel, cameraPos);
    }

    // Slider-crank kinematics, crank pin on +Y:
    // pin = (-r sin t, r cos t); piston-pin y = r cos t + sqrt(L^2 - r^2 sin^2 t)
    const float r = crankRadius_;
    const float L = rodLength_;
    const float s_theta = std::sin(angle_);
    const float c_theta = std::cos(angle_);
    const float y = r * c_theta + std::sqrt(L * L - (r * s_theta) * (r * s_theta));

    // Connecting rod: pivot on its big-end bore (rod-local origin), put that on
    // the crank pin, then tilt the rod toward the piston pin.
    const float pinX = -r * s_theta;
    const float pinY = r * c_theta;
    // RotateZ(a) maps the rod's +Y axis to (-sin a, cos a). We need the rod to
    // point at (0 - pinX, y - pinY), so a = +phi (the minus sign flips the rod
    // to the wrong side and its small end misses the piston pin).
    const float phi = std::atan2(pinX, y - pinY);
    Mat4 rodModel = Multiply(Mat4::Translate(Vec3{pinX, pinY, 0.0f}), Mat4::RotateZ(phi));
    if (partVisible_[1]) {
        connectingRod_.Draw(viewProj, rodModel, cameraPos);
    }

    // Piston: wrist pin sits on the piston-pin height; only Y moves.
    Mat4 pistonModel = Mat4::Translate(Vec3{0.0f, y, 0.0f});
    if (partVisible_[2]) {
        piston_.Draw(viewProj, pistonModel, cameraPos);
    }
}

bool EngineCore::LoadCrankshaft(const void* data, size_t size) {
    return crankshaft_.Load(data, size);
}

bool EngineCore::LoadPiston(const void* data, size_t size) {
    return piston_.Load(data, size);
}

bool EngineCore::LoadConnectingRod(const void* data, size_t size) {
    return connectingRod_.Load(data, size);
}

}  // namespace engine
