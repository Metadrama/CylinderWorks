#include "engine/core/engine_core.h"
#include <algorithm>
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

void EngineCore::SetPlaneOffset(float x, float z) {
    // Clamp to the grid so the assembly cannot be dragged off into nothing.
    const float limit = 12.0f;
    if (x < -limit) x = -limit;
    if (x > limit) x = limit;
    if (z < -limit) z = -limit;
    if (z > limit) z = limit;
    offsetX_ = x;
    offsetZ_ = z;
}

void EngineCore::Render(const Mat4& viewProj, const Vec3& cameraPos) {
    // The three GLBs were re-baked in Blender (see assets/3d/) so the meshes
    // are already in world units (x10 of CAD metres) and oriented for this code:
    //   crankshaft     - shaft axis is Z, origin on the shaft axis, crank pin on +Y
    //   connecting_rod - big-end bore at origin, rod axis along +Y
    //   piston         - wrist pin at origin, crown on +Y
    // No per-part scale or axis fix-up is needed any more.
    //
    // The remaining assembly parts (scripts/bake_assembly.py) are baked into the
    // same frame from the CAD assembly's node transforms, so they need no
    // model matrix except the rotor rotations below.
    const Mat4 root = Mat4::Translate(Vec3{offsetX_, 0.0f, offsetZ_});

    // Slider-crank kinematics, crank pin on +Y:
    // pin = (-r sin t, r cos t); piston-pin y = r cos t + sqrt(L^2 - r^2 sin^2 t)
    const float r = crankRadius_;
    const float L = rodLength_;
    const float s_theta = std::sin(angle_);
    const float c_theta = std::cos(angle_);
    const float y = r * c_theta + std::sqrt(L * L - (r * s_theta) * (r * s_theta));

    // Crankshaft: rotation about its own shaft (Z).
    const Mat4 crankModel = Multiply(root, Mat4::RotateZ(angle_));
    if (partVisible_[0]) {
        crankshaft_.Draw(viewProj, crankModel, cameraPos);
    }

    // Driving gear: mounted on the crank, spins with it.
    drivingGear_.Draw(viewProj, crankModel, cameraPos);

    // Connecting rod: pivot on its big-end bore (rod-local origin), put that on
    // the crank pin, then tilt the rod toward the piston pin.
    const float pinX = -r * s_theta;
    const float pinY = r * c_theta;
    // RotateZ(a) maps the rod's +Y axis to (-sin a, cos a). We need the rod to
    // point at (0 - pinX, y - pinY), so a = +phi (the minus sign flips the rod
    // to the wrong side and its small end misses the piston pin).
    const float phi = std::atan2(pinX, y - pinY);
    const Mat4 rodModel = Multiply(
        root, Multiply(Mat4::Translate(Vec3{pinX, pinY, 0.0f}), Mat4::RotateZ(phi)));
    if (partVisible_[1]) {
        connectingRod_.Draw(viewProj, rodModel, cameraPos);
    }

    // Piston: wrist pin sits on the piston-pin height; only Y moves.
    const Mat4 pistonModel = Multiply(root, Mat4::Translate(Vec3{0.0f, y, 0.0f}));
    if (partVisible_[2]) {
        piston_.Draw(viewProj, pistonModel, cameraPos);
    }

    // Wrist pin: baked in the assembly rest pose (centre at y = kWristPinRestY),
    // so it only needs the difference between the live pin height and rest.
    const Mat4 wristModel =
        Multiply(root, Mat4::Translate(Vec3{0.0f, y - kWristPinRestY, 0.0f}));
    wristPin_.Draw(viewProj, wristModel, cameraPos);

    // Static assembly: cover, rockers, pushrods, valves, retainers. Baked in
    // place, so the root translation is the whole transform.
    staticAssembly_.Draw(viewProj, root, cameraPos);

    // Cam train (camshaft + cam gear + propeller): turns at half crank speed in
    // the opposite direction, about its own axis at (kCamAxisX, kCamAxisY).
    const Mat4 toCamAxis = Mat4::Translate(Vec3{-kCamAxisX, -kCamAxisY, 0.0f});
    const Mat4 fromCamAxis = Mat4::Translate(Vec3{kCamAxisX, kCamAxisY, 0.0f});
    const Mat4 camModel = Multiply(
        root, Multiply(fromCamAxis, Multiply(Mat4::RotateZ(-angle_ * 0.5f), toCamAxis)));
    camTrain_.Draw(viewProj, camModel, cameraPos);
}

bool EngineCore::RestBounds(Vec3* outMin, Vec3* outMax) const {
    // The parts are modelled around their own pivots (rod at the big-end bore,
    // piston at the wrist pin), so their local bounds are not where they sit in
    // the assembly. Offset each one by its rest-pose model translation.
    const float r = crankRadius_;
    const float L = rodLength_;
    // angle 0: crank pin on +Y, rod straight up, piston pin at r + L.
    const float pinX = 0.0f, pinY = r;
    const float y = r + L;
    const float phi = std::atan2(pinX, y - pinY);

    const struct {
        const GltfModel* model;
        Vec3 offset;
    } parts[] = {
        {&crankshaft_, Vec3{0.0f, 0.0f, 0.0f}},
        {&connectingRod_, Vec3{pinX, pinY, 0.0f}},
        {&piston_, Vec3{0.0f, y, 0.0f}},
        {&wristPin_, Vec3{0.0f, y - kWristPinRestY, 0.0f}},
        {&staticAssembly_, Vec3{0.0f, 0.0f, 0.0f}},
        {&drivingGear_, Vec3{0.0f, 0.0f, 0.0f}},
        {&camTrain_, Vec3{0.0f, 0.0f, 0.0f}},
    };
    (void)phi;

    bool any = false;
    Vec3 mn{0.0f, 0.0f, 0.0f}, mx{0.0f, 0.0f, 0.0f};
    for (const auto& p : parts) {
        if (!p.model->HasBounds()) continue;
        const Vec3& a = p.model->BoundsMin();
        const Vec3& b = p.model->BoundsMax();
        const Vec3 lo{a.x + p.offset.x, a.y + p.offset.y, a.z + p.offset.z};
        const Vec3 hi{b.x + p.offset.x, b.y + p.offset.y, b.z + p.offset.z};
        if (!any) {
            mn = lo;
            mx = hi;
            any = true;
        } else {
            mn.x = std::min(mn.x, lo.x);
            mn.y = std::min(mn.y, lo.y);
            mn.z = std::min(mn.z, lo.z);
            mx.x = std::max(mx.x, hi.x);
            mx.y = std::max(mx.y, hi.y);
            mx.z = std::max(mx.z, hi.z);
        }
    }
    if (any && outMin && outMax) {
        *outMin = mn;
        *outMax = mx;
    }
    return any;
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

bool EngineCore::LoadStaticAssembly(const void* data, size_t size) {
    return staticAssembly_.Load(data, size);
}

bool EngineCore::LoadWristPin(const void* data, size_t size) {
    return wristPin_.Load(data, size);
}

bool EngineCore::LoadDrivingGear(const void* data, size_t size) {
    return drivingGear_.Load(data, size);
}

bool EngineCore::LoadCamTrain(const void* data, size_t size) {
    return camTrain_.Load(data, size);
}

}  // namespace engine
