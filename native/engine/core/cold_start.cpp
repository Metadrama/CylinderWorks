#include "cold_start.h"
#include <algorithm>
#include <cmath>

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
constexpr double tick = 0.0005;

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

ColdStart::ColdStart() : mass_(p0 * clearance / (gasR * t0)), air_(mass_),
    energy_(mass_ * cv * t0), manifold_(p0 * plenumVolume / (gasR * t0)) {}

double ColdStart::Volume(double theta) {
    const double lateral = kRadius * std::sin(theta);
    return clearance + area * (kRadius * (1 - std::cos(theta)) + kRod -
                              std::sqrt(kRod * kRod - lateral * lateral));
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

StartTelemetry ColdStart::Telemetry() const {
    auto out = data_;
    const bool weak = out.fault == 1;
    out.currentAmps = state_ == RunState::Cranking ? StarterCurrent(omega_, weak) : 0;
    out.busVolts = BusVolts(out.currentAmps, weak);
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

void ColdStart::ResetCold() {
    ColdStart fresh;
    fresh.data_.fault = data_.fault;
    fresh.inertia = inertia;
    fresh.dryFriction = dryFriction;
    fresh.viscousFriction = viscousFriction;
    *this = fresh;
}

void ColdStart::SetFault(int fault) {
    data_.fault = std::clamp(fault, 0, 3);
    if (data_.fault == 1 || data_.fault == 2) data_.spark = 0;
}

void ColdStart::SetRpm(double rpm) {
    target_ = std::clamp(rpm, 0.0, kMaxRpm);
    if (target_ == 0) {
        state_ = omega_ > 0 || dose_ > 0 ? RunState::Coasting : RunState::Stopped;
        data_.reason = 0;
        data_.spark = 0;
        limiting_ = false;
        return;
    }
    if (state_ == RunState::Running || state_ == RunState::Catching ||
        state_ == RunState::Cranking) return;
    state_ = RunState::Cranking;
    crankTime_ = trim_ = cycleTime_ = cycleWork_ = peak_ = 0;
    data_.fires = data_.misses = data_.reason = sustained_ = 0;
    data_.meanRpm = data_.peakBar = 0;
    throttle_ = 2;
    assisted_ = true;
    partial_ = angle_ != 0;
    data_.spark = data_.burn = data_.intakeFlow = data_.exhaustFlow = 0;
    data_.traceReady = false;
    data_.pressureTrace.fill(0);
    nextSample_ = partial_ ? 144 : 1;
    if (!partial_) trace_[0] = (gammaGas - 1) * energy_ / clearance / 1e5;
    fired_ = limiting_ = false;
}

void ColdStart::Fail(int reason) {
    data_.reason = reason;
    target_ = 0;
    state_ = RunState::Failed;
}

void ColdStart::Exchange(double dt, double phase, double volume) {
    // Isothermal inlet plenum. Account for reverse flow as well as fresh-air admission.
    const double coeff = gasR * t0 / plenumVolume;
    double pm = manifold_ * coeff;
    const double change = std::min(std::abs(p0 - pm) / coeff,
        Transfer(std::max(p0, pm), std::min(p0, pm), t0, throttle_ * 1e-6, dt));
    if (p0 >= pm) {
        manifold_ += change;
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
        const double donorT = pc > port ? energy_ / (mass_ * cv) : (inlet ? t0 : 600.0);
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
        if (target_ > 0 && !limiting_) {
            const double enrichment = data_.fault == 3 ? 2.8 :
                (state_ == RunState::Cranking ? 1.30 : 1.0);
            const double injected = std::min(0.0025 * dt, fresh * enrichment / stoich);
            film_ += injected * 0.30;
            fuel_ += injected * 0.70;
            mass_ += injected * 0.70;
            energy_ += injected * 0.70 * cp * t0;
        }
        return dm / dt;
    };
    data_.intakeFlow = valveFlow(true);
    data_.exhaustFlow = valveFlow(false);
}

void ColdStart::Spark() {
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

    data_.spark = 1; // A discharge can still fail to light the charge.
    const double lambda = air_ / (stoich * std::max(fuel_, 1e-15));
    const double pressureBar = (gammaGas - 1) * energy_ / Volume(angle_) / 1e5;
    if (lambda < 0.70) data_.reason = 3;
    else if (lambda > 1.35) data_.reason = 4;
    else if (pressureBar < 3 || air_ + fuel_ < 0.65 * mass_) data_.reason = 5;
    else {
        data_.reason = 0;
        // Dilution slows the flame and limits combustion completeness at low load.
        const double charge = (air_ + fuel_) / mass_;
        const double completeness = std::clamp((charge - 0.55) / 0.30, 0.0, 1.0);
        dose_ = completeness * std::min(fuel_, air_ / stoich);
        duration_ = std::clamp(40 * deg / omega_, 0.004, 0.020);
        burnTime_ = -0.001; // ignition delay; flame then advances in time, not degrees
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
    trace_.front() = trace_.back(); // 720° is the next cycle's 0°.
    nextSample_ = 1;
    if (!partial_ && (state_ == RunState::Catching || state_ == RunState::Running)) {
        if (!assisted_ && fired_ && cycleWork_ > 0 && data_.meanRpm >= 800) {
            if (++sustained_ >= 3) state_ = RunState::Running;
        } else {
            sustained_ = 0;
        }
        // The idle controller can admit air but cannot apply torque to the crank.
        const double error = (target_ - data_.meanRpm) / 1200;
        trim_ = std::clamp(trim_ + 1.5 * error * cycleTime_, -3.0, 3.0);
        throttle_ = std::clamp(2.4 * target_ / 1200 + 2 * error + trim_, 0.5, 25.0);
    }
    assisted_ = fired_ = partial_ = false;
    cycleTime_ = cycleWork_ = peak_ = 0;
}

void ColdStart::Step(double dt) {
    const bool starting = state_ == RunState::Cranking;
    if (starting) {
        crankTime_ += dt;
        assisted_ = true;
    }
    if (ActualRpm() >= kMaxRpm) limiting_ = true;
    if (ActualRpm() < 2800) limiting_ = false;
    const double current = starting ? StarterCurrent(omega_, data_.fault == 1) : 0;
    const double mid = angle_ + omega_ * dt * 0.5;
    const double volume = Volume(angle_);
    const double initialEnergy = energy_;
    Exchange(dt, mid, volume);
    data_.spark = std::max(0.0, data_.spark - dt / 0.0015);
    double burned = 0;
    if (dose_ > 0) {
        const double before = BurnFraction(burnTime_ / duration_);
        burnTime_ += dt;
        burned = std::min({dose_ * (BurnFraction(burnTime_ / duration_) - before),
                           fuel_, air_ / stoich});
        if (burned > 0) {
            data_.burn = std::min(1.0, data_.burn + burned / dose_);
            if (!fired_) {
                fired_ = true;
                ++data_.fires;
            }
        }
        fuel_ -= burned;
        air_ -= burned * stoich;
        energy_ += 0.85 * 43e6 * burned;
        if (burnTime_ >= duration_) dose_ = 0;
    }
    const double wallArea = 2 * area + pi * bore * (volume - clearance) / area;
    const double filmH = 60 + 30 * (4 * kRadius * ActualRpm() / 60);
    const double temp = energy_ / (mass_ * cv);
    energy_ -= filmH * wallArea * (temp - t0) * dt;

    // Gas work is signed: compression resists the crank and expansion returns work.
    // Use an implicit midpoint pressure for the p dV energy exchange.
    const double lateral = kRadius * std::sin(mid);
    const double derivative = area * lateral *
        (1 + kRadius * std::cos(mid) / std::sqrt(kRod * kRod - lateral * lateral));
    const double pressure = (gammaGas - 1) * energy_ / (volume + 0.5 * gammaGas * derivative * omega_ * dt);
    const double torque = (pressure - p0) * derivative + 0.34 * current - viscousFriction * omega_;
    // Forward-only shaft: a stalled compression stroke can hold against the starter.
    const double speed = std::max(0.0, omega_ + (torque - dryFriction) * dt / inertia);
    const double next = angle_ + (omega_ + speed) * 0.5 * dt;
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
    if (next >= mark) {
        const double p1 = (gammaGas - 1) * initialEnergy / volume;
        const double p2 = (gammaGas - 1) * energy_ / nextVolume;
        trace_[nextSample_++] = (p1 + (p2 - p1) * (mark - angle_) / (next - angle_)) / 1e5;
    }
    // Fade only previously released heat, over at most 75° of expansion.
    if (next >= 505 * deg) data_.burn = 0;
    else if (burned == 0 && data_.burn > 0) {
        data_.burn = next >= 360 * deg ? std::max(0.0, data_.burn - (next - angle_) / (75 * deg)) : 0;
    }
    const double sparkAngle = (starting ? 355 : 345) * deg;
    const bool crossed = angle_ < sparkAngle && next >= sparkAngle;
    angle_ = next;
    omega_ = speed;
    if (crossed && target_ > 0) Spark();
    if (angle_ >= 505 * deg && angle_ < 710 * deg) dose_ = 0;
    if (angle_ >= cycle) {
        angle_ -= cycle;
        EndCycle();
    }
    if (starting) {
        if (fired_ && ActualRpm() >= 600) state_ = RunState::Catching;
        else if (crankTime_ >= 5) Fail(data_.reason ? data_.reason : (data_.fault == 1 ? 1 : 7));
    } else if (speed == 0 && dose_ == 0) {
        if (state_ == RunState::Coasting) state_ = RunState::Stopped;
        else if (target_ > 0) Fail(data_.reason ? data_.reason : 6);
    }
}

void ColdStart::Advance(double seconds) {
    remainder_ += std::clamp(seconds, 0.0, 0.05);
    while (remainder_ + 1e-12 >= tick) {
        remainder_ -= tick;
        if (state_ == RunState::Stopped || (state_ == RunState::Failed && omega_ == 0)) {
            remainder_ = 0;
            return;
        }
        const double maxAngle = dose_ > 0 ? 0.5 * deg : deg;
        const int steps = std::max(1, static_cast<int>(std::ceil((omega_ + 2) * tick / maxAngle)));
        for (int i = 0; i < steps; ++i) Step(tick / steps);
    }
}

} // namespace engine
