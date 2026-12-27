#include "camera.h"

#include <algorithm>

namespace engine {

namespace {
constexpr float kPitchMin = -1.55f;  // -88.8 degrees
constexpr float kPitchMax = 1.55f;   // 88.8 degrees
// A full-screen swipe (~1000px) should turn the view about half a revolution,
// so the drag feels connected to the object rather than sluggish.
constexpr float kOrbitSensitivity = 0.0055f;
constexpr float kPanSensitivity = 0.0016f;
constexpr float kZoomSensitivity = 0.7f;
}  // namespace

OrbitCamera::OrbitCamera() {
    Reset();
}

void OrbitCamera::Reset() {
    target_ = Vec3{0.0f, 0.0f, 0.0f};
    distance_ = 6.0f;
    yaw_ = 0.78539816339f;   // 45 degrees
    pitch_ = 0.6108652382f;  // 35 degrees
    viewportWidth_ = 1;
    viewportHeight_ = 1;
}

void OrbitCamera::Orbit(float deltaYaw, float deltaPitch) {
    yaw_ += deltaYaw * kOrbitSensitivity;
    pitch_ -= deltaPitch * kOrbitSensitivity;
    ClampAngles();
}

void OrbitCamera::Pan(float deltaX, float deltaY) {
    // Translate along camera's right and up axes.
    const Vec3 eye = Vec3{
        target_.x + distance_ * std::cos(pitch_) * std::sin(yaw_),
        target_.y + distance_ * std::sin(pitch_),
        target_.z + distance_ * std::cos(pitch_) * std::cos(yaw_)
    };

    const Vec3 forward = Normalize(target_ - eye);
    const Vec3 worldUp{0.0f, 1.0f, 0.0f};
    const Vec3 right = Normalize(Cross(forward, worldUp));
    const Vec3 up = Normalize(Cross(right, forward));

    const float scale = distance_ * kPanSensitivity;
    target_ += right * (-deltaX * scale);
    target_ += up * (deltaY * scale);
}

void OrbitCamera::Zoom(float deltaDistance) {
    distance_ *= std::exp(-deltaDistance * kZoomSensitivity);
    ClampDistance();
}

void OrbitCamera::SetViewport(int width, int height) {
    viewportWidth_ = std::max(1, width);
    viewportHeight_ = std::max(1, height);
}

void OrbitCamera::SetProjectionOffset(float ndcX, float ndcY) {
    ndcOffsetX_ = Clamp(ndcX, -0.65f, 0.65f);
    ndcOffsetY_ = Clamp(ndcY, -0.65f, 0.65f);
}

void OrbitCamera::ScreenRay(float nx, float ny, Vec3& origin, Vec3& direction) const {
    const Vec3 eye = EyePosition();
    const Vec3 forward = Normalize(target_ - eye);
    const Vec3 worldUp{0.0f, 1.0f, 0.0f};
    const Vec3 right = Normalize(Cross(forward, worldUp));
    const Vec3 up = Normalize(Cross(right, forward));
    const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(viewportHeight_);
    const float tanHalf = std::tan(Radians(kFov) * 0.5f);
    const float ndcX = 2.0f * nx - 1.0f - ndcOffsetX_;
    const float ndcY = 1.0f - 2.0f * ny - ndcOffsetY_;
    origin = eye;
    direction = Normalize(forward + right * (ndcX * aspect * tanHalf) + up * (ndcY * tanHalf));
}

void OrbitCamera::Frame(Vec3 target, float width, float height, float yaw, float pitch) {
    target_ = target;
    yaw_ = yaw;
    pitch_ = pitch;
    const float aspect = static_cast<float>(viewportWidth_) / viewportHeight_;
    distance_ = .5f * std::max(height, width/aspect) / std::tan(Radians(kFov)*.5f);
    ClampDistance();
}

Mat4 OrbitCamera::ViewMatrix() const {
    const Vec3 eye = EyePosition();
    const Vec3 up{0.0f, 1.0f, 0.0f};
    return LookAt(eye, target_, up);
}

Mat4 OrbitCamera::ProjectionMatrix() const {
    const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(viewportHeight_);
    Mat4 proj = Perspective(Radians(kFov), aspect, 0.05f, 128.0f);
    proj.data[8] -= ndcOffsetX_;
    proj.data[9] -= ndcOffsetY_;
    return proj;
}

Vec3 OrbitCamera::EyePosition() const {
    return Vec3{
        target_.x + distance_ * std::cos(pitch_) * std::sin(yaw_),
        target_.y + distance_ * std::sin(pitch_),
        target_.z + distance_ * std::cos(pitch_) * std::cos(yaw_)
    };
}

void OrbitCamera::ClampAngles() {
    if (yaw_ > 3.14159265f) {
        yaw_ -= 6.2831853f;
    } else if (yaw_ < -3.14159265f) {
        yaw_ += 6.2831853f;
    }
    pitch_ = Clamp(pitch_, kPitchMin, kPitchMax);
}

void OrbitCamera::ClampDistance() {
    distance_ = Clamp(distance_, minDistance_, maxDistance_);
}

}  // namespace engine
