#pragma once
#include "audio_source.h"
#include "engine_config.h"
#include "engine_spec.h"
#include "exhaust_pipe.h"
#include <array>
#include <cstdint>
#include <vector>

namespace engine {

struct EngineTune {
    double carbMm = 28, pilotPct = 100, mainPct = 100, advanceDeg = 0;
    double flywheelKg = 0, reedPct = 100, coolingPct = 100;
    EngineTune Clamped() const;
};

struct DynoPull {
    enum Stage { Idle, Preparing, Collecting, Complete, Interrupted };
    int status = Idle;
    double elapsed = 0, brakeNm = 0;
    int count = 0;
    // One row per sampled complete cycle: rpm, Nm, kW, bar, g/h, %, K.
    static constexpr int maxRows = 128;
    std::vector<double> samples; // reserve only at pull start, never on an integration tick
    bool Active() const { return status == Preparing || status == Collecting; }
};

// Numeric values are part of the Flutter controls protocol.
enum class RunState { Stopped, Cranking, Running, Catching, Coasting, Failed };
struct StartTelemetry {
    double busVolts = 12.5, currentAmps = 0, pressureBar = 1.01325;
    double meanRpm = 0, peakBar = 0;
    double throttleDemand = 0, throttleOpening = 0; // normalized rider travel, excluding idle
    int fault = 0, fires = 0, misses = 0, reason = 0;
    int engineId = 0, cycleDeg = 720;
    double temperatureK = 293.15, volumeCc = 0, intakeMm = 0, exhaustMm = 0;
    double spark = 0, burn = 0; // normalized discharge and heat-release envelopes
    double burnProgress = 0; // fraction of this dose released; does not recede during fade
    double intakeFlow = 0, exhaustFlow = 0; // kg/s, positive into the cylinder
    double boreMm = 60.0, strokeMm = 80.0, rodMm = 120.4;
    double compression = 8.5, trappedCompression = 8.5;
    double minIdle = 900.0, maxIdle = 3000.0;
    // Two-stroke crankcase and port measurements.
    double caseBar = 1.01325, caseCc = 0, reedMm = 0, reedFlow = 0;
    double transferFlow = 0, transferAreaMm2 = 0, exhaustAreaMm2 = 0;
    std::array<double, 145> pressureTrace{}; // last complete cycle, bar abs at 0:5:cycle°
    bool traceReady = false;
    bool mechanicalIdle = false;
    double idleScrew = .5;
    // Applied two-stroke timing and reed travel (zero for the four-stroke).
    double exhaustTiming = 0, transferTiming = 0, reedLiftMax = 0;
    bool configCustom = false;
    // Thermal and wear state; persists across cold resets until a rebuild.
    double headTempK = 293.15;
    double wear = 0, fouling = 0, knockDamage = 0, overRevDamage = 0, heatDamage = 0;
    int knocks = 0;
    double brakeNm = 0, torqueNm = 0, powerKw = 0, bmepBar = 0, fuelGph = 0;
    double vePct = 0, egtK = 293.15, lambda = 1, brakeKw = 0;
    bool dynoReady = false;
    // Rev ceiling, coupled exhaust pipe and scavenging metrics (two-stroke).
    double maxMeanPistonSpeed = 21.0, revLimitRpm = 4200.0;
    double pipeLengthMm = 0, pipePeakRpm = 0, pipeBar = 1.01325;
    double returnPulseBar = 0, deliveryRatio = 0, trappingPct = 0;
    // Inline configuration and the cylinder used for local readouts/traces.
    int cylinders = 1, focusCylinder = 0;
};

struct HealthState {
    double wear = 0, fouling = 0, knockDamage = 0, overRevDamage = 0, heatDamage = 0;
    int knocks = 0;
    // Older builds saved just wear. Seed both surfaces from it during migration.
    double ringWear = wear, boreWear = wear, sealWear = 0, gasketDamage = 0;
    int seizureCause = 0;
    double ringNominalBoreMm = 0, coldEndGapMm = 0.28;

