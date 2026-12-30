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
    ndcOffsetX_ = Clamp(ndcX, -1.f, 1.f);
    ndcOffsetY_ = Clamp(ndcY, -1.f, 1.f);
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

OrbitCamera::View OrbitCamera::FitBounds(Vec3 lo, Vec3 hi, float yaw, float pitch,
                                         Vec2 usable) const {
    const Vec3 center = (lo + hi) * .5f;
    const Vec3 half = (hi - lo) * .5f;
    pitch = Clamp(pitch, kPitchMin, kPitchMax);
    const Vec3 back{std::cos(pitch)*std::sin(yaw), std::sin(pitch),
                    std::cos(pitch)*std::cos(yaw)};
    const Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    const Vec3 up = Cross(back, right);
    const float aspect = static_cast<float>(viewportWidth_) / viewportHeight_;
    const float slope = std::tan(Radians(kFov)*.5f) * .91f; // leave room at the edges
    const float sx = slope * aspect * std::max(.01f, usable.x);
    const float sy = slope * std::max(.01f, usable.y);
    float distance = 0;
    // Each corner has its own depth, particularly important for a long bank
    // viewed obliquely. Fit all eight against both pairs of frustum planes.
    for (float x : {-half.x, half.x}) for (float y : {-half.y, half.y})
        for (float z : {-half.z, half.z}) {
            const Vec3 p{x,y,z};
            distance = std::max(distance, Dot(p, back) +
                std::max(std::abs(Dot(p, right))/sx, std::abs(Dot(p, up))/sy));
        }
    return {center, Clamp(distance, kMinDistance, kMaxDistance), yaw, pitch};
}

void OrbitCamera::Interpolate(const View& from, const View& to, float progress) {
    if (progress >= 1.f) {
        target_ = to.target;
        distance_ = to.distance;
        yaw_ = to.yaw;
        pitch_ = to.pitch;
        return;
    }
    const float t = progress * progress * (3.f - 2.f * progress);
    // Zoom at a constant relative rate. Do most of the translation while
    // wide, so a pipe-to-ring move doesn't pan across the engine at macro.
    distance_ = from.distance * std::pow(to.distance / from.distance, t);
    const float delta = to.distance - from.distance;
    const float pan = std::abs(delta) < 1e-4f ? t : (distance_ - from.distance) / delta;
    target_ = from.target + (to.target - from.target) * pan;
    yaw_ = from.yaw + std::remainder(to.yaw - from.yaw, Radians(360.f)) * t;
    pitch_ = from.pitch + (to.pitch - from.pitch) * t;
}

Mat4 OrbitCamera::ViewMatrix() const {
    const Vec3 eye = EyePosition();
    const Vec3 up{0.0f, 1.0f, 0.0f};
    return LookAt(eye, target_, up);
}

Mat4 OrbitCamera::ProjectionMatrix() const {
    const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(viewportHeight_);
    // At ring scale a fixed 5 mm near plane can cut through the subject.
    // Conversely, preserve depth precision for long-pipe overview shots.
    const float nearPlane = std::max(distance_ - 64.f, std::min(.05f, distance_ * .08f));
    Mat4 proj = Perspective(Radians(kFov), aspect, nearPlane, std::max(128.f, distance_ + 64.f));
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
    distance_ = Clamp(distance_, kMinDistance, kMaxDistance);
}

}  // namespace engine
