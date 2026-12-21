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
    // Clamp the step so a hitch (or a resumed window) cannot blow the
    // integrator up: the governor is stiff and a 1 s dt would overshoot hard.
    if (deltaTime < 0.0f) deltaTime = 0.0f;
    if (deltaTime > 0.05f) deltaTime = 0.05f;

    // Shaft dynamics: I dw/dt = T_drive - T_friction.
    // Three phases, one integrator:
    //   Stopped  - shaft dead, nothing turning
    //   Cranking - starter motor drags it up to firing speed
    //   Running  - governor holds the setpoint; fuel cut at 0 coasts down
    const float targetOmega = (rpm_ / 60.0f) * 6.283185307f;
    float driveTorque = 0.0f;

    switch (state_) {
        case RunState::Stopped:
            if (rpm_ > 0.0f) {
                state_ = RunState::Cranking;
                crankTime_ = 0.0f;
            }
            break;

        case RunState::Cranking:
            // Starter motor: a real one has a torque-speed line, not a flat
            // torque - stall torque at zero speed falling to zero at free
            // speed. That gives a natural cranking speed (~240 rpm here)
            // instead of winding up to the rev limit.
            driveTorque = kStarterStallTorque * (1.0f - omega_ / kStarterFreeOmega);
            if (driveTorque < 0.0f) driveTorque = 0.0f;
            crankTime_ += deltaTime;
            // The engine lights off once the starter has spun it for the
            // compression cycles to build heat and the first charge catches.
            if (crankTime_ >= kCrankSeconds) {
                state_ = RunState::Running;
                governorIntegral_ = 0.0f;
            }
            break;

        case RunState::Running:
            if (rpm_ <= 0.0f) {
                driveTorque = 0.0f;  // fuel cut - coast down under friction
                governorIntegral_ = 0.0f;
            } else {
                // PI governor on speed error. The integral term is what
                // removes the droop: a pure P governor would hold 1188 rpm
                // for a 1200 rpm setpoint, because 2.45 N m of friction
                // needs 2.45 / Kp of standing error to be matched.
                const float error = targetOmega - omega_;
                governorIntegral_ += error * deltaTime;
                // Anti-windup: cap the integral's authority at the torque
                // limit so a long stall cannot charge it up to a huge value.
                const float maxIntegral = maxTorque_ / kGovernorKi;
                if (governorIntegral_ > maxIntegral) governorIntegral_ = maxIntegral;
                if (governorIntegral_ < -maxIntegral) governorIntegral_ = -maxIntegral;
                driveTorque = error * kGovernorKp + governorIntegral_ * kGovernorKi;
                if (driveTorque > maxTorque_) driveTorque = maxTorque_;
                if (driveTorque < -maxTorque_) driveTorque = -maxTorque_;
            }
            break;
    }

    // Friction opposes motion. The Coulomb part cannot push the shaft
    // backwards through zero; the viscous part is proportional to speed.
    float frictionTorque = viscousFriction_ * omega_;
    if (omega_ > 0.0f) {
        frictionTorque += coulombFriction_;
    } else if (omega_ < 0.0f) {
        frictionTorque -= coulombFriction_;
    }
    const float alpha = (driveTorque - frictionTorque) / inertia_;
    omega_ += alpha * deltaTime;

    // Coulomb friction alone must not reverse the shaft; and once it has
    // coasted down it is Stopped again, waiting for a fresh start.
    if (omega_ <= 0.0f) {
        omega_ = 0.0f;
        if (state_ == RunState::Running && rpm_ <= 0.0f) {
            state_ = RunState::Stopped;
        }
    }
    if (omega_ > (kMaxRpm / 60.0f) * 6.283185307f) {
        omega_ = (kMaxRpm / 60.0f) * 6.283185307f;
    }

    angle_ += omega_ * deltaTime;
    while (angle_ > 6.283185307f) {
        angle_ -= 6.283185307f;
    }
    while (angle_ < 0.0f) {
        angle_ += 6.283185307f;
    }
}

const char* EngineCore::StateName() const {
    switch (state_) {
        case RunState::Stopped: return "stopped";
        case RunState::Cranking: return "cranking";
        case RunState::Running: return "running";
    }
    return "stopped";
}

void EngineCore::SetRpm(float rpm) {
    if (rpm < 0.0f) rpm = 0.0f;
    if (rpm > kMaxRpm) rpm = kMaxRpm;
    rpm_ = rpm;
}

void EngineCore::SetInertia(float kgMetresSquared) {
    if (kgMetresSquared > 0.0001f) inertia_ = kgMetresSquared;
}

void EngineCore::SetFriction(float coulombTorque, float viscousCoeff) {
    if (coulombTorque >= 0.0f) coulombFriction_ = coulombTorque;
    if (viscousCoeff >= 0.0f) viscousFriction_ = viscousCoeff;
}

void EngineCore::SetMaxTorque(float newtonMetres) {
    if (newtonMetres >= 0.0f) maxTorque_ = newtonMetres;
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
