#pragma once

#include "math_types.h"

namespace engine {

class OrbitCamera {
public:
    OrbitCamera();

    void Reset();
    void Orbit(float deltaYaw, float deltaPitch);
    void Pan(float deltaX, float deltaY);
    void Zoom(float deltaDistance);

    void SetViewport(int width, int height);
    // Normalized NDC lens shift (-1..1) so floating HUD/sheets never obscure
    // the framed engine without distorting perspective.
    void SetProjectionOffset(float ndcX, float ndcY);

    // Store only the orbit, never the viewport or the current lens shift.
    struct View {
        Vec3 target;
        float distance, yaw, pitch;
    };
    View CurrentView() const { return {target_, distance_, yaw_, pitch_}; }
    void Interpolate(const View& from, const View& to, float progress);

    // Width and height are measured in world units at the focal plane.
    void Frame(Vec3 target, float width, float height, float yaw, float pitch);
    // Perspective fit in the usable fraction of a lens-shifted viewport.
    View FitBounds(Vec3 lo, Vec3 hi, float yaw, float pitch, Vec2 usable) const;

    // Unprojects normalized viewport coords (0..1, origin top-left) to a world ray.
    void ScreenRay(float nx, float ny, Vec3& origin, Vec3& direction) const;

    Mat4 ViewMatrix() const;
    Mat4 ProjectionMatrix() const;
    Vec3 EyePosition() const;
    Vec3 Target() const { return target_; }

    float Distance() const { return distance_; }
    float Yaw() const { return yaw_; }
    float Pitch() const { return pitch_; }

private:
    void ClampAngles();
    void ClampDistance();

    Vec3 target_{0.0f, 0.0f, 0.0f};
    float distance_{6.0f};
    float yaw_{0.78539816339f};  // 45 degrees
    float pitch_{0.610865238f};  // ~35 degrees
    int viewportWidth_{1};
    int viewportHeight_{1};
    float ndcOffsetX_{0.0f};
    float ndcOffsetY_{0.0f};

    static constexpr float kFov = 30.0f;
    // From a ring end gap to an entire expansion chamber on a narrow phone.
    static constexpr float kMinDistance = .02f;
    static constexpr float kMaxDistance = 1024.f;
};

}  // namespace engine