    std::string ToJson() const;
    static HealthState FromJson(const std::string& json);
};

// Compact per-cylinder state for rendering without copying full traces.
struct CylinderDisplay {
    double angleDeg = 0;
    double pressureBar = 1.01325, caseBar = 1.01325, temperatureK = 293.15;
    double volumeCc = 0, caseCc = 0;
    double reedMm = 0, reedFlow = 0, transferFlow = 0, exhaustFlow = 0;
    double spark = 0, burn = 0, burnProgress = 0;
};

// One cylinder of the inline two-stroke: gas and sealed crankcase inventories,
// combustion, health and traces. All modules share the shaft solver.
struct Cylinder2T {
    double angle = 0;
    double mass = 0, air = 0, fuel = 0, energy = 0; // cylinder kg, fresh kg, fuel kg, sensible J
    double caseMass = 0, caseAir = 0, caseFuel = 0, caseEnergy = 0;
    double caseEndIn = 1.01325, caseEndOut = 1.01325;
    double burnTime = 0, duration = 0, dose = 0, lambda = 0.95, charge = 0.8;
    bool knockArmed = false;
    int doseEvent = 0, firedEvent = -1;
    double reedLift = 0, inletRatio = 1;
    bool clearingFlood = false;
    bool partial = false;
    int nextSample = 1;
    double peak = 0, lastPeak = 0;
    std::array<double, 145> trace{};
    StartTelemetry data{};
    double headTempK = 293.15, pistonTempK = 293.15, fouling = 0;
    double ringNominalBoreMm = 0, coldEndGapMm = 0.28;
    double ringWear = 0, boreWear = 0;
    // Preserve the calibrated aggregate (including the old 25% residual
    // after a ring job) without erasing either surface's service history.
    double Wear() const { return ringWear + .25 * (boreWear - ringWear); }
    TopEndSpec Fitted(TopEndSpec top) const {
        top.ringNominalBoreMm = ringNominalBoreMm;
        top.coldEndGapMm = coldEndGapMm;
        return top;
    }
    double BoreGrowthMm() const { return .08 * boreWear; }
    bool StandardFit(double bore) const {
        return ringNominalBoreMm == bore && coldEndGapMm == TopEndSpec{}.coldEndGapMm;
    }
    double knockDamage = 0, overRevDamage = 0, heatDamage = 0;
    double sealWear = 0, gasketDamage = 0;
    double livePtwClearanceMm = 0.055, liveRingGapMm = 0.28, pinchDragNm = 0;
    int seizureCause = 0;
    int knocks = 0;
    uint32_t sparkRng = 0x9e3779b9u;
    // Coupled 1D expansion chamber and per-cycle scavenging bookkeeping.
    ExhaustPipe pipe;
    double cycleDelivered = 0, deliveryRatio = 0, trappingPct = 0;
    double pipePeakBar = 0, returnPulseBar = 0;
};

// Engine 0 is the existing OHV four-stroke (single cylinder). Engine 1 is the
// reed-induction, crankcase-scavenged two-stroke: 1-5 inline cylinders sharing
// one crankshaft and firing evenly every 360/N degrees. SI internally; no
// renderer or wall clock dependency.
class ColdStart {
public:
    static constexpr int kMaxCylinders = 5;
    static constexpr double kRadius = 0.04, kRod = 0.1204;
    static constexpr double kMaxRpm = 3000; // governor target only; see CutRpm for overspeed
    static double Volume(double radians);
    static double VolumeFor(int engineId, double radians);
    static double CaseVolume(double radians);
    static double PortAreas(int engineId, double radians, double* transferMm2,
                            double* exhaustMm2);
    static double LiftMm(double phaseRadians, bool intake);
    static double StarterCurrent(double omega, bool weak);
    static double BurnFraction(double fraction);

