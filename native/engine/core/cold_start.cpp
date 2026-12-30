#include "cold_start.h"
#include "engine/core/geometry_2t.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace engine {
namespace {
constexpr double pi = 3.141592653589793;
constexpr double deg = pi / 180.0;
constexpr double cycle = 4 * pi;
constexpr double bore = 0.060;
constexpr double area = pi * bore * bore / 4;
constexpr double clearance = area * 2 * ColdStart::kRadius / 7.5; // 8.5:1
constexpr double p0 = 101325, t0 = 293.15, gasR = 287, gammaGas = 1.35;
constexpr double cv = gasR / (gammaGas - 1), cp = cv + gasR;
constexpr double plenumVolume = 150e-6, stoich = 14.7;
constexpr double tick = kAudioTickSeconds;
constexpr double heatPerKg = 0.85 * 43e6;

// Original 125-class reed two-stroke reference geometry (SI metres).
namespace rd = engine::reed;
constexpr double cycle2 = 2 * pi;

// Feed-forward area ratio fitted to steady 1–3 krpm inlet-flow sweeps with
// the coupled exhaust pipe and full-port exchange.
double IdleInlet(double rpm) {
    const double k = rpm / 1000;
    return -.00035 + .00425 * k + .00002 * k * k;
}

// Inlet area scales with displacement, but below the 125 cc reference fixed
// friction needs a disproportionately larger opening, while larger engines
// need less area per cc. The governor trims the remaining geometry-dependent
// difference for configured bores/strokes and port timings.
double IdleDisplacementScale(const Geometry2T& geometry) {
    const double ratio = rd::displacementCc / geometry.displacementCc;
    return ratio > 1.0 ? ratio : std::pow(ratio, 0.35);
}

// Relative flame travel time. Residuals absorb heat; either side of a
// slightly rich mixture the flame slows. Evaluate once per trapped charge.
double BurnScale(double freshFraction, double lambda) {
    const double offBest = lambda - .92;
    return 1 + .45 * (1 - freshFraction) + 1.5 * offBest * offBest;
}

double ValveArea(double phase, bool intake) {
    const double lift = ColdStart::LiftMm(phase, intake) * 0.001;
    return 0.65 * std::min(pi * 0.022 * lift, pi * 0.009 * 0.009);
}

double BusVolts(double current, bool weak) {
    return (weak ? 11.5 : 12.5) - current * (weak ? 0.056 : 0.016);
}

// Isentropic nozzle. Flow chokes below the critical downstream pressure ratio.
double Transfer(double high, double low, double temp, double effectiveArea, double dt) {
    const double q = std::max(0.5368512183915569, low / high);
    const double x = std::pow(q, 1 / gammaGas);
    return dt * effectiveArea * high * std::sqrt(2 * gammaGas / (gammaGas - 1) *
           std::max(0.0, x * (x - q)) / (gasR * temp));
}
} // namespace

ColdStart::ColdStart(int engineId, const EngineConfig& config)
    : engineId_(engineId == 1 ? 1 : 0) {
    if (engineId_ == 1) {
        config_ = config.Clamped();
        geom_ = MakeGeometry2T(config_);
        cylinderCount_ = std::clamp(config_.cylinders, 1, kMaxCylinders);
        // Lighter rotor and shorter throw than the 226 cc OHV; fewer sliding
        // losses without a cam or followers. Effective crank + flywheel kg m²,
        // Coulomb N m and oil drag N m s/rad (design estimates, not measured).
        // Larger bore/stroke carry proportionally more reciprocating mass; each
        // added cylinder adds its rotor, rings and main bearing losses.
        const double scale = (geom_.bore / rd::bore) * (geom_.stroke / rd::stroke);
        inertia = .0145 * scale * cylinderCount_;
        dryFriction = 1.55 * cylinderCount_;
        viscousFriction = .0015 * cylinderCount_;
        const double phaseStep = cycle2 / cylinderCount_;
        spec_.topEnd.ringNominalBoreMm = geom_.bore;
        for (int i = 0; i < cylinderCount_; ++i) {
            auto& c = cyl_[i];
            c.ringNominalBoreMm = geom_.bore;
            // Even firing every 360/N degrees, C1 first. Each chamber starts at
            // its actual local volume, not artificially at TDC.
            c.angle = i == 0 ? 0.0 : i * phaseStep;
            c.sparkRng = i == 0 ? 0x9e3779b9u
                                : (0x9e3779b9u ^ (0x9e3779b9u * static_cast<uint32_t>(i)));
            c.data.engineId = 1;
            c.data.cycleDeg = 360;
            InitVolumes(c);
        }
        data_.engineId = 1;
        data_.cycleDeg = 360;
        data_.cylinders = cylinderCount_;
        data_.pressureBar = data_.caseBar = p0 / 1e5;
        data_.temperatureK = t0;
        data_.volumeCc = geom_.Volume(0) * 1e6;
        data_.caseCc = geom_.CaseVolume(0) * 1e6;
        data_.maxMeanPistonSpeed = geom_.maxMeanPistonSpeed;
        data_.revLimitRpm = geom_.cutRpm;
        data_.pipeLengthMm = geom_.pipeLengthMm;
        data_.pipePeakRpm = geom_.pipePeakRpm;
        return;
    }
    mass_ = p0 * clearance / (gasR * t0);
    air_ = mass_;
    energy_ = mass_ * cv * t0;
    manifold_ = p0 * plenumVolume / (gasR * t0);
}

double ColdStart::Volume(double theta) {
    const double lateral = kRadius * std::sin(theta);
    return clearance + area * (kRadius * (1 - std::cos(theta)) + kRod -
                              std::sqrt(kRod * kRod - lateral * lateral));
}

double ColdStart::VolumeFor(int engineId, double theta) {
    if (engineId == 1) return StockGeometry2T().Volume(theta);
    return Volume(theta);
}

double ColdStart::CaseVolume(double theta) {
    return StockGeometry2T().CaseVolume(theta);
}

double ColdStart::PortAreas(int engineId, double radians, double* transferMm2,
                            double* exhaustMm2) {
    if (engineId != 1) {
        if (transferMm2) *transferMm2 = 0;
        if (exhaustMm2) *exhaustMm2 = 0;
        return 0;
    }
    StockGeometry2T().PortAreas(radians, transferMm2, exhaustMm2);
    double tr = transferMm2 ? *transferMm2 : 0, ex = exhaustMm2 ? *exhaustMm2 : 0;
    return tr + ex;
}

double ColdStart::LiftMm(double phaseRadians, bool intake) {
    if (phaseRadians < 0 || phaseRadians >= cycle) {
        phaseRadians = std::fmod(phaseRadians, cycle);
        if (phaseRadians < 0) phaseRadians += cycle;
    }
    const double open = (intake ? 710 : 505) * deg;
    if (phaseRadians < open) phaseRadians += cycle;
    const double u = (phaseRadians - open) / (225 * deg);
    if (u >= 1) return 0;
    const double lift = std::sin(pi * u);
    return 5 * lift * lift;
}

double ColdStart::StarterCurrent(double omega, bool weak) {
    // 20:1 reduction, 0.020 V s/rad motor. An overrunning clutch cannot brake the shaft.
    return std::max(0.0, ((weak ? 11.5 : 12.5) - 0.4 * omega) / (weak ? 0.108 : 0.068));
}

double ColdStart::BurnFraction(double fraction) {
    if (fraction <= 0) return 0;
    if (fraction >= 1) return 1;
    return std::expm1(-6.908 * fraction * fraction * fraction) / std::expm1(-6.908);
}

double ColdStart::ActualRpm() const { return omega_ * 30 / pi; }

void ColdStart::SetFocusCylinder(int slot) {
    if (engineId_ != 1) { focusCylinder_ = 0; return; }
    focusCylinder_ = std::clamp(slot, 0, cylinderCount_ - 1);
    data_.focusCylinder = focusCylinder_;
}

double ColdStart::LocalAngleFor(int slot) const {
    if (engineId_ != 1) return 0;
    const int i = std::clamp(slot, 0, cylinderCount_ - 1);
    return cyl_[i].angle;
}

CylinderDisplay ColdStart::DisplayAt(int slot) const {
    CylinderDisplay d;
    if (engineId_ != 1) return d;
    const auto& c = cyl_[std::clamp(slot, 0, cylinderCount_ - 1)];
    d.angleDeg = c.angle * 57.29577951;
    const double volume = geom_.Volume(c.angle);
    const double caseVolume = geom_.CaseVolume(c.angle);
    d.pressureBar = (gammaGas - 1) * c.energy / volume / 1e5;
    d.caseBar = (gammaGas - 1) * c.caseEnergy / caseVolume / 1e5;
    d.temperatureK = c.energy / (c.mass * cv);
    d.volumeCc = volume * 1e6;
    d.caseCc = caseVolume * 1e6;
    geom_.PortAreas(c.angle, nullptr, nullptr);
    double tr = 0, ex = 0;
    geom_.PortAreas(c.angle, &tr, &ex);
    d.reedMm = c.data.reedMm;
    d.reedFlow = c.data.reedFlow;
    d.transferFlow = tr > 0 ? c.data.transferFlow : 0;
    d.exhaustFlow = ex > 0 ? c.data.exhaustFlow : 0;
    if (d.reedMm <= 1e-9) d.reedFlow = 0;
    d.spark = c.data.spark;
    d.burn = c.data.burn;
    d.burnProgress = c.data.burnProgress;
    if (!d.burn || (omega_ == 0 && state_ != RunState::Coasting)) d.burnProgress = 0;
    if (state_ == RunState::Stopped || (state_ == RunState::Failed && omega_ == 0)) {
        d.reedMm = d.reedFlow = d.transferFlow = d.exhaustFlow = 0;
        d.spark = d.burn = d.burnProgress = 0;
    }
    return d;
}

std::string HealthState::ToJson() const {
    char buf[768];
    std::snprintf(buf, sizeof(buf),
        "{\"wear\":%.17g,\"fouling\":%.17g,\"knocks\":%d,\"knockDamage\":%.17g,"
        "\"overRevDamage\":%.17g,\"heatDamage\":%.17g,\"ringWear\":%.17g,\"boreWear\":%.17g,"
        "\"sealWear\":%.17g,\"gasketDamage\":%.17g,\"seizureCause\":%d,"
        "\"ringNominalBoreMm\":%.17g,\"coldEndGapMm\":%.17g}",
        wear, fouling, knocks, knockDamage, overRevDamage, heatDamage, ringWear, boreWear,
        sealWear, gasketDamage, seizureCause, ringNominalBoreMm, coldEndGapMm);
    return buf;
}

HealthState HealthState::FromJson(const std::string& json) {
    HealthState h;
    const auto fraction = [&](const char* key, double fallback = 0.0) {
        return std::clamp(FlatJsonNumber(json, key, fallback), 0.0, 1.0);
    };
    h.wear = fraction("wear");
    h.fouling = fraction("fouling");
    h.knocks = static_cast<int>(std::clamp(FlatJsonNumber(json, "knocks", 0), 0., 1e9));
    h.knockDamage = fraction("knockDamage");
    h.overRevDamage = fraction("overRevDamage");
    h.heatDamage = fraction("heatDamage");
    h.ringWear = fraction("ringWear", h.wear);
    h.boreWear = fraction("boreWear", h.wear);
    h.sealWear = fraction("sealWear");
    h.gasketDamage = fraction("gasketDamage");
    h.seizureCause = static_cast<int>(std::clamp(FlatJsonNumber(json, "seizureCause", 0), 0., 3.));
    h.ringNominalBoreMm = FlatJsonNumber(json, "ringNominalBoreMm", 0);
    h.coldEndGapMm = FlatJsonNumber(json, "coldEndGapMm", .28);
    return h;
}

HealthState ColdStart::HealthAt(int slot) const {
    HealthState h;
    if (engineId_ == 1) {
        const auto& c = cyl_[std::clamp(slot, 0, cylinderCount_ - 1)];
        h = {c.Wear(), c.fouling, c.knockDamage, c.overRevDamage, c.heatDamage, c.knocks,
             c.ringWear, c.boreWear, c.sealWear, c.gasketDamage, c.seizureCause,
             c.ringNominalBoreMm, c.coldEndGapMm};
    } else if (slot == 0) {
        h = {wear_, fouling_, knockDamage_, overRevDamage_, heatDamage_, knocks_};
    }
    return h;
}

TopEndSpec ColdStart::FittedTopEnd(int slot) const {
    if (engineId_ != 1) return spec_.topEnd;
    return cyl_[std::clamp(slot, 0, cylinderCount_ - 1)].Fitted(spec_.topEnd);
}

double ColdStart::ColdRingGapMm(int slot) const {
    if (engineId_ != 1) return .28;
    const auto& c = cyl_[std::clamp(slot, 0, cylinderCount_ - 1)];
    return c.Fitted(spec_.topEnd).EffectiveColdEndGapMm(geom_.bore + c.BoreGrowthMm());
}

void ColdStart::RefreshFit(Cylinder2T& c) const {
    const auto top = c.Fitted(spec_.topEnd);
    const double liner = top.BoreCte() * std::max(0., c.headTempK - t0);
    const double piston = std::max(0., c.pistonTempK - t0);
    c.livePtwClearanceMm = top.coldClearanceMm + c.BoreGrowthMm() +
        geom_.bore * (liner - top.PistonCte() * .55 * piston);
    c.liveRingGapMm = top.EffectiveColdEndGapMm(geom_.bore + c.BoreGrowthMm()) +
        pi * geom_.bore * (liner - top.RingCte() * .72 * piston);
}

double ColdStart::RingLeakArea(const Cylinder2T& c, double gapMm) const {
    // Same effective orifice (m²) in the gas solver and the closed-TDC test.
    const double scale = geom_.bore / rd::bore;
    const double seal = std::max(0., (c.Wear() - .05) / .95);
    // The stock wear map already includes normal thermal opening and bore
    // growth. Do not count either twice, or suppress a slot-specific misfit.
    const double extra = stockParts_ && c.StandardFit(geom_.bore) ? 0.
        : spec_.topEnd.EndGapBlowbyAreaMm2(gapMm) * 1e-6;
    return seal * 14e-6 * scale * scale + extra;
}

std::array<double, 73> ColdStart::CaseTrace() const {
    std::array<double, 73> out{};
    if (engineId_ != 1) return out;
    const auto& c = cyl_[std::clamp(focusCylinder_, 0, cylinderCount_ - 1)];
    if (!c.data.traceReady) return out;
    for (int i = 0; i < 72; ++i) out[i] = c.data.pressureTrace[73 + i];
    out[72] = c.caseEndOut;
    return out;
}

