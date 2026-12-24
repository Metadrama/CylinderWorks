#pragma once
#include <array>

namespace engine {

// Numeric values are part of the Flutter controls protocol.
enum class RunState { Stopped, Cranking, Running, Catching, Coasting, Failed };
struct StartTelemetry {
    double busVolts = 12.5, currentAmps = 0, pressureBar = 1.01325;
    double meanRpm = 0, peakBar = 0;
    int fault = 0, fires = 0, misses = 0, reason = 0;
    double temperatureK = 293.15, volumeCc = 0, intakeMm = 0, exhaustMm = 0;
    double spark = 0, burn = 0; // normalized discharge and heat-release envelopes
    double intakeFlow = 0, exhaustFlow = 0; // kg/s, positive into the cylinder
    std::array<double, 145> pressureTrace{}; // last complete cycle, bar abs at 0:5:720°
    bool traceReady = false;
};

// Single-cylinder four-stroke. SI internally; no renderer or wall clock dependency.
class ColdStart {
public:
    static constexpr double kRadius = 0.04, kRod = 0.1204;
    static constexpr double kMaxRpm = 3000;
    static double Volume(double radians);
    static double LiftMm(double phaseRadians, bool intake);
    static double StarterCurrent(double omega, bool weak);
    static double BurnFraction(double fraction);

    ColdStart();
    void SetRpm(double rpm);
    void SetFault(int fault);
    void ResetCold();
    void Advance(double seconds);
    double Angle() const { return angle_; } // 0..4 pi
    double Omega() const { return omega_; }
    double ActualRpm() const;
    double Target() const { return target_; }
    RunState State() const { return state_; }
    StartTelemetry Telemetry() const;

    double inertia = 0.0232;
    double dryFriction = 2.2;
    double viscousFriction = 0.002;

private:
    void Step(double dt);
    void Exchange(double dt, double phase, double volume);
    void Spark();
    void EndCycle();
    void Fail(int reason);

    StartTelemetry data_{};
    std::array<double, 145> trace_{}; // in progress; publish only at EndCycle
    int nextSample_ = 1;
    RunState state_ = RunState::Stopped;
    double target_ = 0, angle_ = 0, omega_ = 0, remainder_ = 0;
    double crankTime_ = 0, cycleTime_ = 0, cycleWork_ = 0, peak_ = 0;
    double mass_, air_, energy_, manifold_; // cylinder kg, fresh kg, sensible J, plenum kg
    double fuel_ = 0, film_ = 0; // fuel vapour and retained liquid, kg
    double portFuel_ = 0, portResidual_ = 0; // plenum inventories, kg
    double burnTime_ = 0, duration_ = 0, dose_ = 0;
    double throttle_ = 2, trim_ = 0; // effective mm²
    bool fired_ = false, assisted_ = false, limiting_ = false, partial_ = false;
    int sustained_ = 0;
};

} // namespace engine