    explicit ColdStart(int engineId = 0, const EngineConfig& config = {});
    int EngineId() const { return engineId_; }
    const EngineConfig& Config() const { return config_; }
    const Geometry2T& Geometry() const { return geom_; }
    bool CustomConfig() const { return engineId_ == 1 && !geom_.IsStock(); }
    int CylinderCount() const { return engineId_ == 1 ? cylinderCount_ : 1; }
    int FocusCylinder() const { return focusCylinder_; }
    void SetFocusCylinder(int slot);
    // Local crank angle (0..2pi) of cylinder slot, in firing order C1..Cn.
    double LocalAngleFor(int slot) const;
    CylinderDisplay DisplayAt(int slot) const;
    const ExhaustPipe& PipeAt(int slot) const {
        return cyl_[std::clamp(slot, 0, kMaxCylinders - 1)].pipe;
    }
    HealthState HealthAt(int slot) const;
    void RestoreHealthAt(int slot, const HealthState& health);
    TopEndSpec FittedTopEnd(int slot) const;
    double ColdRingGapMm(int slot) const;
    double TotalDisplacementCc() const {
        return engineId_ == 1 ? geom_.displacementCc * cylinderCount_ : 0;
    }
    double VolumeAt(double radians) const {
        return engineId_ == 1 ? geom_.Volume(radians) : Volume(radians);
    }
    double CaseVolumeAt(double radians) const { return geom_.CaseVolume(radians); }
    void PortAreasAt(double radians, double* transferMm2, double* exhaustMm2) const {
        if (engineId_ == 1) geom_.PortAreas(radians, transferMm2, exhaustMm2);
        else {
            if (transferMm2) *transferMm2 = 0;
            if (exhaustMm2) *exhaustMm2 = 0;
        }
    }
    // Positive rpm requests start; its magnitude controls only the lab governor.
    void SetRpm(double rpm);
    // Fixed running air opening (0..1, nominal .5), separate from rider travel.
    void SetIdle(bool mechanical, double screw);
    void SetTune(const EngineTune& tune);
    void SetSpec(const EngineAssemblySpec& spec);
    const EngineAssemblySpec& Spec() const { return spec_; }
    // Granular per-part service: 0=Full rebuild, 1=Swap rings, 2=Hone bore,
    // 3=Replace piston, 4=Replace crank seals, 5=Replace gaskets,
    // 6=Clean/replace spark plug, 7=Age +10 h bench soak.
    void ServicePart(int action);
    // Native shop diagnostics: cranking compression test, closed-TDC leak-down,
    // and 2T crankcase pressure hold test.
    ShopDiagnostics RunDiagnostics() const;
    void SetBrake(double nm);
    // Brake capacity scales with swept volume above the 125 cc reference.
    double BrakeLimit() const {
        return engineId_ == 1 && TotalDisplacementCc() > 150.0
            ? 0.20 * TotalDisplacementCc() : 16.0;
    }
    void SetPull(bool active, double nm);
    const DynoPull& Pull() const { return pull_; }
    void SetThrottle(double demand);
    void CancelThrottle() { data_.throttleOpening = data_.throttleDemand = 0; }
    double CutRpm() const { return engineId_ ? geom_.cutRpm : 4200; }
    void SetFault(int fault);
    void SetHealth(double wear, double fouling, int knocks, double knockDamage,
                   double overRevDamage, double heatDamage);
    // Per-slot health for the inline two-stroke; legacy SetHealth sets all slots.
    void SetCylinderHealth(int slot, double wear, double fouling, int knocks,
                           double knockDamage, double overRevDamage, double heatDamage);
    void Rebuild();
    void ResetCold();
    // seconds is already simulation time; timeScale is playback metadata only.
    void Advance(double seconds, AudioSink* sink = nullptr, float timeScale = 1.f);
    // C1 / shaft reference angle: 0..4 pi (4T) or 0..2 pi (2T).
    double Angle() const { return engineId_ == 1 ? cyl_[0].angle : angle_; }
    // Signed during compression kickback; starting and running are forward only.
    double Omega() const { return omega_; }
    double ActualRpm() const;
    double Target() const { return target_; }
    RunState State() const { return state_; }
    StartTelemetry Telemetry() const;
    std::array<double, 73> CaseTrace() const;