StartTelemetry ColdStart::Telemetry() const {
    auto out = data_;
    if (state_ != RunState::Running) out.dynoReady = false;
    if (!out.dynoReady) out.brakeKw = out.powerKw = out.torqueNm = out.bmepBar = 0;
    const bool weak = out.fault == 1;
    out.currentAmps = state_ == RunState::Cranking ? StarterCurrent(omega_, weak) : 0;
    out.busVolts = BusVolts(out.currentAmps, weak);
    out.headTempK = headTempK_;
    out.wear = wear_;
    out.fouling = fouling_;
    out.knockDamage = knockDamage_;
    out.overRevDamage = overRevDamage_;
    out.heatDamage = heatDamage_;
    out.knocks = knocks_;
    if (!out.burn || (omega_ == 0 && state_ != RunState::Coasting)) out.burnProgress = 0;
    if (engineId_ == 1) {
        const int focus = std::clamp(focusCylinder_, 0, cylinderCount_ - 1);
        const auto& c = cyl_[focus];
        out.engineId = 1;
        out.cycleDeg = 360;
        out.cylinders = cylinderCount_;
        out.focusCylinder = focus;
        out.boreMm = geom_.bore;
        out.strokeMm = geom_.stroke;
        out.rodMm = geom_.rod;
        out.compression = geom_.compression;
        out.trappedCompression = geom_.trappedCompression;
        out.minIdle = rd::minIdle;
        out.maxIdle = rd::maxIdle;
        out.exhaustTiming = geom_.exhaustTiming;
        out.transferTiming = geom_.transferTiming;
        out.reedLiftMax = geom_.reedLift;
        out.configCustom = !geom_.IsStock();
        out.maxMeanPistonSpeed = geom_.maxMeanPistonSpeed;
        out.revLimitRpm = geom_.cutRpm;
        out.pipeLengthMm = geom_.pipeLengthMm;
        out.pipePeakRpm = geom_.pipePeakRpm;
        out.pipeBar = c.pipe.InletPressure() / 1e5;
        out.returnPulseBar = c.returnPulseBar;
        out.deliveryRatio = c.deliveryRatio;
        out.trappingPct = c.trappingPct;
        out.headTempK = c.headTempK;
        out.wear = c.Wear();
        out.fouling = c.fouling;
        out.knockDamage = c.knockDamage;
        out.overRevDamage = c.overRevDamage;
        out.heatDamage = c.heatDamage;
        out.knocks = c.knocks;
        const double volume = geom_.Volume(c.angle);
        const double caseVolume = geom_.CaseVolume(c.angle);
        out.pressureBar = (gammaGas - 1) * c.energy / volume / 1e5;
        out.caseBar = (gammaGas - 1) * c.caseEnergy / caseVolume / 1e5;
        out.caseCc = caseVolume * 1e6;
        out.temperatureK = c.energy / (c.mass * cv);
        out.volumeCc = volume * 1e6;
        out.intakeMm = out.exhaustMm = 0;
        geom_.PortAreas(c.angle, &out.transferAreaMm2, &out.exhaustAreaMm2);
        out.reedMm = c.data.reedMm;
        // Do not show flow past a closed reed or port just because the last
        // integrator substep straddled a timing edge.
        if (out.reedMm <= 1e-9) out.reedFlow = 0;
        else out.reedFlow = c.data.reedFlow;
        if (out.transferAreaMm2 <= 0) out.transferFlow = 0;
        else out.transferFlow = c.data.transferFlow;
        if (out.exhaustAreaMm2 <= 0) out.exhaustFlow = 0;
        else out.exhaustFlow = c.data.exhaustFlow;
        out.intakeFlow = out.reedFlow;
        out.spark = c.data.spark;
        out.burn = c.data.burn;
        out.burnProgress = c.data.burnProgress;
        if (!out.burn || (omega_ == 0 && state_ != RunState::Coasting)) out.burnProgress = 0;
        out.pressureTrace = c.data.pressureTrace;
        out.traceReady = c.data.traceReady;
        if (state_ == RunState::Stopped || (state_ == RunState::Failed && omega_ == 0)) {
            out.reedMm = out.reedFlow = out.transferFlow = out.exhaustFlow = 0;
            out.intakeFlow = out.spark = out.burn = out.burnProgress = 0;
        }
        return out;
    }
    out.engineId = 0;
    out.cycleDeg = 720;
    out.cylinders = 1;
    out.focusCylinder = 0;
    out.revLimitRpm = 4200;
    const double volume = Volume(angle_);
    out.pressureBar = (gammaGas - 1) * energy_ / volume / 1e5;
    out.temperatureK = energy_ / (mass_ * cv);
    out.volumeCc = volume * 1e6;
    out.intakeMm = LiftMm(angle_, true);
    out.exhaustMm = LiftMm(angle_, false);
    // Exchange integrates at mid-step; do not show flow past valve closure.
    if (out.intakeMm == 0) out.intakeFlow = 0;
    if (out.exhaustMm == 0) out.exhaustFlow = 0;
    if (state_ == RunState::Stopped || (state_ == RunState::Failed && omega_ == 0)) {
        out.intakeFlow = out.exhaustFlow = out.spark = out.burn = 0;
    }
    return out;
}

EngineTune EngineTune::Clamped() const {
    const auto limit = [](double v, double lo, double hi, double fallback) {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
    };
    return {limit(carbMm, 22, 36, 28), limit(pilotPct, 75, 125, 100),
            limit(mainPct, 75, 125, 100), limit(advanceDeg, -6, 6, 0),
            limit(flywheelKg, 0, 2, 0), limit(reedPct, 60, 150, 100),
            limit(coolingPct, 50, 150, 100)};
}

void ColdStart::SetTune(const EngineTune& tune) {
    if (!engineId_ || state_ != RunState::Stopped) return;
    tune_ = tune.Clamped();
    inertia = .0145 * (geom_.bore / rd::bore) * (geom_.stroke / rd::stroke) * cylinderCount_
              + .5 * tune_.flywheelKg * .09 * .09;
    pull_ = {};
}

void ColdStart::SetBrake(double nm) {
    const double load = std::isfinite(nm) ? std::clamp(nm, 0., BrakeLimit()) : 0;
    if (data_.brakeNm != load) {
        data_.brakeNm = load;
        meter_.valid = data_.dynoReady = false; // reject a mixed-load cycle
    }
}

void ColdStart::SetPull(bool active, double nm) {
    if (!active) {
        if (pull_.Active()) EndPull(false);
        return;
    }
    if (!engineId_ || state_ != RunState::Stopped || !std::isfinite(nm)) return;
    ResetCold();
    savedMechanical_ = data_.mechanicalIdle;
    savedScrew_ = data_.idleScrew;
    SetIdle(true, .5);
    SetRpm(1200); // starter request; no governor
    pull_.brakeNm = std::clamp(nm, 0., BrakeLimit());
    pull_.samples.reserve(DynoPull::maxRows * 7);
    pull_.status = DynoPull::Preparing;
}

void ColdStart::EndPull(bool complete) {
    pull_.status = complete && pull_.count ? DynoPull::Complete : DynoPull::Interrupted;
    if (state_ != RunState::Failed) SetRpm(0); // cut ignition and coast, never clamp rpm
    SetBrake(0);
    SetIdle(savedMechanical_, savedScrew_);
}

void ColdStart::AdvancePull() {
    pull_.elapsed += tick;
    if (state_ == RunState::Failed || state_ == RunState::Stopped || state_ == RunState::Coasting) {
        EndPull(false);
    } else if (pull_.status == DynoPull::Preparing && pull_.elapsed >= 3 - 1e-9) {
        if (state_ != RunState::Running) return EndPull(false);
        SetBrake(pull_.brakeNm);
        SetThrottle(1);
        meter_.valid = data_.dynoReady = false;
        pull_.status = DynoPull::Collecting;
    } else if (pull_.status == DynoPull::Collecting &&
               (pull_.elapsed >= 8 - 1e-9 || ActualRpm() >= .95 * CutRpm())) {
        EndPull(true);
    }
}

double ColdStart::ShaftStep(double dt, double gasTorque, double current) {
    if (motoring_) return omega_; // external motor supplies/absorbs cylinder work
    double drag = dryFriction * (1 + .7 * (engineId_ ? MaxWear2T() : wear_));
    double visc = viscousFriction;
    if (engineId_ == 1) {
        double meanTemp = 0.0, pinch = 0.0;
        for (int i = 0; i < cylinderCount_; ++i) {
            meanTemp += cyl_[i].headTempK;
            pinch += cyl_[i].pinchDragNm;
        }
        meanTemp /= std::max(1, cylinderCount_);
        const double oilF = spec_.oil.FrictionMultiplier(meanTemp);
        const double ringF = spec_.topEnd.RingFrictionMultiplier();
        drag = drag * (0.55 + 0.45 * ringF) * oilF + pinch;
        visc *= oilF;
    }
    // Lab starter is sized to swept volume like a production unit: a 573 cc
    // single needs more cranking torque than the 125 cc reference. Current
    // remains the 20:1 electrical model above.
    const double starterScale = engineId_ == 1
        ? std::max(1.0, geom_.displacementCc / rd::displacementCc) : 1.0;
    const double torque = gasTorque + .34 * current * starterScale - visc * omega_;
    const double speed = std::max(0., omega_ + (torque - drag - data_.brakeNm) * dt / inertia);
    // Integrate engine output at the shaft, excluding starter and external load.
    meter_.work += (gasTorque - visc * omega_ - drag) * (omega_ + speed) * .5 * dt;
    return speed;
}

// Unpowered shaft only. Keep the calibrated forward solver unchanged. A one-way
// starter clutch freewheels forward but back-drives the unpowered motor on a
// kickback. Estimated brush drag and speed losses reflected through 20:1 (no
// battery current). This dissipates real compression work, never commands a bounce.
double ColdStart::CoastStep(double dt, double gasTorque, double volume, double caseVolume,
                            double& next) {
    // Even with bench drag dialled out, shaft seals retain a small contact
    // torque (~10 N at 15 mm radius). Included in nominal friction, not added.
    const double dry = std::max(.15, dryFriction * (1 + .7 * wear_));
    const double reverseDrag = 20 * .10;
    const double breakaway = 1.25 * dry + data_.brakeNm + (gasTorque < 0 ? reverseDrag : 0);
    if (omega_ == 0 && std::abs(gasTorque) <= breakaway) {
        next = angle_;
        if (dose_ == 0) state_ = RunState::Stopped;
        return 0;
    }
    const double direction = std::copysign(1., omega_ != 0 ? omega_ : gasTorque);
    const double friction = dry + data_.brakeNm + (direction < 0 ? reverseDrag : 0);
    const double viscous = viscousFriction + (direction < 0 ? 20 * 20 * .0006 : 0);
    double speed = omega_;
    // Correct the predictor with the same discrete p dV used in both energy
    // balances. The case sweeps exactly -dV; the 4T underside sees atmosphere.
    for (int i = 0; i < 3; ++i) {
        const double acceleration = (gasTorque - direction * friction - viscous * omega_) /
                                    (inertia + .5 * dt * viscous);
        speed = omega_ + acceleration * dt;
        double travelTime = dt;
        if (direction * speed < 0) {
            // Integrate only to the turning point. Static friction is tested
            // against the updated gas pressure on the next solver substep.
            travelTime = -omega_ / acceleration;
            speed = 0;
        }
        next = angle_ + .5 * (omega_ + speed) * travelTime;
        if (i == 2 || std::abs(next - angle_) < 1e-9) break;
        const double dv = VolumeAt(next) - volume;
        const double pc = (gammaGas - 1) * energy_ / (volume + .5 * gammaGas * dv);
        const double back = p0;
        gasTorque = (pc - back) * dv / (next - angle_);
    }
    if (next < angle_) {
        // A retraced interval is not a completed forward cycle.
        partial_ = true;
        nextSample_ = 144;
    }
    return speed;
}

// Unpowered shaft for the inline two-stroke. Same calibrated solver as the
// single; the predictor is corrected with the summed pressure torque of every
// chamber at the candidate next angle.
double ColdStart::CoastStep2T(double dt, double gasTorque, double& next) {
    const double dry = std::max(.15, dryFriction * (1 + .7 * MaxWear2T()));
    const double reverseDrag = 20 * .10;
    const double breakaway = 1.25 * dry + data_.brakeNm + (gasTorque < 0 ? reverseDrag : 0);
    if (omega_ == 0 && std::abs(gasTorque) <= breakaway) {
        next = cyl_[0].angle;
        if (!AnyDose2T()) state_ = RunState::Stopped;
        return 0;
    }
    const double direction = std::copysign(1., omega_ != 0 ? omega_ : gasTorque);
    const double friction = dry + data_.brakeNm + (direction < 0 ? reverseDrag : 0);
    const double viscous = viscousFriction + (direction < 0 ? 20 * 20 * .0006 : 0);
    double speed = omega_;
    for (int i = 0; i < 3; ++i) {
        const double acceleration = (gasTorque - direction * friction - viscous * omega_) /
                                    (inertia + .5 * dt * viscous);
        speed = omega_ + acceleration * dt;
        double travelTime = dt;
        if (direction * speed < 0) {
            travelTime = -omega_ / acceleration;
            speed = 0;
        }
        const double delta = .5 * (omega_ + speed) * travelTime;
        next = cyl_[0].angle + delta;
        if (i == 2 || std::abs(next - cyl_[0].angle) < 1e-9) break;
        double sumTorque = 0;
        for (int j = 0; j < cylinderCount_; ++j) {
            const auto& c = cyl_[j];
            const double cnext = c.angle + delta;
            const double v = geom_.Volume(c.angle);
            const double k = geom_.CaseVolume(c.angle);
            const double dv = geom_.Volume(cnext) - v;
            const double pc = (gammaGas - 1) * c.energy / (v + .5 * gammaGas * dv);
            const double back = (gammaGas - 1) * c.caseEnergy / (k - .5 * gammaGas * dv);
            sumTorque += (pc - back) * dv / (cnext - c.angle);
        }
        gasTorque = sumTorque;
    }
    if (next < cyl_[0].angle) {
        for (int j = 0; j < cylinderCount_; ++j) {
            auto& c = cyl_[j];
            c.partial = true;
            c.nextSample = 0;
        }
        partial_ = true;
    }
    return speed;
}

void ColdStart::MeasureCycle() {
    const bool running = state_ == RunState::Running;
    data_.dynoReady = meter_.valid && running && !partial_ && cycleTime_ > 0;
    if (data_.dynoReady) {
        const double radians = engineId_ ? cycle2 : cycle;
        const double displacement = engineId_
            ? geom_.displacementCc * cylinderCount_ * 1e-6 : area * 2 * kRadius;
        data_.torqueNm = meter_.work / radians;
        data_.powerKw = meter_.work / cycleTime_ / 1000;
        data_.brakeKw = data_.brakeNm * radians / cycleTime_ / 1000;
        data_.bmepBar = meter_.work / (displacement * 1e5);
        data_.fuelGph = meter_.fuel * 3.6e6 / cycleTime_;
        data_.vePct = 100 * meter_.air * gasR * t0 / (p0 * displacement);
        data_.egtK = meter_.exhaust > 0 ? meter_.exhaustKkg / meter_.exhaust : t0;
        data_.lambda = engineId_ ? MeanLambda2T() : lambda_;
        if (pull_.status == DynoPull::Collecting && pull_.elapsed >= nextRow_ && pull_.count < DynoPull::maxRows) {
            const double row[] = {data_.meanRpm, data_.torqueNm, data_.powerKw, data_.bmepBar,
                                  data_.fuelGph, data_.vePct, data_.egtK};
            pull_.samples.insert(pull_.samples.end(), row, row + 7);
            ++pull_.count;
            nextRow_ = pull_.elapsed + .04 - 1e-9; // bounded storage for a 5 s pull
        }
    }
    meter_ = {};
    // Exclude cycles that began during the 80 ms slide transition from the sweep.
    meter_.valid = running && (pull_.status != DynoPull::Collecting || data_.throttleOpening == 1);
}

