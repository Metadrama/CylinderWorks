#pragma once

#include "engine/core/gltf_model.h"
#include "engine/core/math_types.h"

namespace engine {

class EngineCore {
public:
    EngineCore();
    ~EngineCore();

    void Update(float deltaTime);
    void Render(const Mat4& viewProj, const Vec3& cameraPos);

    bool LoadCrankshaft(const void* data, size_t size);
    bool LoadPiston(const void* data, size_t size);
    bool LoadConnectingRod(const void* data, size_t size);
    // Remaining assembly, baked into the same world frame (scripts/bake_assembly.py).
    bool LoadStaticAssembly(const void* data, size_t size);
    bool LoadWristPin(const void* data, size_t size);
    bool LoadDrivingGear(const void* data, size_t size);
    bool LoadCamTrain(const void* data, size_t size);

    // --- Interactive controls (evaluation harness) -------------------------
    // rpm: throttle setpoint (governor target), clamped to [0, kMaxRpm].
    // The crank spools toward it with real rotational inertia; 0 cuts the
    // drive torque and the engine coasts down under friction.
    void SetRpm(float rpm);
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);  // 0 crank, 1 rod, 2 piston
    void SetAngleDegrees(float degrees);

    // --- Rotational dynamics ------------------------------------------------
    // I * dw/dt = T_drive - (T_coulomb + b * w), with T_drive a torque-limited
    // proportional governor on (target - w). Defaults model a ~225 cc single
    // with a 3.5 kg / 110 mm flywheel.
    void SetInertia(float kgMetresSquared);
    void SetFriction(float coulombTorque, float viscousCoeff);
    void SetMaxTorque(float newtonMetres);

    float Inertia() const { return inertia_; }
    float MaxTorque() const { return maxTorque_; }
    float CoulombFriction() const { return coulombFriction_; }
    float ViscousFriction() const { return viscousFriction_; }
    // Instantaneous crank speed (rad/s) and rpm - what the shaft is actually
    // doing, as opposed to Rpm() which is the governor setpoint.
    float Omega() const { return omega_; }
    float ActualRpm() const { return omega_ * 9.549296586f; }  // 60 / 2pi

    // Where the whole assembly sits on the ground plane (X/Z offset, world units).
    void SetPlaneOffset(float x, float z);
    float PlaneOffsetX() const { return offsetX_; }
    float PlaneOffsetZ() const { return offsetZ_; }

    float Rpm() const { return rpm_; }
    bool Paused() const { return paused_; }

    // Cold start: the engine begins Stopped with zero shaft speed. Once a
    // non-zero setpoint is asked for it Cranks on the starter motor until it
    // fires, then Runs under the governor. Dropping the setpoint to zero cuts
    // fuel and it coasts down under friction back to Stopped.
    enum class RunState { Stopped, Cranking, Running };
    RunState State() const { return state_; }
    const char* StateName() const;
    bool PartVisible(int part) const;
    float AngleDegrees() const;
    float CrankRadius() const { return crankRadius_; }
    float RodLength() const { return rodLength_; }

    // Union of the rest-pose bounds of every loaded part, in the assembly's
    // own frame (no plane offset). Returns false when nothing is loaded.
    bool RestBounds(Vec3* outMin, Vec3* outMax) const;

    static constexpr float kMaxRpm = 3000.0f;

private:
    GltfModel crankshaft_;
    GltfModel piston_;
    GltfModel connectingRod_;
    GltfModel staticAssembly_;
    GltfModel wristPin_;
    GltfModel drivingGear_;
    GltfModel camTrain_;

    float angle_{0.0f};
    float rpm_{0.0f};       // governor setpoint, not the shaft speed
    float omega_{0.0f};     // shaft speed in rad/s; starts dead
    float inertia_{0.0232f}; // kg m^2: 3.5 kg / 110 mm flywheel + crank
    float coulombFriction_{2.2f};  // N m, roughly constant at low speed
    float viscousFriction_{0.002f}; // N m per rad/s
    float maxTorque_{12.0f};  // N m the governor may command
    RunState state_{RunState::Stopped};
    // Starter motor: stall torque at zero speed, falling linearly to zero at
    // free speed. A real starter on a 225 cc single is ~0.5 kW and turns it
    // over at a couple of hundred rpm, not at the rev limit.
    static constexpr float kStarterStallTorque = 6.0f;  // N m
    static constexpr float kStarterFreeOmega = 40.0f;   // rad/s (~380 rpm)
    static constexpr float kCrankSeconds = 0.8f;
    float crankTime_{0.0f};
    // PI governor gains. Kp gives a fast response, Ki removes the droop.
    static constexpr float kGovernorKp = 2.0f;    // N m per rad/s
    static constexpr float kGovernorKi = 4.0f;    // N m per rad/s per second
    float governorIntegral_{0.0f};
    bool paused_{false};
    bool partVisible_[3]{true, true, true};

    float offsetX_{0.0f};
    float offsetZ_{0.0f};

    // Measured off the real CAD assembly (Assem1.glb, GrabCAD "Single-Cylinder
    // Engine With Turbine"), then baked into the canonical GLBs at x10 scale.
    //   crank radius r  = 39.78 mm -> 0.398 world units
    //   rod length  L   = 120.69 mm -> 1.207 world units
    //   bore 60 mm, stroke 79.6 mm -> ~225 cc displacement
    static constexpr float kCrankRadius = 0.3978f;
    static constexpr float kRodLength = 1.2069f;
    // Assembly-pose constants (see scripts/bake_assembly.py measurements):
    //   wrist pin Y in the baked rest pose (the assembly was captured at ~9.5 deg)
    //   cam/propeller shaft axis in the ground plane
    static constexpr float kWristPinRestY = 1.59f;
    static constexpr float kCamAxisX = 0.65f;
    static constexpr float kCamAxisY = 0.72f;

    const float crankRadius_{kCrankRadius};
    const float rodLength_{kRodLength};
};

}  // namespace engine