    double inertia = 0.0232;
    double dryFriction = 2.2;
    double viscousFriction = 0.002;

private:
    struct AudioTick;
    void Step(double dt, AudioTick* audio);
    double Exchange(double dt, double phase, double volume);
    void Spark();
    void EndCycle();
    void Fail(int reason);
    void SetRunningInlet();
    void Step2T(double dt, AudioTick* audio);
    void Exchange2T(Cylinder2T& c, double dt, double phase);
    void Spark2T(Cylinder2T& c);
    void EndLocalCycle2T(Cylinder2T& c, bool shaftBoundary);
    void UpdateHealth(double dt, double wallHeat);
    void UpdateHealth2T(Cylinder2T& c, double dt, double wallHeat);
    void InitVolumes(Cylinder2T& c) const;
    void RefreshFit(Cylinder2T& c) const;
    double RingLeakArea(const Cylinder2T& c, double gapMm) const;
    bool motoring_ = false; // only set on an isolated air-only diagnostic shaft
    bool stockParts_ = true; // shared parts, independent of each slot's ring fit
    void CheckKnock(Cylinder2T& c);
    void CheckKnock();
    double Roll();
    double Roll(Cylinder2T& c);
    bool AnyDose2T() const;
    double MaxWear2T() const;
    double MeanLambda2T() const;

    double ShaftStep(double dt, double gasTorque, double current);
    double CoastStep(double dt, double gasTorque, double volume, double caseVolume, double& next);
    double CoastStep2T(double dt, double gasTorque, double& next);
    void MeasureCycle();
    void AdvancePull();
    void EndPull(bool complete);
    EngineTune tune_{};
    DynoPull pull_{};
    double nextRow_ = 0, savedScrew_ = .5;
    bool savedMechanical_ = true;
    struct Meter {
        double work = 0, air = 0, fuel = 0, exhaust = 0, exhaustKkg = 0;
        bool valid = false;
    } meter_;
    StartTelemetry data_{};
    // 4T: complete in-progress 0:5:720° trace. 2T: [0..72] cylinder and
    // [73..144] first 72 crankcase samples; caseEnd_ holds the 360° endpoint.
    std::array<double, 145> trace_{};
    int nextSample_ = 1;
    int engineId_ = 0;
    RunState state_ = RunState::Stopped;
    double target_ = 0, angle_ = 0, omega_ = 0, remainder_ = 0;
    double crankTime_ = 0, cycleTime_ = 0, cycleWork_ = 0, peak_ = 0;
    double mass_, air_, energy_, manifold_; // cylinder kg, fresh kg, sensible J, plenum kg
    double fuel_ = 0, film_ = 0; // fuel vapour and retained liquid, kg
    double portFuel_ = 0, portResidual_ = 0; // plenum inventories, kg
    double burnTime_ = 0, duration_ = 0, dose_ = 0;
    double bypassArea_ = 2, trim_ = 0; // effective mm²
    bool overrun_ = false; // 4T closed-throttle fuel cut while coasting down
    bool fired_ = false, assisted_ = false, limiting_ = false, partial_ = false;
    int sustained_ = 0;

    // Inline two-stroke cylinders and shared shaft-revolution bookkeeping.
    std::array<Cylinder2T, kMaxCylinders> cyl_{};
    int cylinderCount_ = 1, focusCylinder_ = 0;
    double revTime_ = 0, revWork_ = 0;
    double intervalTime_ = 0, intervalWork_ = 0, intervalRpm_ = 0;
    double govTime_ = 0;
    int govRevs_ = 0;
    double chokeTime_ = 0;
    bool intervalFired_ = false, intervalAssisted_ = false;

    // Configured geometry and persistent thermal/wear state.
    EngineConfig config_{};
    EngineAssemblySpec spec_{};
    Geometry2T geom_{};
    double headTempK_ = 293.15, wear_ = 0, fouling_ = 0;
    double knockDamage_ = 0, overRevDamage_ = 0, heatDamage_ = 0;
    double lambda_ = 0.95, charge_ = 0.8;
    int knocks_ = 0;
    uint32_t sparkRng_ = 0x9e3779b9u;
    bool knockArmed_ = false;
};

}  // namespace engine