void ColdStart::ResetCold() {
    // Cold reset restores a cold, undamaged-running state while preserving
    // accumulated wear, fouling, detonation/over-rev/heat damage and the
    // selected bench fault, configuration and idle preset.
    ColdStart fresh(engineId_, config_);
    fresh.SetSpec(spec_); // initialize the installed volumes before priming a flooded case
    fresh.SetFault(data_.fault);
    fresh.SetIdle(data_.mechanicalIdle, data_.idleScrew);
    fresh.tune_ = tune_;
    fresh.inertia = inertia;
    fresh.dryFriction = dryFriction;
    fresh.viscousFriction = viscousFriction;
    fresh.SetFocusCylinder(focusCylinder_);
    if (engineId_ == 1) {
        for (int i = 0; i < cylinderCount_; ++i) {
            fresh.RestoreHealthAt(i, HealthAt(i));
            fresh.cyl_[i].lambda = cyl_[i].lambda;
            fresh.cyl_[i].charge = cyl_[i].charge;
        }
    } else {
        fresh.wear_ = wear_;
        fresh.fouling_ = fouling_;
        fresh.knocks_ = knocks_;
        fresh.knockDamage_ = knockDamage_;
        fresh.overRevDamage_ = overRevDamage_;
        fresh.heatDamage_ = heatDamage_;
        fresh.lambda_ = lambda_;
        fresh.charge_ = charge_;
    }
    *this = fresh;
}

void ColdStart::Rebuild() {
    // A rebuild renews rings, bore, plug and head: all health damage is cleared.
    // Remove the injected condition too, so a new plug or rings stay new.
    const auto tune = tune_;
    auto spec = spec_;
    const bool mechanical = data_.mechanicalIdle;
    const double screw = data_.idleScrew;
    *this = ColdStart(engineId_, config_);
    SetTune(tune);
    // Renewed rings are supplied to match the machined bore; a stale
    // mismatched fit (e.g. an old rebore's undersize rings) must not survive
    // a full rebuild. Targeted service keeps the per-slot fit instead.
    spec.topEnd.ringNominalBoreMm = 0;
    SetSpec(spec);
    SetIdle(mechanical, screw);
}

void ColdStart::InitVolumes(Cylinder2T& c) const {
    c.mass = c.air = p0 * geom_.Volume(c.angle) / (gasR * t0);
    c.energy = c.mass * cv * t0;
    c.caseMass = c.caseAir = p0 * geom_.CaseVolume(c.angle) / (gasR * t0);
    c.caseEnergy = c.caseMass * cv * t0;
    c.fuel = c.caseFuel = 0;
    c.caseEndIn = c.caseEndOut = p0 / 1e5;
    c.data.pressureBar = c.data.caseBar = p0 / 1e5;
    c.data.temperatureK = t0;
    c.data.caseCc = geom_.CaseVolume(c.angle) * 1e6;
    c.data.volumeCc = geom_.Volume(c.angle) * 1e6;
    geom_.PortAreas(c.angle, &c.data.transferAreaMm2, &c.data.exhaustAreaMm2);
    c.data.traceReady = false;
    c.pipe.Configure(geom_);
}

void ColdStart::SetSpec(const EngineAssemblySpec& spec) {
    auto next = spec.Clamped();
    if (engineId_ != 1) { spec_ = next; return; }
    if (next.topEnd.ringNominalBoreMm == 0) next.topEnd.ringNominalBoreMm = geom_.bore;
    const bool gasketChanged =
        std::abs(next.gaskets.BaseDeltaMm() - spec_.gaskets.BaseDeltaMm()) > 1e-6 ||
        std::abs(next.gaskets.HeadDeltaMm() - spec_.gaskets.HeadDeltaMm()) > 1e-6;
    const bool sizeChanged = next.topEnd.ringNominalBoreMm != spec_.topEnd.ringNominalBoreMm;
    const bool gapChanged = next.topEnd.coldEndGapMm != spec_.topEnd.coldEndGapMm;
    spec_ = next;
    // Recording a nominal size must not change friction, knock, or oil maps.
    next.topEnd.ringNominalBoreMm = 0;
    next.topEnd.coldEndGapMm = TopEndSpec{}.coldEndGapMm;
    stockParts_ = next.IsStockDefault();
    if (gasketChanged) {
        geom_ = MakeGeometry2T(config_, spec_.gaskets.BaseDeltaMm(), spec_.gaskets.HeadDeltaMm());
    }
    for (int i = 0; i < cylinderCount_; ++i) {
        auto& c = cyl_[i];
        // A shared spec edit must not silently undo a local service.
        if (sizeChanged) c.ringNominalBoreMm = spec_.topEnd.ringNominalBoreMm;
        if (gapChanged) c.coldEndGapMm = spec_.topEnd.coldEndGapMm;
        if (gasketChanged) InitVolumes(c);
        RefreshFit(c);
    }
}

void ColdStart::ServicePart(int action) {
    if (omega_ != 0 || (state_ != RunState::Stopped && state_ != RunState::Failed)) return;
    if (action == 0) {
        Rebuild();
        return;
    }
    if (engineId_ != 1) {
        if (action == 6) fouling_ = 0.0;
        else if (action == 1 || action == 2 || action == 3) wear_ = 0.0;
        return;
    }
    if (action == 1 || action == 2) {
        auto& c = cyl_[focusCylinder_];
        if (action == 1) {
            c.ringNominalBoreMm = geom_.bore;
            c.coldEndGapMm = TopEndSpec{}.coldEndGapMm;
            c.ringWear = 0;
            if (data_.fault == 7) data_.fault = 0;
            if (cylinderCount_ == 1) spec_.topEnd = c.Fitted(spec_.topEnd);
        } else {
            c.boreWear = 0;
        }
        RefreshFit(c);
        return;
    }
    for (int i = 0; i < cylinderCount_; ++i) {
        auto& c = cyl_[i];
        switch (action) {
            case 3: // Replace piston (clears piston scuff/seizure)
                c.heatDamage = 0.0;
                c.knockDamage = 0.0;
                c.pinchDragNm = 0.0;
                c.seizureCause = 0;
                if (state_ == RunState::Failed) state_ = RunState::Stopped;
                break;
            case 4: // Replace crank seals
                c.sealWear = 0.0;
                break;
            case 5: // Replace gaskets & re-torque evenly
                c.gasketDamage = 0.0;
                spec_.gaskets.headTorqueNm = 24.0;
                spec_.gaskets.headTorqueSpreadPct = 0.0;
                break;
            case 6: // Clean / replace spark plug
                c.fouling = 0.0;
                if (data_.fault == 6) data_.fault = 0;
                break;
            case 7: { // Age +10 h bench soak at moderate load/temp (accelerates lab study)
                constexpr double soakSec = 36000.0; // 10 hours
                const double soakTempK = 395.0;     // ~122 C hot running head
                const double sealTempK = t0 + 0.38 * (soakTempK - t0) + 18.0;
                c.sealWear = std::min(1.0, c.sealWear +
                    spec_.seals.DegradationPerSec(sealTempK, 6500.0, spec_.fuel.ethanolPct) * soakSec);
                const double wear = 2.2e-6 * spec_.oil.WearMultiplier(soakTempK) * soakSec;
                c.ringWear = std::min(1., c.ringWear + wear * spec_.topEnd.RingWearRateMultiplier());
                c.boreWear = std::min(1., c.boreWear + wear * spec_.topEnd.GallingWearMultiplier());
                c.fouling = std::min(1.0, c.fouling +
                    spec_.oil.FoulingRatePerSec(375.0) * 60.0);
                break;
            }
            default: break;
        }
    }
    SetSpec(spec_);
}

ShopDiagnostics ColdStart::RunDiagnostics() const {
    ShopDiagnostics out{};
    const int slot = engineId_ == 1 ? focusCylinder_ : 0;
    const auto health = HealthAt(slot);
    out.focusCylinder = slot;
    out.ringNominalBoreMm = health.ringNominalBoreMm;
    out.coldRingGapMm = ColdRingGapMm(slot);
    out.ringWear = health.ringWear;
    out.boreWear = health.boreWear;
    out.pistonTempK = engineId_ == 1 ? cyl_[slot].pistonTempK : headTempK_;
    out.livePtwClearanceMm = engineId_ == 1 ? cyl_[slot].livePtwClearanceMm : 0.055;
    out.liveRingGapMm = engineId_ == 1 ? cyl_[slot].liveRingGapMm : 0.28;
    out.sealWear = health.sealWear;
    out.gasketDamage = health.gasketDamage;
    out.seizureCause = health.seizureCause;

    // A seized neighbour also locks the shared shaft. Preserve inspection
    // values above, but do not present a partial test as a pressure reading.
    for (int i = 0; i < CylinderCount(); ++i) {
        const auto h = HealthAt(i);
        if (h.heatDamage >= 1 || h.knockDamage >= 1 || h.overRevDamage >= 1 ||
            h.seizureCause || ColdRingGapMm(i) <= 0) return out;
    }

    // 1. Analytical Leak-Down Test at closed TDC (2T: 0 deg, 4T: 360 deg).
    // Standard 1.0 mm master orifice (Cd=0.62 -> A_ref = 0.487 mm^2) at 6.89 bar gauge.
    const double pSupply = p0 + 6.89e5;
    const double aMaster = 0.487e-6; // m^2
    const double aRings = engineId_ == 1 ? RingLeakArea(cyl_[slot], out.coldRingGapMm)
        : std::max(0., (wear_ - .05) / .95) * 14e-6;
    const double aHead = engineId_ == 1
        ? spec_.gaskets.HeadLeakAreaMm2(health.gasketDamage) * 1e-6 : 0.0;
    const double aTotal = aRings + aHead;
    if (aTotal <= 1e-12) {
        out.leakDownPct = 1.5; // nominal healthy ring-gap baseline
        out.ringLeakPct = 1.5;
        out.headGasketLeakPct = 0.0;
    } else {
        double lo = p0, hi = pSupply;
        for (int k = 0; k < 24; ++k) {
            const double mid = 0.5 * (lo + hi);
            const double qIn = Transfer(pSupply, mid, t0, aMaster, 1.0);
            const double qOut = Transfer(mid, p0, t0, aTotal, 1.0);
            if (qIn > qOut) lo = mid; else hi = mid;
        }
        const double pEq = 0.5 * (lo + hi);
        const double pct = std::clamp((1.0 - (pEq - p0) / (pSupply - p0)) * 100.0, 1.5, 100.0);
        out.leakDownPct = pct;
        out.ringLeakPct = pct * (aRings / aTotal);
        out.headGasketLeakPct = pct * (aHead / aTotal);
    }

    // 2. 2T Crankcase Pressure Hold Test (0.50 bar -> 0.35 bar gauge).
    const double aCaseLeakMm2 = ElastomerSpec::AirLeakAreaMm2(health.sealWear);
    out.caseLeakAreaMm2 = aCaseLeakMm2;
    if (aCaseLeakMm2 <= 1e-6) {
        out.caseHoldSec = 60.0;
        out.casePass = true;
    } else {
        const double vCaseM3 = engineId_ == 1 ? geom_.CaseVolume(0.0) : 3e-4;
        const double tau = vCaseM3 / (aCaseLeakMm2 * 1e-6 * 170.0);
        out.caseHoldSec = std::clamp(tau * 0.357, 0.1, 60.0);
        out.casePass = out.caseHoldSec >= 10.0;
    }

    // 3. External motor, 20 C walls, wide-open inlet. Each 2T cylinder has
    // its own sealed case and pipe; with imposed speed the other slots cannot
    // contribute. Start the selected slot at local TDC with fresh air, never
    // copy a flooded case, hot pipe, manifold film, firing dose or fault.
    auto config = config_;
    config.cylinders = 1;
    ColdStart probe(engineId_, config);
    probe.SetSpec(spec_);
    probe.SetTune(tune_);
    probe.RestoreHealthAt(0, health);
    probe.motoring_ = true;
    probe.omega_ = out.motoringRpm * pi / 30;
    probe.data_.throttleOpening = probe.data_.throttleDemand = 1;
    probe.cyl_[0].inletRatio = 0; // full slide through configured carb, no cranking bypass
    // target_ remains zero: neither metering nor ignition can fire. Reuse
    // the solver's substep peaks, not wall-clock samples or the shaft peak.
    constexpr int settle = 3;
    const int stepsPerCycle = engineId_ == 1 ? 1440 : 2880;
    const double dt = .25 * deg / probe.omega_;
    auto& trace = engineId_ == 1 ? probe.cyl_[0].data : probe.data_;
    for (int i = 0; i <= settle; ++i) {
        trace.traceReady = false;
        for (int step = 0; step <= stepsPerCycle && !trace.traceReady; ++step)
            probe.Step(dt, nullptr);
        if (!trace.traceReady || probe.state_ == RunState::Failed ||
            !std::isfinite(trace.peakBar) || trace.peakBar <= 0 ||
            probe.data_.fires || probe.data_.misses || probe.meter_.fuel != 0) return out;
    }
    out.compressionBar = std::max(0., trace.peakBar - p0 / 1e5);
    out.compressionPsi = out.compressionBar * 14.5038;
    out.valid = true;
    return out;
}

void ColdStart::RestoreHealthAt(int slot, const HealthState& h) {
    if (slot < 0 || slot >= CylinderCount()) return;
    const auto unit = [](double v) {
        return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
    };
    if (engineId_ == 1) {
        auto& c = cyl_[slot];
        c.ringWear = unit(h.ringWear);
        c.boreWear = unit(h.boreWear);
        c.fouling = unit(h.fouling);
        c.knocks = std::max(0, h.knocks);
        c.knockDamage = unit(h.knockDamage);
        c.overRevDamage = unit(h.overRevDamage);
        c.heatDamage = unit(h.heatDamage);
        c.sealWear = unit(h.sealWear);
        c.gasketDamage = unit(h.gasketDamage);
        c.seizureCause = std::clamp(h.seizureCause, 0, 3);
        // A legacy slot with no fitted dimensions inherits the installed spec.
        if (std::isfinite(h.ringNominalBoreMm) && h.ringNominalBoreMm > 0) {
            auto top = spec_.topEnd;
            top.ringNominalBoreMm = h.ringNominalBoreMm;
            top.coldEndGapMm = h.coldEndGapMm;
            top = top.Clamped();
            c.ringNominalBoreMm = top.ringNominalBoreMm;
            c.coldEndGapMm = top.coldEndGapMm;
            if (cylinderCount_ == 1) spec_.topEnd = top;
        }
        RefreshFit(c);
        return;
    }
    wear_ = unit(h.wear);
    fouling_ = unit(h.fouling);
    knocks_ = std::max(0, h.knocks);
    knockDamage_ = unit(h.knockDamage);
    overRevDamage_ = unit(h.overRevDamage);
    heatDamage_ = unit(h.heatDamage);
}

void ColdStart::SetCylinderHealth(int slot, double wear, double fouling, int knocks,
                                  double knockDamage, double overRevDamage, double heatDamage) {
    auto h = HealthAt(slot);
    h.wear = h.ringWear = h.boreWear = wear;
    h.fouling = fouling;
    h.knocks = knocks;
    h.knockDamage = knockDamage;
    h.overRevDamage = overRevDamage;
    h.heatDamage = heatDamage;
    RestoreHealthAt(slot, h);
}

void ColdStart::SetHealth(double wear, double fouling, int knocks, double knockDamage,
                          double overRevDamage, double heatDamage) {
    if (engineId_ == 1) {
        for (int i = 0; i < cylinderCount_; ++i)
            SetCylinderHealth(i, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
        return;
    }
    SetCylinderHealth(0, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
}

void ColdStart::SetFault(int fault) {
    data_.fault = std::clamp(fault, 0, 7);
    if (data_.fault == 1 || data_.fault == 2) data_.spark = 0;
    if (data_.fault == 3 && engineId_ == 1) {
        // A flooded two-stroke already holds excess fuel in its crankcase, so
        // even the first transfer reaches the plug over-rich.
        for (int i = 0; i < cylinderCount_; ++i) {
            auto& c = cyl_[i];
            const double flooded = c.caseAir * 8.0 / stoich;
            if (c.caseFuel < flooded) {
                const double add = flooded - c.caseFuel;
                c.caseFuel += add;
                c.caseMass += add;
                c.caseEnergy += add * cp * t0;
            }
        }
    }
    if (data_.fault == 6) {
        if (engineId_ == 1) for (int i = 0; i < cylinderCount_; ++i)
            cyl_[i].fouling = std::max(cyl_[i].fouling, 0.88);
        else fouling_ = std::max(fouling_, 0.88);
    }
    if (data_.fault == 7) {
        if (engineId_ == 1) {
            // This fault models rings, not a scored bore. Keep the historical
            // .72 effective leakage without manufacturing liner wear.
            for (int i = 0; i < cylinderCount_; ++i) {
                auto& c = cyl_[i];
                c.ringWear = std::max(c.ringWear, (.72 - .25 * c.boreWear) / .75);
            }
        } else wear_ = std::max(wear_, 0.72);
    }
}

void ColdStart::SetThrottle(double demand) {
    data_.throttleDemand = state_ == RunState::Running && std::isfinite(demand)
        ? std::clamp(demand, 0.0, 1.0) : 0;
}

void ColdStart::SetIdle(bool mechanical, double screw) {
    data_.idleScrew = std::isfinite(screw) ? std::clamp(screw, 0., 1.) : .5;
    const bool changed = mechanical != data_.mechanicalIdle;
    data_.mechanicalIdle = mechanical;
    if (changed) {
        trim_ = govTime_ = 0;
        govRevs_ = 0;
        overrun_ = false;
    }
    if (state_ == RunState::Running && (changed || mechanical)) SetRunningInlet();
}

void ColdStart::SetRunningInlet() {
    // The rated opening is an air mass per cycle. Scale it with displacement
    // so configured bores/strokes reach the same idle speed at one setting.
    const double dispScale = IdleDisplacementScale(geom_);
    if (data_.mechanicalIdle) {
        // Seat leakage plus needle travel. The 4T bypass is in effective mm²;
        // the 2T inlet is relative to the reed at its travel stop.
        bypassArea_ = .2 + 4.4 * data_.idleScrew;
        if (engineId_ == 1) {
            // Use the calibrated coupled-pipe inlet map: the nominal 0.5 screw
            // setting idles near 1200 rpm and the range spans 0..2400 rpm.
            const double ratio = std::clamp(
                IdleInlet(0.8 * rd::maxIdle * data_.idleScrew) * dispScale, .001, 1.0);
            for (int i = 0; i < cylinderCount_; ++i) cyl_[i].inletRatio = ratio;
        }
    } else {
        bypassArea_ = .002 * target_;
        if (engineId_ == 1) {
            const double ratio = std::clamp(IdleInlet(target_) * dispScale, .001, 1.0);
            for (int i = 0; i < cylinderCount_; ++i) cyl_[i].inletRatio = ratio;
        }
    }
}

void ColdStart::SetRpm(double rpm) {
    target_ = std::clamp(rpm, 0.0, kMaxRpm);
    if (target_ == 0) {
        CancelThrottle();
        if (state_ != RunState::Coasting)
            state_ = omega_ != 0 || dose_ > 0 || AnyDose2T() ? RunState::Coasting : RunState::Stopped;
        data_.reason = 0;
        data_.spark = 0;
        limiting_ = false;
        return;
    }
    if (state_ == RunState::Running || state_ == RunState::Catching ||
        state_ == RunState::Cranking) return;
    // Engaging the starter arrests any remaining backward motion, not the pose.
    omega_ = std::max(0., omega_);
    state_ = RunState::Cranking;
    meter_ = {};
    data_.dynoReady = false;
    crankTime_ = trim_ = cycleTime_ = cycleWork_ = peak_ = 0;
    data_.fires = data_.misses = data_.reason = sustained_ = 0;
    data_.meanRpm = data_.peakBar = 0;
    bypassArea_ = 2;
    overrun_ = false;
    assisted_ = true;
    if (engineId_ == 1) chokeTime_ = 8.0; // cold-start enrichener while the pipe primes
    partial_ = angle_ != 0;
    data_.spark = data_.burn = data_.intakeFlow = data_.exhaustFlow = 0;
    data_.reedFlow = data_.transferFlow = data_.reedMm = 0;
    data_.traceReady = false;
    data_.pressureTrace.fill(0);
    if (engineId_ == 1) {
        revTime_ = revWork_ = intervalTime_ = intervalWork_ = intervalRpm_ = 0;
        intervalFired_ = false;
        intervalAssisted_ = true;
        // Only enter clear-flood mode with more fuel than normal priming can supply.
        for (int i = 0; i < cylinderCount_; ++i) {
            auto& c = cyl_[i];
            c.clearingFlood = c.caseFuel * stoich > 1.50 * c.caseAir;
            c.inletRatio = 1;
            c.reedLift = 0;
            c.data.spark = c.data.burn = c.data.intakeFlow = c.data.exhaustFlow = 0;
            c.data.reedFlow = c.data.transferFlow = c.data.reedMm = 0;
            c.data.traceReady = false;
            c.data.pressureTrace.fill(0);
            c.partial = c.angle != 0;
            c.nextSample = c.partial ? 0 : 1;
            if (!c.partial) {
                c.trace[0] = (gammaGas - 1) * c.energy / geom_.clearanceM3 / 1e5;
                c.trace[73] = (gammaGas - 1) * c.caseEnergy / geom_.CaseVolume(0) / 1e5;
            }
            c.caseEndIn = (gammaGas - 1) * c.caseEnergy / geom_.CaseVolume(c.angle) / 1e5;
        }
        trim_ = 0;
        govTime_ = 0;
        govRevs_ = 0;
        partial_ = cyl_[0].partial;
        data_.traceReady = false;
        data_.pressureTrace.fill(0);
        fired_ = limiting_ = false;
        return;
    }
    nextSample_ = partial_ ? 144 : 1;
    if (!partial_) trace_[0] = (gammaGas - 1) * energy_ / clearance / 1e5;
    fired_ = limiting_ = false;
}

void ColdStart::Fail(int reason) {
    data_.reason = reason;
    target_ = 0;
    CancelThrottle();
    state_ = RunState::Failed;
    // Seizure and mechanical damage lock the shaft immediately.
    if (reason == 11 || reason == 14 || reason == 15) {
        omega_ = 0;
        dose_ = 0;
        data_.spark = 0;
        data_.reedMm = 0;
        if (engineId_ == 1) {
            for (int i = 0; i < cylinderCount_; ++i) {
                auto& c = cyl_[i];
                c.dose = 0;
                c.reedLift = 0;
                c.data.spark = 0;
                c.data.reedMm = 0;
            }
        }
    }
}

double ColdStart::Exchange(double dt, double phase, double volume) {
    // Isothermal inlet plenum. Account for reverse flow as well as fresh-air admission.
    const double coeff = gasR * t0 / plenumVolume;
    double pm = manifold_ * coeff;
    const double travel = data_.throttleOpening;
    const double inlet = bypassArea_ + 110 * travel * travel; // effective butterfly + bypass, mm²
    const double change = std::min(std::abs(p0 - pm) / coeff,
        Transfer(std::max(p0, pm), std::min(p0, pm), t0, inlet * 1e-6, dt));
    if (p0 >= pm) {
        manifold_ += change;
        meter_.air += change;
    } else {
        portFuel_ *= 1 - change / manifold_;
        portResidual_ *= 1 - change / manifold_;
        manifold_ -= change;
    }
    const double evaporated = film_ * -std::expm1(-dt / 0.50);
    film_ -= evaporated;
    portFuel_ += evaporated;
    manifold_ += evaporated;

    const auto valveFlow = [&](bool inlet) {
        const double opening = ValveArea(phase, inlet);
        if (opening == 0) return 0.0;
        const double pc = (gammaGas - 1) * energy_ / volume;
        const double port = inlet ? manifold_ * coeff : p0;
        const double donorT = pc > port ? energy_ / (mass_ * cv) :
                              (inlet || motoring_ || state_ == RunState::Coasting ? t0 : 600.0);
        // Do not overshoot pressure equilibrium even when valve area is large at low rpm.
        const double slope = (gammaGas - 1) * cp * donorT / volume + (inlet ? coeff : 0);
        const double dm = std::min(std::abs(pc - port) / slope,
            Transfer(std::max(pc, port), std::min(pc, port), donorT, opening, dt));
        if (pc > port) {
            const double fraction = dm / mass_;
            if (inlet) {
                manifold_ += dm;
                portFuel_ += fraction * fuel_;
                portResidual_ += fraction * (mass_ - air_ - fuel_);
            } else {
                meter_.exhaust += dm;
                meter_.exhaustKkg += dm * donorT;
            }
            air_ *= 1 - fraction;
            fuel_ *= 1 - fraction;
            mass_ -= dm;
            energy_ -= dm * cp * donorT;
            return -dm / dt;
        }
        mass_ += dm;
        energy_ += dm * cp * donorT;
        if (!inlet) return dm / dt; // exhaust reversion carries only residuals
        const double fraction = dm / manifold_;
        const double fresh = fraction * (manifold_ - portResidual_ - portFuel_);
        air_ += fresh;
        fuel_ += fraction * portFuel_;
        portFuel_ *= 1 - fraction;
        portResidual_ *= 1 - fraction;
        manifold_ -= dm;
        // Flow-proportional port metering, limited by nozzle capacity. Liquid film
        // survives a missed cycle; an over-rich fault adds fuel, not a forced misfire.
        if (target_ > 0 && !limiting_ && !overrun_) {
            const double enrichment = data_.fault == 3 ? 2.8 :
                (state_ == RunState::Cranking ? 1.30 : 1.0);
            // Fault 4 starves the fuel jet: the engine draws air but goes lean.
            const double starvation = data_.fault == 4 ? 0.42 : 1.0;
            double requested = fresh * enrichment / stoich * starvation;
            double wetting = .30;
            if (state_ == RunState::Running && data_.fault != 3) {
                // Finer atomization once running. Meter against the vapour
                // already admitted from the port so repeated blips don't
                // stack fresh injection on top of evaporating wall film.
                wetting = .06;
                requested = std::max(0., (air_ / stoich - fuel_) / (1 - wetting)) * starvation;
            }
            const double injected = std::min(0.004 * dt, requested);
            meter_.fuel += injected;
            const double vapour = injected * (1 - wetting);
            film_ += injected * wetting;
            fuel_ += vapour;
            mass_ += vapour;
            energy_ += vapour * cp * t0;
        }
        return dm / dt;
    };
    data_.intakeFlow = valveFlow(true);
    data_.exhaustFlow = valveFlow(false);
    return p0 >= pm ? change / dt : 0;
}

void ColdStart::Exchange2T(Cylinder2T& c, double dt, double phase) {
    // In coast the exchange precedes the full p dV update; do not advance
    // the pressure volumes half a step as well. Port area still uses mid-phase.
    const bool coast = state_ == RunState::Coasting;
    const double vCyl = geom_.Volume(coast ? c.angle : phase);
    const double vCase = geom_.CaseVolume(coast ? c.angle : phase);
    double pCyl = (gammaGas - 1) * c.energy / vCyl;
    double pCase = (gammaGas - 1) * c.caseEnergy / vCase;
    double transferArea = 0, exhaustArea = 0;
    geom_.PortAreas(phase, &transferArea, &exhaustArea);
    c.data.transferAreaMm2 = transferArea;
    c.data.exhaustAreaMm2 = exhaustArea;

    // Two restrictions in series. Approximate each pressure loss as (flow/area)^2.
    // The reed opens in proportion to its own drop (6 kPa at the travel stop).
    // Solve u*(1+(u/r)^2) = total drop / 6 kPa for fractional lift u,
    // with inlet area r relative to full reed area; starting bypass is unrestricted.
    const double drop = (p0 - pCase) / (15 * tune_.reedPct);
    double u = std::clamp(drop, 0.0, 1.0);
    double effective = u;
    if (u > 0 && c.inletRatio < 1) {
        const double throat = tune_.carbMm / 28;
        const double r = c.inletRatio + 1.8 * data_.throttleOpening * data_.throttleOpening * throat * throat;
        if (drop < 1 + 1 / (r * r)) {
            double lo = 0, hi = u;
            for (int i = 0; i < 12; ++i) {
                u = (lo + hi) * 0.5;
                if (u * (r*r + u*u) < drop * r*r) lo = u;
                else hi = u;
            }
        }
        effective = u * r / std::sqrt(u*u + r*r);
    }
    c.reedLift = u * geom_.reedLift;
    double reedFlow = 0;
    if (c.reedLift > 1e-4) {
        const double opening = 2.6 * (geom_.reedLength + geom_.reedHeight) *
            geom_.reedLift * effective * 1e-6;
        const double slope = (gammaGas - 1) * cp * t0 / vCase;
        double dm = std::min((p0 - pCase) / slope,
                             Transfer(p0, pCase, t0, opening, dt));
        dm = std::min(dm, c.caseMass * 0.5);
        if (dm > 0) {
            // The carburettor meters mixture whenever the engine turns; a
            // closed throttle restricts the idle circuit rather than injecting
            // raw air into the pipe.
            const bool fuelled = target_ > 0;
            // Crank rich to prime a dry case, but admit just air while clearing
            // a flooded one. Retained fuel must leave via the transfer ports.
            double enrichment = 1.05;
            if (data_.fault == 3) enrichment = 6.0;
            else if (c.headTempK < 330.0 && chokeTime_ > 0 &&
                     data_.throttleOpening < .05 &&
                     (state_ != RunState::Cranking || data_.fires > 0)) {
                // Closed-throttle cold-start enrichener servo: trim from the
                // last measured cylinder mixture so a cold pipe cannot flood or
                // wash lean. Once the rider opens the slide the metering circuits
                // take over; do not let pipe-wave mixture swings drive the choke
                // into a rich/lean limit cycle.
                enrichment = std::clamp(1.05 + 4.0 * (c.lambda - 0.95), 0.0, 5.0);
            } else if (state_ == RunState::Cranking && c.headTempK < 330.0) {
                // Only a cold engine needs starter enrichment; a warm hot
                // restart uses normal metering so it cannot flood its residual
                // crankcase charge before the first fire.
                if (!c.clearingFlood) enrichment = 2.50;
                else if (c.caseFuel * stoich > 1.30 * c.caseAir) enrichment = 0;
            }
            // The cranking enrichener already multiplies fuel by 2.5; starve
            // the jet enough that even prime cannot hide the fault.
            const double starvation = data_.fault == 4 ? 0.25 : 1.0;
            // Blend the two metering circuits with slide travel; the starter
            // enrichener retains its own priming calibration.
            const double slide = data_.throttleOpening;
            const double main = slide * slide * (3 - 2 * slide);
            const double jet = state_ == RunState::Cranking ? 1 :
                (tune_.pilotPct + main * (tune_.mainPct - tune_.pilotPct)) / 100;
            const double fuelScale = stockParts_ ? 1.0
                : spec_.oil.FuelDisplacementFactor() * spec_.fuel.DensityRatio();
            const double dmFuel = fuelled
                ? dm * enrichment / stoich * starvation * jet * fuelScale : 0.0;
            meter_.air += dm;
            meter_.fuel += dmFuel;
            c.caseAir += dm;
            c.caseFuel += dmFuel;
            c.caseMass += dm + dmFuel;
            c.caseEnergy += (dm + dmFuel) * cp * t0;
            reedFlow = (dm + dmFuel) / dt;
        }
    }

    // Crankcase elastomer seal air leak (bidirectional pCase <-> ambient p0).
    const double sealLeakMm2 = ElastomerSpec::AirLeakAreaMm2(c.sealWear);
    if (sealLeakMm2 > 1e-6 && c.caseMass > 1e-12) {
        const double pCaseNow = (gammaGas - 1) * c.caseEnergy / vCase;
        const double area = sealLeakMm2 * 1e-6;
        if (p0 > pCaseNow) {
            const double slope = (gammaGas - 1) * cp * t0 / vCase;
            const double cap = (p0 - pCaseNow) / slope;
            const double dmExp = Transfer(p0, pCaseNow, t0, area, dt);
            const double dm = std::min(cap > 1e-18 ? cap * (1.0 - std::exp(-dmExp / cap)) : 0.0,
                                       c.caseMass * 0.5);
            if (dm > 0) {
                c.caseAir += dm;
                c.caseMass += dm;
                c.caseEnergy += dm * cp * t0;
                pCase = (gammaGas - 1) * c.caseEnergy / vCase;
            }
        } else if (pCaseNow > p0) {
            const double donorT = c.caseEnergy / (c.caseMass * cv);
            const double slope = (gammaGas - 1) * cp * donorT / vCase;
            const double cap = (pCaseNow - p0) / slope;
            const double dmExp = Transfer(pCaseNow, p0, donorT, area, dt);
            const double dm = std::min(cap > 1e-18 ? cap * (1.0 - std::exp(-dmExp / cap)) : 0.0,
                                       c.caseMass * 0.5);
            if (dm > 0) {
                const double fAir = std::clamp(c.caseAir / c.caseMass, 0.0, 1.0);
                const double fFuel = std::clamp(c.caseFuel / c.caseMass, 0.0, 1.0);
                c.caseMass -= dm;
                c.caseAir = std::max(0.0, c.caseAir - dm * fAir);
                c.caseFuel = std::max(0.0, c.caseFuel - dm * fFuel);
                c.caseEnergy -= dm * cp * donorT;
                pCase = (gammaGas - 1) * c.caseEnergy / vCase;
            }
        }
    }

    // Blow-by past worn or oversized-gap rings into crankcase.
    const double leakArea = RingLeakArea(c, c.liveRingGapMm);
    if (leakArea > 0 && c.mass > 1e-12) {
        const double pCylNow = (gammaGas - 1) * c.energy / vCyl;
        const double pCaseNow = (gammaGas - 1) * c.caseEnergy / vCase;
        if (pCylNow > pCaseNow) {
            const double donorT = c.energy / (c.mass * cv);
            const double slope = (gammaGas - 1) * cp * donorT * (1 / vCyl + 1 / vCase);
            const double dP = pCylNow - pCaseNow;
            const double cap = dP / slope;
            const double dmExplicit = Transfer(pCylNow, pCaseNow, donorT, leakArea, dt);
            const double dm = std::min(
                cap > 1e-18 ? cap * (1.0 - std::exp(-dmExplicit / cap)) : 0.0,
                c.mass * 0.5);
            if (dm > 0) {
                const double fAir = std::clamp(c.air / c.mass, 0.0, 1.0);
                const double fFuel = std::clamp(c.fuel / c.mass, 0.0, 1.0);
                c.mass -= dm;
                c.air = std::max(0.0, c.air - dm * fAir);
                c.fuel = std::max(0.0, c.fuel - dm * fFuel);
                c.energy -= dm * cp * donorT;
                c.caseMass += dm;
                c.caseAir += dm * fAir;
                c.caseFuel += dm * fFuel;
                c.caseEnergy += dm * cp * donorT;
                pCyl = (gammaGas - 1) * c.energy / vCyl;
                pCase = (gammaGas - 1) * c.caseEnergy / vCase;
            }
        }
    }

    // Head gasket leak (cylinder <-> ambient p0, distinct from crankcase blow-by).
    const double headLeakMm2 = spec_.gaskets.HeadLeakAreaMm2(c.gasketDamage);
    if (headLeakMm2 > 1e-6 && c.mass > 1e-12) {
        const double pCylNow = (gammaGas - 1) * c.energy / vCyl;
        if (pCylNow > p0) {
            const double donorT = c.energy / (c.mass * cv);
            const double slope = (gammaGas - 1) * cp * donorT / vCyl;
            const double cap = (pCylNow - p0) / slope;
            const double dmExp = Transfer(pCylNow, p0, donorT, headLeakMm2 * 1e-6, dt);
            const double dm = std::min(cap > 1e-18 ? cap * (1.0 - std::exp(-dmExp / cap)) : 0.0,
                                       c.mass * 0.5);
            if (dm > 0) {
                const double fAir = std::clamp(c.air / c.mass, 0.0, 1.0);
                const double fFuel = std::clamp(c.fuel / c.mass, 0.0, 1.0);
                c.mass -= dm;
                c.air = std::max(0.0, c.air - dm * fAir);
                c.fuel = std::max(0.0, c.fuel - dm * fFuel);
                c.energy -= dm * cp * donorT;
                pCyl = (gammaGas - 1) * c.energy / vCyl;
            }
        }
    }

    // Transfer windows: bidirectional, donor composition and enthalpy move intact.
    double transferFlow = 0;
    if (transferArea > 0 && c.caseMass > 1e-12 && c.mass > 1e-12) {
        if (coast) {
            pCyl = (gammaGas - 1) * c.energy / vCyl;
            pCase = (gammaGas - 1) * c.caseEnergy / vCase;
        }
        const double opening = 1.0 * transferArea * 1e-6;
        if (pCase > pCyl) {
            const double donorT = c.caseEnergy / (c.caseMass * cv);
            const double slope = (gammaGas - 1) * cp * donorT * (1 / vCyl + 1 / vCase);
            const double dm = std::min({Transfer(pCase, pCyl, donorT, opening, dt),
                                        (pCase - pCyl) / slope, c.caseMass * 0.5});
            if (dm > 0) {
                const double fAir = std::clamp(c.caseAir / c.caseMass, 0.0, 1.0);
                const double fFuel = std::clamp(c.caseFuel / c.caseMass, 0.0, 1.0);
                c.caseMass -= dm;
                c.caseAir = std::max(0.0, c.caseAir - dm * fAir);
                c.caseFuel = std::max(0.0, c.caseFuel - dm * fFuel);
                c.caseEnergy -= dm * cp * donorT;
                c.mass += dm;
                c.air += dm * fAir;
                c.fuel += dm * fFuel;
                c.energy += dm * cp * donorT;
                transferFlow = dm / dt;
            }
        } else if (pCyl > pCase) {
            const double donorT = c.energy / (c.mass * cv);
            const double slope = (gammaGas - 1) * cp * donorT * (1 / vCase + 1 / vCyl);
            const double dm = std::min({Transfer(pCyl, pCase, donorT, opening, dt),
                                        (pCyl - pCase) / slope, c.mass * 0.5});
            if (dm > 0) {
                const double fAir = std::clamp(c.air / c.mass, 0.0, 1.0);
                const double fFuel = std::clamp(c.fuel / c.mass, 0.0, 1.0);
                c.mass -= dm;
                c.air = std::max(0.0, c.air - dm * fAir);
                c.fuel = std::max(0.0, c.fuel - dm * fFuel);
                c.energy -= dm * cp * donorT;
                c.caseMass += dm;
                c.caseAir += dm * fAir;
                c.caseFuel += dm * fFuel;
                c.caseEnergy += dm * cp * donorT;
                transferFlow = -dm / dt;
            }
        }
    }

    // Exhaust: the port is an orifice coupled to the first cell of a real 1D
    // expansion chamber. Blowdown sends mass, enthalpy and cylinder composition
    // into the pipe; a returning high-pressure wave pushes exhaust gas back
    // into the cylinder. Only the actual pipe state decides the direction.
    double exhaustFlow = 0;
    if (exhaustArea > 0 && c.mass > 1e-12) {
        if (coast) pCyl = (gammaGas - 1) * c.energy / vCyl;
        const double opening = 1.0 * exhaustArea * 1e-6;
        const auto pipeState = c.pipe.InletState();
        const double vPipe = std::max(c.pipe.InletVolume(), 1e-7);
        if (pCyl > pipeState.p) {
            const double donorT = c.energy / (c.mass * cv);
            const double slope = (gammaGas - 1) * cp * donorT * (1 / vCyl + 1 / vPipe);
            const double dm = std::min({Transfer(pCyl, pipeState.p, donorT, opening, dt),
                                        (pCyl - pipeState.p) / slope, c.mass * 0.5});
            if (dm > 0) {
                const double fAir = std::clamp(c.air / c.mass, 0.0, 1.0);
                const double fFuel = std::clamp(c.fuel / c.mass, 0.0, 1.0);
                c.mass -= dm;
                c.air = std::max(0.0, c.air - dm * fAir);
                c.fuel = std::max(0.0, c.fuel - dm * fFuel);
                c.energy -= dm * cp * donorT;
                const double rhoDonor = pCyl / (gasR * std::max(donorT, 120.0));
                const double jet = std::clamp((dm / dt) / (opening * rhoDonor), 0.0, 320.0);
                c.pipe.AddInlet(dm, donorT, fAir, fFuel, jet);
                meter_.exhaust += dm;
                meter_.exhaustKkg += dm * donorT;
                exhaustFlow = -dm / dt;
            }
        } else if (pipeState.p > pCyl && c.pipe.InletMass() > 1e-12) {
            const double providerT = pipeState.t;
            const double slope = (gammaGas - 1) * cp * providerT * (1 / vCyl + 1 / vPipe);
            double dm = std::min({Transfer(pipeState.p, pCyl, providerT, opening, dt),
                                  (pipeState.p - pCyl) / slope, c.pipe.InletMass() * 0.5});
            double backT = providerT, backAir = pipeState.yAir, backFuel = pipeState.yFuel;
            if (dm > 0 && c.pipe.RemoveInlet(dm, backT, backAir, backFuel)) {
                c.mass += dm;
                c.air += dm * backAir;
                c.fuel += dm * backFuel;
                c.energy += dm * cp * backT;
                exhaustFlow = dm / dt;
            }
        }
    }

    // Keep every control volume physically valid after stiff exchanges.
    c.mass = std::max(c.mass, 1e-12);
    c.caseMass = std::max(c.caseMass, 1e-12);
    c.air = std::clamp(c.air, 0.0, c.mass);
    c.caseAir = std::clamp(c.caseAir, 0.0, c.caseMass);
    c.fuel = std::clamp(c.fuel, 0.0, c.mass - c.air);
    c.caseFuel = std::clamp(c.caseFuel, 0.0, c.caseMass - c.caseAir);
    c.energy = std::max(c.energy, c.mass * cv * 120.0);
    c.caseEnergy = std::max(c.caseEnergy, c.caseMass * cv * 120.0);

    c.data.reedFlow = reedFlow;
    c.data.transferFlow = transferFlow;
    c.data.exhaustFlow = exhaustFlow;
    c.data.intakeFlow = reedFlow;
    c.data.reedMm = c.reedLift;
}

void ColdStart::Spark() {
    if (overrun_ && !limiting_) {
        data_.reason = 9; // deliberate skipped cycle, not a failed start or misfire
        return;
    }
    const bool weak = data_.fault == 1;
    const double current = state_ == RunState::Cranking ? StarterCurrent(omega_, weak) : 0;
    if (limiting_) data_.reason = 8;
    else if (weak || BusVolts(current, weak) < 9) data_.reason = 1;
    else if (data_.fault == 2) data_.reason = 2;
    else if (ActualRpm() < 60) data_.reason = 6;
    else data_.reason = 0;
    if (data_.reason != 0) {
        ++data_.misses;
        return;
    }
    // Deposit bridging the electrode shunts the spark: weak or no discharge.
    if (fouling_ > 0.55) {
        const double chance = data_.fault == 6 ? 1.0
            : 0.85 * std::clamp((fouling_ - 0.55) / 0.45, 0.0, 1.0);
        if (Roll() < chance) {
            data_.reason = 12;
            data_.spark = 0.25;
            ++data_.misses;
            return;
        }
    }

    data_.spark = 1; // A discharge can still fail to light the charge.
    const double lambda = air_ / (stoich * std::max(fuel_, 1e-15));
    lambda_ = lambda;
    const double charge = (air_ + fuel_) / std::max(mass_, 1e-15);
    charge_ = charge;
    const double pressureBar = (gammaGas - 1) * energy_ / Volume(angle_) / 1e5;
    if (lambda < 0.70) data_.reason = 3;
    else if (lambda > 1.35) data_.reason = data_.fault == 4 ? 13 : 4;
    else if (pressureBar < 3 || air_ + fuel_ < 0.65 * mass_) data_.reason = 5;
    else {
        data_.reason = 0;
        // Dilution slows the flame and limits combustion completeness at low load.
        const double completeness = std::clamp((charge - 0.55) / 0.30, 0.0, 1.0);
        dose_ = completeness * std::min(fuel_, air_ / stoich);
        duration_ = std::clamp(40 * deg * BurnScale(charge, lambda) *
                               (1 + 0.6 * fouling_) / omega_, 0.004, 0.020);
        burnTime_ = -0.001; // ignition delay; flame then advances in time, not degrees
        knockArmed_ = true;
        return;
    }
    ++data_.misses;
}

void ColdStart::Spark2T(Cylinder2T& c) {
    const bool weak = data_.fault == 1;
    const double current = state_ == RunState::Cranking ? StarterCurrent(omega_, weak) : 0;
    if (limiting_) data_.reason = 8;
    else if (weak || BusVolts(current, weak) < 9) data_.reason = 1;
    else if (data_.fault == 2) data_.reason = 2;
    else if (ActualRpm() < 60) data_.reason = 6;
    else data_.reason = 0;
    if (data_.reason != 0) {
        ++data_.misses;
        return;
    }
    if (c.fouling > 0.55) {
        const double chance = data_.fault == 6 ? 1.0
            : 0.85 * std::clamp((c.fouling - 0.55) / 0.45, 0.0, 1.0);
        if (Roll(c) < chance) {
            data_.reason = 12;
            c.data.spark = 0.25;
            ++data_.misses;
            return;
        }
    }
    c.data.spark = 1;
    const double effStoich = stockParts_ ? stoich : spec_.fuel.StoichAfr();
    const double lambda = c.air / (effStoich * std::max(c.fuel, 1e-15));
    c.lambda = lambda;
    const double pressureBar = (gammaGas - 1) * c.energy / geom_.Volume(c.angle) / 1e5;
    const double charge = (c.air + c.fuel) / std::max(c.mass, 1e-15);
    c.charge = charge;
    // A weakly trapped charge is the primary failure on a worn engine even if
    // blow-by also leaves the mixture over-rich; report it before mixture limits.
    if (pressureBar < 2.2 || charge < 0.30) data_.reason = 5;
    else if (lambda < 0.70) data_.reason = 3;
    else if (lambda > 1.35) data_.reason = data_.fault == 4 ? 13 : 4;
    if (data_.reason == 0) {
        const double completeness = std::clamp((charge - 0.30) / 0.35, 0.0, 1.0);
        c.dose = completeness * std::min(c.fuel, c.air / effStoich);
        if (c.dose <= 0) {
            data_.reason = 5;
            ++data_.misses;
            return;
        }
        // Keep heat release ahead of the 95° exhaust opening even near cut.
        c.duration = std::clamp(45 * deg * BurnScale(charge, lambda) *
                               (1 + 0.6 * c.fouling) / omega_, 0.0006, 0.018);
        // Two-stroke turbulence develops a flame kernel faster than the 4T
        // chamber; a shorter delay keeps the burn centred near TDC at high rpm.
        c.burnTime = -0.00025;
        ++c.doseEvent;
        c.data.burn = 0;
        c.knockArmed = true;
        return;
    }
    ++data_.misses;
}

void ColdStart::EndCycle() {
    // A warm restart may begin anywhere on the cam. A partial turn is not a sample.
    if (!partial_) {
        data_.meanRpm = 120 / cycleTime_;
        data_.peakBar = peak_;
        data_.pressureTrace = trace_;
        data_.traceReady = true;
    }
    MeasureCycle();
    trace_.front() = trace_.back(); // 720° is the next cycle's 0°.
    nextSample_ = 1;
    if (!partial_ && (state_ == RunState::Catching || state_ == RunState::Running)) {
        if (!assisted_ && fired_ && cycleWork_ > 0 && data_.meanRpm >= 800) {
            if (++sustained_ >= 3) state_ = RunState::Running;
        } else {
            sustained_ = 0;
        }
        if (data_.mechanicalIdle) {
            if (state_ == RunState::Running) SetRunningInlet();
            else bypassArea_ = 2.4; // fixed starting bypass until self-sustaining
        } else {
            // The lab governor admits air but cannot apply torque to the crank.
            const double error = (target_ - data_.meanRpm) / 1200;
            if (!data_.throttleOpening && error > -0.4)
                trim_ = std::clamp(trim_ + 1.5 * error * cycleTime_, -3.0, 3.0);
            // Retain bypass flow during a cut so the plenum can recover before
            // the next compression stroke, especially near the 900 rpm minimum.
            const double floor = state_ == RunState::Running ? .0018 * target_ : .5;
            bypassArea_ = std::clamp(2.4 * target_ / 1200 + 2 * error + trim_, floor, 25.0);
        }
    }
    assisted_ = fired_ = partial_ = false;
    cycleTime_ = cycleWork_ = peak_ = 0;
}

void ColdStart::EndLocalCycle2T(Cylinder2T& c, bool shaftBoundary) {
    // Event lifetime is separate: an end-of-revolution bookkeeping pass never
    // clears ignition or burn state that spans TDC.
    bool complete = false;
    if (c.nextSample == 73) {
        if (!c.partial) {
            complete = true;
            c.data.peakBar = c.peak;
            c.lastPeak = c.peak;
            c.data.pressureTrace.fill(0);
            for (int i = 0; i < 73; ++i) c.data.pressureTrace[i] = c.trace[i];
            for (int i = 0; i < 72; ++i) c.data.pressureTrace[73 + i] = c.trace[73 + i];
            c.caseEndOut = c.caseEndIn;
            c.data.traceReady = true;
        }
        c.trace[0] = c.trace[72];
        c.trace[73] = c.caseEndIn;
        c.nextSample = 1;
    } else {
        // Warm restart began mid-revolution: discard the partial revolution,
        // then sample a complete fresh cycle.
        c.trace[0] = (gammaGas - 1) * c.energy / geom_.clearanceM3 / 1e5;
        c.trace[73] = (gammaGas - 1) * c.caseEnergy / geom_.CaseVolume(0) / 1e5;
        c.nextSample = 1;
        c.partial = false;
    }
    if (shaftBoundary) {
        // Publish the aggregate peak over one complete shaft revolution.
        double peakBar = 0;
        for (int i = 0; i < cylinderCount_; ++i)
            peakBar = std::max(peakBar, cyl_[i].lastPeak);
        if (complete) {
            data_.meanRpm = revTime_ > 1e-9 ? 60.0 / revTime_ : 0.0;
            data_.peakBar = peakBar;
        }
        partial_ = cyl_[0].partial;
        MeasureCycle();
        revTime_ = revWork_ = 0;
        cycleTime_ = cycleWork_ = 0;
    }
    c.peak = 0;
}

double ColdStart::Roll() {
    // xorshift32 advanced once per event: identical across frame batching.
    uint32_t x = sparkRng_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    sparkRng_ = x;
    return static_cast<double>(x >> 8) / 16777216.0;
}

void ColdStart::CheckKnock() {
    if (!knockArmed_ || dose_ <= 0 || burnTime_ < 0.30 * duration_) return;
    knockArmed_ = false;
    // End-gas autoignition: high compression, a hot head, a lean mixture and
    // high load promote knock; a rich mixture cools the charge and suppresses it.
    const double compression = engineId_ ? geom_.compression : 8.5;
    double index = 0.16 * (compression - 11.85) + (headTempK_ - 485.0) / 180.0
                 + 0.9 * (lambda_ - 1.0) + 0.35 * charge_ - 0.30;
    if (lambda_ < 0.9) index -= 1.2 * (0.9 - lambda_);
    if (index <= 0) return;
    if (Roll() < std::min(1.0, index)) {
        ++knocks_;
        knockDamage_ = std::min(1.0, knockDamage_ + 0.004 + 0.018 * index);
    }
}

void ColdStart::UpdateHealth(double dt, double wallHeat) {
    const double rpm = std::abs(ActualRpm());
    // Lumped head/liner node. The existing gas-to-wall film heat feeds it; lean
    // combustion deposits more heat, rich less. Cooling air rises with speed
    // and fault 5 blocks it. Heat soak is one-way into the health model, so
    // the calibrated gas exchange is unchanged until knock or seizure occurs.
    const double coolingFactor = (data_.fault == 5 ? 0.06 : 1.0) * (tune_.coolingPct / 100);
    double chemistry = 1.0;
    if (lambda_ > 1.0) chemistry = 1.0 + 1.1 * std::min(lambda_ - 1.0, 0.7);
    else if (lambda_ < 0.92) chemistry = std::max(0.55, 1.0 - 1.6 * (0.92 - lambda_));
    const double cooling = (2.2 + 0.0045 * rpm) * coolingFactor * (headTempK_ - t0);
    // The film flux is the gas-side loss; only part of it is carried away by
    // the finned casting, the rest is stored in the liner and head mass.
    const double coupling = engineId_ ? 2.6 : 2.0;
    const double capacity = engineId_ ? 320.0 : 480.0; // J/K
    headTempK_ = std::clamp(
        headTempK_ + (coupling * std::max(0.0, wallHeat) * chemistry - cooling) * dt / capacity,
        t0, 900.0);

    if (knockDamage_ >= 1.0 || overRevDamage_ >= 1.0 || heatDamage_ >= 1.0) {
        if (state_ != RunState::Failed) {
            Fail(knockDamage_ >= 1.0 ? 14 : (overRevDamage_ >= 1.0 ? 15 : 11));
        }
        return;
    }
    const bool running = state_ == RunState::Running || state_ == RunState::Catching;
    if (running) {
        // Sustained overheating damages piston-to-bore clearance until seizure.
        if (headTempK_ > 543.15) {
            heatDamage_ = std::min(1.0, heatDamage_ + dt * (headTempK_ - 543.15) / 60.0);
            if (heatDamage_ >= 1.0) { Fail(11); return; }
        }
        // Ring/bore wear: speed, load, lean heat and overheating; over-rev
        // multiplies wear sharply.
        const double heatStress = 1.0 + 3.0 * std::max(0.0, lambda_ - 1.05) +
                                  2.5 * std::max(0.0, headTempK_ - 450.0) / 150.0;
        const double overFactor = 1.0 + 6.0 * std::max(0.0, rpm / CutRpm() - 0.90);
        wear_ = std::min(1.0, wear_ + dt * (std::max(0.0, rpm) / 3000.0) *
                                 heatStress * overFactor / 1000.0);
        // Plug fouling accumulates with rich running and burns off when hot.
        if (lambda_ < 0.85) {
            fouling_ = std::min(1.0, fouling_ + dt * (0.85 - lambda_) * 0.04);
        } else if (lambda_ > 0.98 && headTempK_ > 430.0) {
            fouling_ = std::max(0.0, fouling_ - dt * 0.02);
        }
    }
    // Sustained over-rev beyond the soft threshold damages the reciprocating group.
    if (rpm > CutRpm() * 0.95) {
        overRevDamage_ = std::min(1.0, overRevDamage_ +
            dt * (rpm / CutRpm() - 0.95) * 0.5);
    }
}

double ColdStart::Roll(Cylinder2T& c) {
    uint32_t x = c.sparkRng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c.sparkRng = x;
    return static_cast<double>(x >> 8) / 16777216.0;
}

bool ColdStart::AnyDose2T() const {
    if (engineId_ != 1) return false;
    for (int i = 0; i < cylinderCount_; ++i)
        if (cyl_[i].dose > 0) return true;
    return false;
}

double ColdStart::MaxWear2T() const {
    if (engineId_ != 1) return wear_;
    double w = 0;
    for (int i = 0; i < cylinderCount_; ++i) w = std::max(w, cyl_[i].Wear());
    return w;
}

double ColdStart::MeanLambda2T() const {
    if (engineId_ != 1) return lambda_;
    double sum = 0;
    for (int i = 0; i < cylinderCount_; ++i) sum += cyl_[i].lambda;
    return cylinderCount_ > 0 ? sum / cylinderCount_ : 1.0;
}

void ColdStart::CheckKnock(Cylinder2T& c) {
    if (!c.knockArmed || c.dose <= 0 || c.burnTime < 0.30 * c.duration) return;
    c.knockArmed = false;
    double index = 0.16 * (geom_.compression - 11.85) + (c.headTempK - 485.0) / 180.0
                 + 0.9 * (c.lambda - 1.0) + 0.35 * c.charge - 0.30;
    if (c.lambda < 0.9) index -= 1.2 * (0.9 - c.lambda);
    if (!stockParts_) {
        index += (95.0 - spec_.fuel.ron) * 0.045;
        index -= 0.004 * spec_.fuel.ethanolPct;
        index += tune_.advanceDeg * 0.030;
    }
    if (index <= 0) return;
    if (Roll(c) < std::min(1.0, index)) {
        ++c.knocks;
        c.knockDamage = std::min(1.0, c.knockDamage + 0.004 + 0.018 * index);
    }
}

void ColdStart::UpdateHealth2T(Cylinder2T& c, double dt, double wallHeat) {
    const double rpm = std::abs(ActualRpm());
    const double coolingFactor = (data_.fault == 5 ? 0.06 : 1.0) * (tune_.coolingPct / 100);
    double chemistry = 1.0;
    if (c.lambda > 1.0) chemistry = 1.0 + 1.1 * std::min(c.lambda - 1.0, 0.7);
    else if (c.lambda < 0.92) chemistry = std::max(0.55, 1.0 - 1.6 * (0.92 - c.lambda));
    const double cooling = (2.2 + 0.0045 * rpm) * coolingFactor * (c.headTempK - t0);
    const double coupling = 2.6;
    const double capacity = 320.0;
    c.headTempK = std::clamp(
        c.headTempK + (coupling * std::max(0.0, wallHeat) * chemistry - cooling) * dt / capacity,
        t0, 900.0);

    // Fast piston thermal node (crown heats faster than barrel -> cold seizure physics).
    const double pistonCap = 55.0 * (geom_.bore / rd::bore) * (geom_.bore / rd::bore);
    const double pistonIn = 0.72 * std::max(0.0, wallHeat) * chemistry;
    const double pistonOut = (11.0 + 0.0048 * rpm) * (c.pistonTempK - c.headTempK);
    c.pistonTempK = std::clamp(
        c.pistonTempK + (pistonIn - pistonOut) * dt / pistonCap,
        t0, 950.0);

    RefreshFit(c);

    if (c.knockDamage >= 1.0 || c.overRevDamage >= 1.0 || c.heatDamage >= 1.0) {
        if (state_ != RunState::Failed) {
            Fail(c.knockDamage >= 1.0 ? 14 : (c.overRevDamage >= 1.0 ? 15 : 11));
        }
        return;
    }
    const bool running = state_ == RunState::Running || state_ == RunState::Catching;
    c.pinchDragNm = 0.0;
    if (running) {
        if (!stockParts_ || !c.StandardFit(geom_.bore)) {
            if (c.livePtwClearanceMm < 0.008) {
                const double severity = (0.008 - c.livePtwClearanceMm) / 0.008;
                c.pinchDragNm += 12.0 * severity * severity;
                c.heatDamage = std::min(1.0, c.heatDamage + dt * 0.9 * severity);
                if (c.livePtwClearanceMm <= 0.0 || c.heatDamage >= 1.0) {
                    c.seizureCause = c.headTempK < 395.0 ? 1 : 2;
                    c.heatDamage = 1.0;
                    Fail(11);
                    return;
                }
            }
            if (c.liveRingGapMm < 0.025) {
                const double severity = (0.025 - c.liveRingGapMm) / 0.025;
                c.pinchDragNm += 16.0 * severity * severity;
                c.heatDamage = std::min(1.0, c.heatDamage + dt * 1.4 * severity);
                if (c.liveRingGapMm <= 0.0 || c.heatDamage >= 1.0) {
                    c.seizureCause = 3;
                    c.heatDamage = 1.0;
                    Fail(11);
                    return;
                }
            }
            const double sealTempK = t0 + 0.38 * (c.headTempK - t0) + 0.002 * rpm;
            c.sealWear = std::min(1.0, c.sealWear +
                spec_.seals.DegradationPerSec(sealTempK, rpm, spec_.fuel.ethanolPct) * dt);
            if (spec_.gaskets.headTorqueNm < 18.0 || spec_.gaskets.headTorqueSpreadPct > 20.0) {
                const double stress = std::max(0.0, (18.0 - spec_.gaskets.headTorqueNm) / 13.0) +
                                      std::max(0.0, (spec_.gaskets.headTorqueSpreadPct - 20.0) / 40.0);
                c.gasketDamage = std::min(1.0, c.gasketDamage + dt * 0.008 * stress * (rpm / 4000.0));
            }
        }
        if (c.headTempK > 543.15) {
            c.heatDamage = std::min(1.0, c.heatDamage + dt * (c.headTempK - 543.15) / 60.0);
            if (c.heatDamage >= 1.0) { c.seizureCause = 2; Fail(11); return; }
        }
        const double heatStress = 1.0 + 3.0 * std::max(0.0, c.lambda - 1.05) +
                                  2.5 * std::max(0.0, c.headTempK - 450.0) / 150.0;
        const double overFactor = 1.0 + 6.0 * std::max(0.0, rpm / CutRpm() - 0.90);
        const double wear = dt * (rpm / 3000.) * heatStress * overFactor *
                            spec_.oil.WearMultiplier(c.headTempK) / 1000.;
        c.ringWear = std::min(1., c.ringWear + wear * spec_.topEnd.RingWearRateMultiplier());
        c.boreWear = std::min(1., c.boreWear + wear * spec_.topEnd.GallingWearMultiplier());
        if (c.lambda < 0.85) {
            c.fouling = std::min(1.0, c.fouling + dt * (0.85 - c.lambda) * 0.04);
        } else if (c.lambda > 0.98 && c.headTempK > 430.0) {
            c.fouling = std::max(0.0, c.fouling - dt * 0.02);
        }
        if (!stockParts_) {
            c.fouling = std::min(1.0, c.fouling + dt * spec_.oil.FoulingRatePerSec(c.headTempK));
        }
    }
    if (rpm > CutRpm() * 0.95) {
        c.overRevDamage = std::min(1.0, c.overRevDamage +
            dt * (rpm / CutRpm() - 0.95) * 0.5);
    }
}

// Accumulate in solver precision across all substeps, including cycle wraps.
struct ColdStart::AudioTick {    double omega = 0, current = 0, pressure = 0;
    double intake = 0, transfer = 0, exhaust = 0, heat = 0;
    double induction = 0, blowdown = 0, elapsed = 0;
    double peakJet = 0, jetTime = 0, seating = 0, seatTime = 0;

    void Add(double dt, double speed, double amps, double cylinderPa,
             const StartTelemetry& data, double burned, double admission, double impact) {
        const double weight = dt / tick;
        const double position = elapsed + .5 * weight;
        elapsed += weight;
        // Integrate the product before averaging. An open port in reversion
        // must not cancel an earlier blowdown transient within this tick.
        const double jet = std::max(0., -data.exhaustFlow) * std::max(0., cylinderPa / p0 - 1);
        induction += admission * weight;
        blowdown += jet * weight;
        if (jet > peakJet) { peakJet = jet; jetTime = position; }
        if (impact > seating) { seating = impact; seatTime = position; }
        omega += speed * weight;
        current += amps * weight;
        pressure += cylinderPa * weight;
        intake += data.intakeFlow * weight;
        transfer += data.transferFlow * weight;
        exhaust += data.exhaustFlow * weight;
        heat += heatPerKg * burned;
    }

    void AddMixed(double dt, double speed, double amps, int n,
                  const double* pressures, const StartTelemetry* const* datas,
                  const double* burned, const double* admissions, const double* impacts) {
        const double weight = dt / tick;
        const double position = elapsed + .5 * weight;
        elapsed += weight;
        double pressureSum = 0, intakeSum = 0, transferSum = 0, exhaustSum = 0, heatSum = 0;
        for (int i = 0; i < n; ++i) {
            const auto& d = *datas[i];
            const double jet = std::max(0., -d.exhaustFlow) * std::max(0., pressures[i] / p0 - 1);
            induction += admissions[i] * weight;
            blowdown += jet * weight;
            if (jet > peakJet) { peakJet = jet; jetTime = position; }
            if (impacts[i] > seating) { seating = impacts[i]; seatTime = position; }
            pressureSum += pressures[i];
            intakeSum += d.intakeFlow;
            transferSum += d.transferFlow;
            exhaustSum += d.exhaustFlow;
            heatSum += burned[i];
        }
        omega += speed * weight;
        current += amps * weight;
        pressure += (pressureSum / n) * weight;
        intake += intakeSum * weight;
        transfer += transferSum * weight;
        exhaust += exhaustSum * weight;
        heat += heatPerKg * heatSum;
    }

    AudioSource Source(int engineId, double lengthScale, double diameterScale,
                       double caseScale, double header = 0, double diffuser = 0,
                       double belly = 0, double baffle = 0, double stinger = 0,
                       double inletDiameter = 0, double bellyDiameter = 0,
                       double outletDiameter = 0) const {
        return {static_cast<float>(omega), static_cast<float>(current),
                static_cast<float>(pressure), static_cast<float>(intake),
                static_cast<float>(transfer), static_cast<float>(exhaust),
                static_cast<float>(heat), engineId,
                static_cast<float>(induction), static_cast<float>(blowdown),
                static_cast<float>(peakJet), static_cast<float>(jetTime),
                static_cast<float>(seating), static_cast<float>(seatTime),
                static_cast<float>(lengthScale), static_cast<float>(diameterScale),
                static_cast<float>(caseScale),
                static_cast<float>(header), static_cast<float>(diffuser),
                static_cast<float>(belly), static_cast<float>(baffle),
                static_cast<float>(stinger), static_cast<float>(inletDiameter),
                static_cast<float>(bellyDiameter), static_cast<float>(outletDiameter)};
    }
};

void ColdStart::Step(double dt, AudioTick* audio) {
    // Seizure locks the shaft mid-tick; later micro-substeps must not restart it.
    if (state_ == RunState::Failed && omega_ == 0) return;
    if (ActualRpm() >= CutRpm()) limiting_ = true;
    if (ActualRpm() < CutRpm() - std::max(220.0, 0.02 * CutRpm())) limiting_ = false;
    if (engineId_ == 1) {
        Step2T(dt, audio);
        return;
    }
    const bool starting = state_ == RunState::Cranking;
    if (starting) {
        crankTime_ += dt;
        assisted_ = true;
    }
    const double current = starting ? StarterCurrent(omega_, data_.fault == 1) : 0;
    const double mid = angle_ + omega_ * dt * 0.5;
    const double volume = Volume(angle_);
    const double initialEnergy = energy_;
    const double induction = Exchange(dt, mid, volume);
    data_.spark = std::max(0.0, data_.spark - dt / 0.0015);
    double burned = 0;
    if (dose_ > 0) {
        const double before = BurnFraction(burnTime_ / duration_);
        burnTime_ += dt;
        burned = std::min({dose_ * (BurnFraction(burnTime_ / duration_) - before),
                           fuel_, air_ / stoich});
        if (burned > 0) {
            data_.burnProgress = data_.burn = std::min(1.0, data_.burn + burned / dose_);
            if (!fired_) {
                fired_ = true;
                ++data_.fires;
            }
        }
        fuel_ -= burned;
        air_ -= burned * stoich;
        energy_ += heatPerKg * burned;
        if (burnTime_ >= duration_) dose_ = 0;
    }
    CheckKnock();
    const double wallArea = 2 * area + pi * bore * (volume - clearance) / area;
    const double filmH = 60 + 30 * (4 * kRadius * std::abs(ActualRpm()) / 60);
    const double temp = energy_ / (mass_ * cv);
    const double wallHeat = filmH * wallArea * (temp - t0);
    energy_ -= wallHeat * dt;
    // Blow-by past worn rings: compressed charge leaks past the rings to the
    // crankcase, lowering compression and diluting the oil.
    const double seal = std::max(0.0, (wear_ - 0.05) / 0.95);
    if (seal > 0 && mass_ > 1e-12) {
        const double pCylNow = (gammaGas - 1) * energy_ / volume;
        if (pCylNow > p0) {
            const double leakArea = seal * 14e-6 * (bore / 0.060);
            const double donorT = energy_ / (mass_ * cv);
            const double slope = (gammaGas - 1) * cp * donorT / volume;
            const double dm = std::min({Transfer(pCylNow, p0, donorT, leakArea, dt),
                                        (pCylNow - p0) / slope, mass_ * 0.5});
            if (dm > 0) {
                const double fAir = std::clamp(air_ / mass_, 0.0, 1.0);
                const double fFuel = std::clamp(fuel_ / mass_, 0.0, 1.0);
                mass_ -= dm;
                air_ = std::max(0.0, air_ - dm * fAir);
                fuel_ = std::max(0.0, fuel_ - dm * fFuel);
                energy_ -= dm * cp * donorT;
            }
        }
    }

    // Gas work is signed: compression resists the crank and expansion returns work.
    // Use an implicit midpoint pressure for the p dV energy exchange.
    const double lateral = kRadius * std::sin(mid);
    const double derivative = area * lateral *
        (1 + kRadius * std::cos(mid) / std::sqrt(kRod * kRod - lateral * lateral));
    const double pressure = (gammaGas - 1) * energy_ / (volume + 0.5 * gammaGas * derivative * omega_ * dt);
    const double torque = (pressure - p0) * derivative;
    double next, speed;
    if (state_ == RunState::Coasting) speed = CoastStep(dt, torque, volume, 0, next);
    else {
        speed = ShaftStep(dt, torque, current);
        next = angle_ + (omega_ + speed) * 0.5 * dt;
    }
    if (audio) {
        // Cam seating at EVC and IVC, not an oscillator derived from idle rpm.
        const bool seat = (angle_ < 10 * deg && next >= 10 * deg) ||
                          (angle_ < 215 * deg && next >= 215 * deg);
        audio->Add(dt, (omega_ + speed) * .5, current, pressure, data_, burned,
                   induction, seat ? std::min(1., speed / 320) : 0.);
    }
    const double nextVolume = Volume(next);
    const double dv = nextVolume - volume;
    const double work = (gammaGas - 1) * energy_ * dv / (volume + 0.5 * gammaGas * dv);
    energy_ -= work;
    cycleWork_ += work - p0 * dv;
    peak_ = std::max(peak_, pressure / 1e5);
    cycleTime_ += dt;

    // Substeps span about one degree or less. Interpolate the actual end-state
    // pressures across each 5° crossing, including the wrap before subtracting 720°.
    const double mark = nextSample_ == 144 ? cycle : nextSample_ * (5 * deg);
    if (angle_ < mark && next >= mark) {
        const double p1 = (gammaGas - 1) * initialEnergy / volume;
        const double p2 = (gammaGas - 1) * energy_ / nextVolume;
        trace_[nextSample_++] = (p1 + (p2 - p1) * (mark - angle_) / (next - angle_)) / 1e5;
    }
    // Fade only previously released heat, over at most 75° of expansion.
    if (next >= 505 * deg) data_.burn = 0;
    else if (burned == 0 && data_.burn > 0) {
        data_.burn = std::max(0.0, data_.burn - std::abs(next - angle_) / (75 * deg));
    }
    const double sparkAngle = (starting ? 355 : 345) * deg;
    const bool crossed = angle_ < sparkAngle && next >= sparkAngle;
    // Decide at intake opening for the entire following charge. Leave a
    // speed margin for manifold refill before reaching governed idle.
    if (angle_ < 710 * deg && next >= 710 * deg) {
        overrun_ = !data_.mechanicalIdle && state_ == RunState::Running && data_.fault == 0 &&
                   data_.throttleOpening == 0 && ActualRpm() > target_ + 480;
    }
    angle_ = next < 0 ? next + (engineId_ ? cycle2 : cycle) : next;
    omega_ = speed;
    if (crossed && target_ > 0) Spark();
    if (angle_ >= 505 * deg && angle_ < 710 * deg) dose_ = 0;
    if (angle_ >= cycle) {
        angle_ -= cycle;
        EndCycle();
    }
    if (!motoring_) UpdateHealth(dt, wallHeat);
    if (starting) {
        if (state_ == RunState::Failed) return;
        if (fired_ && ActualRpm() >= 600) state_ = RunState::Catching;
        else if (crankTime_ >= 5) Fail(data_.reason ? data_.reason : (data_.fault == 1 ? 1 : 7));
    } else if (speed == 0 && dose_ == 0) {
        if (state_ == RunState::Running) Fail(10);
        else if (state_ == RunState::Catching) Fail(data_.reason ? data_.reason : 6);
    }
}

void ColdStart::Step2T(double dt, AudioTick* audio) {
    const int n = cylinderCount_;
    const bool starting = state_ == RunState::Cranking;
    if (!starting && chokeTime_ > 0) chokeTime_ = std::max(0.0, chokeTime_ - dt);
    if (starting) {
        crankTime_ += dt;
        assisted_ = true;
        intervalAssisted_ = true;
    }
    const double current = starting ? StarterCurrent(omega_, data_.fault == 1) : 0;
    const double prevShaft = cyl_[0].angle;
    struct Sub {
        double prev = 0, mid = 0, next = 0, volume = 0, caseVolume = 0;
        double initialEnergy = 0, initialCaseEnergy = 0, previousLift = 0;
        double pCyl = 0, pCase = 0, derivative = 0, dv = 0, dvc = 0;
        double nextVolume = 0, nextCase = 0, workCyl = 0, workCase = 0;
        double burned = 0, wallHeat = 0, impact = 0;
    };
    std::array<Sub, kMaxCylinders> sub{};
    double totalTorque = 0;

    for (int i = 0; i < n; ++i) {
        auto& c = cyl_[i];
        auto& q = sub[i];
        q.prev = c.angle;
        q.mid = c.angle + omega_ * dt * 0.5;
        q.volume = geom_.Volume(q.prev);
        q.caseVolume = geom_.CaseVolume(q.prev);
        q.initialEnergy = c.energy;
        q.initialCaseEnergy = c.caseEnergy;
        q.previousLift = c.reedLift;
        Exchange2T(c, dt, q.mid);
        c.pipe.Advance(dt);
        // Net fresh charge moved through the transfer ports, including any
        // reverse flow pushed back into the crankcase by a return pulse.
        c.cycleDelivered += c.data.transferFlow * dt;
        if (c.data.exhaustAreaMm2 > 0) {
            const double pipeBar = c.pipe.InletPressure() / 1e5;
            c.pipePeakBar = std::max(c.pipePeakBar, pipeBar);
            if (q.prev > pi && q.prev < (2 * pi - geom_.exhaustTiming * deg))
                c.returnPulseBar = std::max(c.returnPulseBar, pipeBar);
        }
        q.impact = c.reedLift == 0 ? std::min(1., q.previousLift / (dt * 1200)) : 0.;
        c.data.spark = std::max(0.0, c.data.spark - dt / 0.0015);
        double burned = 0;
        if (c.dose > 0) {
            const double effStoich = stockParts_ ? stoich : spec_.fuel.StoichAfr();
            const double effHeat = stockParts_ ? heatPerKg
                : heatPerKg * spec_.fuel.LhvRatio();
            const double before = BurnFraction(c.burnTime / c.duration);
            c.burnTime += dt;
            burned = std::min({c.dose * (BurnFraction(c.burnTime / c.duration) - before),
                               c.fuel, c.air / effStoich});
            if (burned > 0) {
                c.data.burnProgress = c.data.burn = std::min(1.0, c.data.burn + burned / c.dose);
                if (c.firedEvent != c.doseEvent) {
                    c.firedEvent = c.doseEvent;
                    ++data_.fires;
                    intervalFired_ = true;
                }
            }
            c.fuel -= burned;
            c.air -= burned * effStoich;
            c.energy += effHeat * burned;
            if (c.burnTime >= c.duration) c.dose = 0;
        }
        q.burned = burned;

        CheckKnock(c);
        const double wallArea = 2 * geom_.areaM2 +
            pi * geom_.boreM * (q.volume - geom_.clearanceM3) / geom_.areaM2;
        const double filmH = 60 + 30 * (4 * geom_.radiusM * std::abs(ActualRpm()) / 60);
        const double temp = c.energy / (c.mass * cv);
        q.wallHeat = filmH * wallArea * (temp - t0);
        c.energy -= q.wallHeat * dt;
        const double caseTemp = c.caseEnergy / (c.caseMass * cv);
        c.caseEnergy -= 32 * 0.055 * (caseTemp - t0) * dt;

        // Opposite pressure-volume work in cylinder and crankcase. Net gas torque is
        // (pCylinder - pCase) dVcylinder/dtheta; the case is pumped by the same stroke.
        const double lateral = geom_.radiusM * std::sin(q.mid);
        q.derivative = geom_.areaM2 * lateral *
            (1 + geom_.radiusM * std::cos(q.mid) /
                     std::sqrt(geom_.rodM * geom_.rodM - lateral * lateral));
        q.pCyl = (gammaGas - 1) * c.energy /
            (q.volume + 0.5 * gammaGas * q.derivative * omega_ * dt);
        q.pCase = (gammaGas - 1) * c.caseEnergy /
            (q.caseVolume - 0.5 * gammaGas * q.derivative * omega_ * dt);
        totalTorque += (q.pCyl - q.pCase) * q.derivative;
    }

    double next0 = 0, speed = 0;
    if (state_ == RunState::Coasting) {
        speed = CoastStep2T(dt, totalTorque, next0);
    } else {
        speed = ShaftStep(dt, totalTorque, current);
        next0 = prevShaft + (omega_ + speed) * 0.5 * dt;
    }
    const double delta = next0 - prevShaft;
    for (int i = 0; i < n; ++i) {
        sub[i].next = i == 0 ? next0 : cyl_[i].angle + delta;
    }

    if (audio) {
        if (n == 1) {
            audio->Add(dt, (omega_ + speed) * .5, current, sub[0].pCyl, cyl_[0].data,
                       sub[0].burned, cyl_[0].data.reedFlow, sub[0].impact);
        } else {
            double pressures[kMaxCylinders], burned[kMaxCylinders];
            double admissions[kMaxCylinders], impacts[kMaxCylinders];
            const StartTelemetry* datas[kMaxCylinders];
            for (int i = 0; i < n; ++i) {
                pressures[i] = sub[i].pCyl;
                burned[i] = sub[i].burned;
                admissions[i] = cyl_[i].data.reedFlow;
                impacts[i] = sub[i].impact;
                datas[i] = &cyl_[i].data;
            }
            audio->AddMixed(dt, (omega_ + speed) * .5, current, n, pressures, datas,
                            burned, admissions, impacts);
        }
    }

    double totalWork = 0;
    for (int i = 0; i < n; ++i) {
        auto& c = cyl_[i];
        auto& q = sub[i];
        q.nextVolume = geom_.Volume(q.next);
        q.nextCase = geom_.CaseVolume(q.next);
        q.dv = q.nextVolume - q.volume;
        q.dvc = q.nextCase - q.caseVolume;
        q.workCyl = (gammaGas - 1) * c.energy * q.dv / (q.volume + 0.5 * gammaGas * q.dv);
        c.energy -= q.workCyl;
        q.workCase = (gammaGas - 1) * c.caseEnergy * q.dvc /
            (q.caseVolume + 0.5 * gammaGas * q.dvc);
        c.caseEnergy -= q.workCase;
        totalWork += q.workCyl + q.workCase;
        c.peak = std::max(c.peak, q.pCyl / 1e5);
    }
    cycleWork_ += totalWork;
    revWork_ += totalWork;
    intervalWork_ += totalWork;
    cycleTime_ += dt;
    revTime_ += dt;
    intervalTime_ += dt;

    const double exOpen = geom_.exhaustTiming * deg;
    const double exClose = cycle2 - exOpen;
    for (int i = 0; i < n; ++i) {
        auto& c = cyl_[i];
        auto& q = sub[i];
        if (q.prev < exOpen && q.next >= exOpen) {
            c.cycleDelivered = 0;
            c.pipePeakBar = 0;
            c.returnPulseBar = 0;
        }
        if (q.prev < exClose && q.next >= exClose) {
            const double reference = (p0 / (gasR * t0)) * geom_.displacementCc * 1e-6;
            const double delivered = std::max(0.0, c.cycleDelivered);
            const double trapped = std::max(0.0, c.air + c.fuel);
            c.deliveryRatio = std::clamp(delivered / std::max(reference, 1e-12), 0.0, 3.0);
            c.trappingPct = delivered > 1e-12
                ? std::clamp(100.0 * trapped / delivered, 0.0, 100.0) : 0.0;
        }
        if (c.nextSample > 0) {
            const double mark = c.nextSample == 72 ? cycle2 : c.nextSample * (5 * deg);
            if (q.prev < mark && q.next >= mark) {
                const double u = (mark - q.prev) / (q.next - q.prev);
                const double p1 = (gammaGas - 1) * q.initialEnergy / q.volume;
                const double p2 = (gammaGas - 1) * c.energy / q.nextVolume;
                const double k1 = (gammaGas - 1) * q.initialCaseEnergy / q.caseVolume;
                const double k2 = (gammaGas - 1) * c.caseEnergy / q.nextCase;
                const double pc = (p1 + (p2 - p1) * u) / 1e5;
                const double pk = (k1 + (k2 - k1) * u) / 1e5;
                if (c.nextSample < 72) {
                    c.trace[c.nextSample] = pc;
                    c.trace[73 + c.nextSample] = pk;
                } else {
                    c.trace[72] = pc;
                    c.caseEndIn = pk;
                }
                ++c.nextSample;
            }
        }
        // A dose may start before 360° and finish after wrap. Only an open
        // exhaust clears the illustration; fading must not rewind flame travel.
        if (c.data.exhaustAreaMm2 > 0) c.data.burn = 0;
        else if (q.burned == 0 && c.data.burn > 0) {
            c.data.burn = std::max(0.0, c.data.burn - std::abs(q.next - q.prev) / (60 * deg));
        }
    }

    const double sparkAngle = (starting ? 350 : 344 - tune_.advanceDeg) * deg;
    bool crossed[kMaxCylinders] = {};
    for (int i = 0; i < n; ++i)
        crossed[i] = sub[i].prev < sparkAngle && sub[i].next >= sparkAngle;
    for (int i = 0; i < n; ++i) {
        auto& c = cyl_[i];
        const double next = sub[i].next;
        c.angle = next < 0 ? next + cycle2 : next;
    }
    omega_ = speed;
    if (target_ > 0) {
        for (int i = 0; i < n; ++i)
            if (crossed[i]) Spark2T(cyl_[i]);
    }

    // Qualify running over BDC-to-BDC revolutions so a burn straddling TDC
    // stays in one interval.
    const bool bdcCrossed = prevShaft < pi && next0 >= pi;
    if (bdcCrossed) {
        intervalRpm_ = intervalTime_ > 1e-9 ? 60.0 / intervalTime_ : 0.0;
        if (state_ == RunState::Cranking) {
            if (intervalFired_ && ActualRpm() >= 600) {
                state_ = RunState::Catching;
                // Cranking bypass closes to fast idle. Several doses are
                // already in the crankcase; full opening here causes a flare.
                for (int i = 0; i < n; ++i) cyl_[i].inletRatio = .08;
                assisted_ = false;
                trim_ = govTime_ = 0;
                govRevs_ = 0;
            }
        } else if (state_ == RunState::Catching || state_ == RunState::Running) {
            if (!intervalAssisted_ && intervalFired_ && intervalWork_ > 0 &&
                intervalRpm_ >= 800) {
                if (++sustained_ >= 3) {
                    if (state_ != RunState::Running) {
                        state_ = RunState::Running;
                        govTime_ = 0;
                        govRevs_ = 0;
                        trim_ = 0;
                        SetRunningInlet();
                    }
                }
            } else {
                sustained_ = 0;
            }
            if (state_ == RunState::Running && !data_.mechanicalIdle) {
                // Average four revolutions before adjusting the inlet so a single
                // combustion pulse does not steer the idle governor. The
                // feed-forward opening carries the operating point; integral
                // action only trims slow drift and never adds torque.
                govTime_ += intervalTime_;
                ++govRevs_;
                if (govRevs_ >= 4) {
                    const double avgRpm = 60.0 * govRevs_ / std::max(govTime_, 1e-9);
                    const double dispScale = IdleDisplacementScale(geom_);
                    const double base = std::clamp(IdleInlet(target_) * dispScale, .001, 1.0);
                    const double error = (target_ - avgRpm) / 1200;
                    // Proportional and integral action adjust the opening as a
                    // fraction of feed-forward, so low-idle settings stay gentle.
                    // Configured geometry can start further from the base opening
                    // (port timing and compression matter too), so give its
                    // integral trim wider authority while preserving the stock
                    // governor exactly.
                    const double trimLimit = geom_.IsStock() ? 0.4 : 1.5;
                    const bool trimming = !data_.throttleOpening && !overrun_;
                    // While the shaft is still well above the governed idle,
                    // hold the trimmed feed-forward opening and let engine
                    // braking (or the overrun cut) bring speed down. Do not
                    // wind the integral down or collapse the opening far from
                    // the target, or the engine cannot catch idle again.
                    const bool inBand = error > -0.25;
                    if (trimming && inBand &&
                        (error < 0 || std::abs(error) < 0.25 || !geom_.IsStock())) {
                        // Stronger integral action near the target holds idle
                        // against small loads; the gentler gain farther away
                        // avoids windup during large throttle transients.
                        const double ki = std::abs(error) < 0.05 ? 1.0 : 0.25;
                        trim_ = std::clamp(trim_ + ki * error * govTime_,
                                           -trimLimit, trimLimit);
                    }
                    const double p = trimming && inBand ? error : 0.0;
                    const double ratio = std::clamp(
                        base * (trimming && inBand ? 1 + 2.0 * p + trim_ : 1 + trim_),
                        0.0005, 1.0);
                    for (int i = 0; i < n; ++i) cyl_[i].inletRatio = ratio;
                    govTime_ = 0;
                    govRevs_ = 0;
                }
            }
        }
        intervalTime_ = intervalWork_ = intervalRpm_ = 0;
        intervalFired_ = false;
        intervalAssisted_ = state_ == RunState::Cranking;
    }

    for (int i = 0; i < n; ++i) {
        auto& c = cyl_[i];
        if (c.angle >= cycle2) {
            c.angle -= cycle2;
            EndLocalCycle2T(c, i == 0);
        }
    }
    if (motoring_) return; // cold fixture: gas exchanges heat, walls stay at 20 C
    for (int i = 0; i < n; ++i) {
        UpdateHealth2T(cyl_[i], dt, sub[i].wallHeat);
        if (state_ == RunState::Failed) break;
    }
    if (starting && state_ == RunState::Cranking) {
        if (crankTime_ >= 5) Fail(data_.reason ? data_.reason : (data_.fault == 1 ? 1 : 7));
    } else if (!starting && speed == 0 && !AnyDose2T()) {
        if (state_ == RunState::Running) Fail(10);
        else if (state_ == RunState::Catching) Fail(data_.reason ? data_.reason : 6);
    }
}

void ColdStart::Advance(double seconds, AudioSink* sink, float timeScale) {
    remainder_ += std::clamp(seconds, 0.0, 0.05);
    while (remainder_ + 1e-12 >= tick) {
        remainder_ -= tick;
        if (state_ == RunState::Stopped || (state_ == RunState::Failed && omega_ == 0)) {
            remainder_ = 0;
            return;
        }
        // Full pull in 80 ms; a return spring closes full travel in 60 ms.
        data_.throttleOpening += std::clamp(data_.throttleDemand - data_.throttleOpening,
                                            -tick / .060, tick / .080);
        const double maxAngle = (dose_ > 0 || AnyDose2T()) ? 0.5 * deg : deg;
        const int steps = std::max(1, static_cast<int>(std::ceil((std::abs(omega_) + 2) * tick / maxAngle)));
        AudioTick audio;
        for (int i = 0; i < steps; ++i) Step(tick / steps, sink ? &audio : nullptr);
        if (pull_.Active()) AdvancePull();
        if (sink) {
            const bool two = engineId_ == 1;
            sink->Push(audio.Source(engineId_, geom_.AcousticLengthScale(),
                                    geom_.AcousticDiameterScale(),
                                    geom_.AcousticCaseScale(),
                                    two ? geom_.pipeHeaderMm * 0.001 : 0.0,
                                    two ? geom_.pipeDiffuserMm * 0.001 : 0.0,
                                    two ? geom_.pipeBellyMm * 0.001 : 0.0,
                                    two ? geom_.pipeBaffleMm * 0.001 : 0.0,
                                    two ? geom_.pipeStingerMm * 0.001 : 0.0,
                                    two ? geom_.pipeHeaderDiameterMm * 0.001 : 0.0,
                                    two ? geom_.pipeBellyDiameterMm * 0.001 : 0.0,
                                    two ? geom_.pipeStingerDiameterMm * 0.001 : 0.0),
                        timeScale);
        }
    }
}

} // namespace engine