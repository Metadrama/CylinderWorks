#pragma once

#include "engine_config.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace engine {

// One-dimensional, unsteady, quasi-1D Euler model of a two-stroke expansion
// chamber. The pipe is a sequence of finite volumes with a piecewise-linear
// header / diffuser / belly / baffle / stinger area profile. It is coupled to
// the exhaust port by a quasi-steady orifice and returns real pressure,
// temperature and composition waves to the cylinder. HLL fluxes, wall friction
// and wall heat loss close the model. This is a gas-dynamic pipe, not an audio
// delay line: the acoustic expansion_chamber.h remains a separate output path.
class ExhaustPipe {
public:
    static constexpr int kMaxCells = 96;
    struct Geometry {
        double total = 0, header = 0, diffuser = 0, belly = 0, baffle = 0, stinger = 0;
        double headerD = .035, bellyD = .105, stingerD = .021;
    };
    // POD: Step constructs kMaxCells-sized arrays on every CFL substep, so no
    // per-element default initializers run before every cell is written.
    struct State {
        double p, t, rho, u, yAir, yFuel, c, h;
    };

    ExhaustPipe() { Configure(StockGeometry2T()); }
    explicit ExhaustPipe(const Geometry2T& g) { Configure(g); }

    void Configure(const Geometry2T& g) {
        Geometry p;
        p.total = g.pipeTotalMm * 1e-3;
        p.header = g.pipeHeaderMm * 1e-3;
        p.diffuser = g.pipeDiffuserMm * 1e-3;
        p.belly = g.pipeBellyMm * 1e-3;
        p.baffle = g.pipeBaffleMm * 1e-3;
        p.stinger = g.pipeStingerMm * 1e-3;
        p.headerD = g.pipeHeaderDiameterMm * 1e-3;
        p.bellyD = g.pipeBellyDiameterMm * 1e-3;
        p.stingerD = g.pipeStingerDiameterMm * 1e-3;
        ConfigureGeometry(p);
    }
    void ConfigureGeometry(const Geometry& p) {
        geometry_ = p;
        const double total = std::max(p.total, 0.05);
        // About 30 mm cells resolve the pressure waves with ~50-100 points per
        // wavelength on the stock pipe while keeping five cylinders real-time.
        dx_ = total / std::clamp(static_cast<int>(std::lround(total / 0.030)), 36, kMaxCells);
        cells_ = std::clamp(static_cast<int>(std::lround(total / dx_)), 18, kMaxCells);
        dx_ = total / cells_;
        x_[0] = 0;
        x_[1] = std::max(x_[0], p.header);
        x_[2] = std::max(x_[1], x_[1] + p.diffuser);
        x_[3] = std::max(x_[2], x_[2] + p.belly);
        x_[4] = std::max(x_[3], x_[3] + p.baffle);
        x_[5] = std::max(x_[4], total);
        const auto profile = [&](double x) {
            if (x <= x_[1]) return p.headerD;
            if (x <= x_[2]) {
                const double f = (x - x_[1]) / std::max(x_[2] - x_[1], 1e-9);
                return p.headerD + (p.bellyD - p.headerD) * f;
            }
            if (x <= x_[3]) return p.bellyD;
            if (x <= x_[4]) {
                const double f = (x - x_[3]) / std::max(x_[4] - x_[3], 1e-9);
                return p.bellyD + (p.stingerD - p.bellyD) * f;
            }
            return p.stingerD;
        };
        constexpr double pi = 3.14159265358979323846;
        for (int j = 0; j <= cells_; ++j) {
            const double d = profile(j * dx_);
            areaFace_[j] = pi * d * d * 0.25;
            diameter_[j] = d;
        }
        for (int i = 0; i < cells_; ++i) {
            const double d = profile((i + 0.5) * dx_);
            areaCell_[i] = pi * d * d * 0.25;
            volume_[i] = areaCell_[i] * dx_;
            perimeter_[i] = pi * d;
        }
        Reset();
    }

    void Reset() {
        constexpr double rho = 101325.0 / (287.0 * 293.15);
        constexpr double cv = 287.0 / (1.35 - 1.0);
        for (int i = 0; i < cells_; ++i) {
            const double mass = rho * volume_[i];
            m_[i] = mass;
            mom_[i] = 0;
            e_[i] = mass * cv * 293.15;
            air_[i] = 0; // tract starts filled with burnt residual, not fresh air
            fuel_[i] = 0;
        }
        acc_ = 0;
        active_ = false;
        coupled_ = false;
        // Ambient acoustic speed sets the first CFL step.
        cfl_ = kCfl * dx_ / std::sqrt(kGamma * kGasR * kT0);
    }

    // --- Coupling with the exhaust port (cell 0) ---------------------------
    State InletState() const { return Primitive(0); }
    double InletPressure() const { return Primitive(0).p; }
    double InletTemperature() const { return Primitive(0).t; }
    double InletMass() const { return m_[0]; }
    double InletDensity() const { return m_[0] / volume_[0]; }
    double InletVolume() const { return volume_[0]; }
    int CellCount() const { return cells_; }
    double TotalMass() const {
        double sum = 0;
        for (int i = 0; i < cells_; ++i) sum += m_[i];
        return sum;
    }
    double TotalEnergy() const {
        double sum = 0;
        for (int i = 0; i < cells_; ++i) sum += e_[i];
        return sum;
    }
    double TotalAir() const {
        double sum = 0;
        for (int i = 0; i < cells_; ++i) sum += air_[i];
        return sum;
    }
    double TotalFuel() const {
        double sum = 0;
        for (int i = 0; i < cells_; ++i) sum += fuel_[i];
        return sum;
    }
    State CellState(int i) const {
        return Primitive(std::clamp(i, 0, cells_ - 1));
    }
    static double AmbientPressure() { return kP0; }
    static double AmbientTemperature() { return kT0; }

    // Gas leaving the cylinder at temperature temp and composition yAir/yFuel
    // enters the first volume with the measured jet speed; enthalpy cp*T and
    // momentum are added consistently so the FV energy remains total energy.
    void AddInlet(double dm, double temp, double yAir, double yFuel, double jetSpeed) {
        if (!(dm > 0) || !std::isfinite(dm)) return;
        dm = std::min(dm, 0.25 * m_[0] + dm);
        m_[0] += dm;
        mom_[0] += dm * std::clamp(jetSpeed, -350.0, 350.0);
        e_[0] += dm * kCp * std::clamp(temp, 100.0, 3500.0);
        air_[0] += dm * std::clamp(yAir, 0.0, 1.0);
        fuel_[0] += dm * std::clamp(yFuel, 0.0, 1.0);
        active_ = true;
        coupled_ = true;
    }

    // Gas returning from the pipe to the cylinder. Returns temperature and
    // fresh-air / fuel mass fractions at the inlet volume before removal.
    bool RemoveInlet(double dm, double& temp, double& yAir, double& yFuel) {
        if (!(dm > 0) || !std::isfinite(dm) || m_[0] <= 1e-12) return false;
        const State s = Primitive(0);
        dm = std::min(dm, 0.5 * m_[0]);
        temp = s.t;
        yAir = s.yAir;
        yFuel = s.yFuel;
        const double left = m_[0] - dm;
        m_[0] = std::max(left, 1e-12);
        mom_[0] *= m_[0] / (m_[0] + dm);
        e_[0] = std::max(e_[0] - dm * kCp * std::clamp(temp, 100.0, 3500.0),
                         m_[0] * kCv * 120.0);
        air_[0] = std::max(0.0, air_[0] - dm * yAir);
        fuel_[0] = std::max(0.0, fuel_[0] - dm * yFuel);
        air_[0] = std::min(air_[0], m_[0]);
        fuel_[0] = std::min(fuel_[0], m_[0] - air_[0]);
        active_ = true;
        coupled_ = true;
        return true;
    }

    // Integrate the pipe at its own CFL cadence. Call at every solver substep;
    // small substeps accumulate until the acoustic CFL step is reached.
    void Advance(double dt) {
        if (!(dt > 0) || !std::isfinite(dt)) return;
        acc_ += dt;
        if (!active_) {
            if (acc_ > 0.002) acc_ = 0;
            return;
        }
        if (coupled_) {
            ClampCflToCell0();
            coupled_ = false;
        }
        for (int guard = 0; guard < 8; ++guard) {
            if (!(cfl_ > 0) || acc_ < cfl_) break;
            const double dtStep = std::min(acc_, cfl_);
            Step(dtStep);
            acc_ -= dtStep;
            if (acc_ < 1e-12) acc_ = 0;
        }
        if (acc_ > 0.01) acc_ = 0;
    }

    // True once pressure/velocity everywhere is indistinguishable from ambient.
    bool Settled() const {
        for (int i = 0; i < cells_; ++i) {
            const State s = Primitive(i);
            if (std::abs(s.p - kP0) > 5.0 || std::abs(s.u) > .02) return false;
        }
        return acc_ < 1e-9;
    }

private:
    static constexpr double kP0 = 101325.0, kT0 = 293.15;
    static constexpr double kGamma = 1.35, kGasR = 287.0;
    static constexpr double kCv = kGasR / (kGamma - 1.0);
    static constexpr double kCp = kCv + kGasR;
    static constexpr double kCfl = 0.45;
    static constexpr double kFriction = 0.012;
    static constexpr double kWallHeat = 18.0;
    static constexpr double kWallTemp = 460.0;

    State Primitive(int i) const {
        const double mass = std::max(m_[i], 1e-12);
        const double rho = mass / volume_[i];
        const double u = std::clamp(mom_[i] / mass, -600.0, 600.0);
        const double kinetic = 0.5 * mass * u * u;
        const double internal = std::max(e_[i] - kinetic, mass * kCv * 80.0);
        const double p = (kGamma - 1.0) * internal / volume_[i];
        const double t = p / (rho * kGasR);
        State s;
        s.rho = rho;
        s.u = u;
        s.p = p;
        s.t = t;
        s.c = std::sqrt(kGamma * p / rho);
        s.h = (kGamma / (kGamma - 1.0)) * p / rho + 0.5 * u * u;
        s.yAir = std::clamp(air_[i] / mass, 0.0, 1.0);
        s.yFuel = std::clamp(fuel_[i] / mass, 0.0, std::max(0.0, 1.0 - s.yAir));
        return s;
    }

    // Keep CFL conservative when cylinder coupling changes the first cell
    // between pipe steps; Step refreshes it from every cell.
    void ClampCflToCell0() {
        if (!(cfl_ > 0)) return;
        const double mass = std::max(m_[0], 1e-12);
        const double rho = mass / volume_[0];
        const double u = std::clamp(mom_[0] / mass, -600.0, 600.0);
        const double internal = std::max(e_[0] - 0.5 * mass * u * u,
                                         mass * kCv * 80.0);
        const double p = (kGamma - 1.0) * internal / volume_[0];
        const double c = std::sqrt(kGamma * p / rho);
        const double limit = kCfl * dx_ / std::max(50.0, std::abs(u) + c);
        cfl_ = std::min(cfl_, std::clamp(limit, 1e-7, 2e-3));
    }

    struct Flux { double m, mom, e, air, fuel; };
    static Flux Scale(const Flux& f, double a) {
        return {f.m * a, f.mom * a, f.e * a, f.air * a, f.fuel * a};
    }

    Flux Hll(const State& l, const State& r, const Flux& fl, const Flux& fr,
             double area) const {
        // Local Davis bounds: stable HLL wave speeds without an extra Roe
        // square root per face. The 1D pipe is resolved at dozens of cells,
        // where the added numerical diffusion is small relative to wall losses.
        const double sl = std::min(l.u - l.c, r.u - r.c);
        const double sr = std::max(l.u + l.c, r.u + r.c);
        if (sl >= 0) return Scale(fl, area);
        if (sr <= 0) return Scale(fr, area);
        const double inv = 1.0 / (sr - sl);
        const double ul[5] = {l.rho, l.rho * l.u, l.rho * l.h - l.p,
                              l.rho * l.yAir, l.rho * l.yFuel};
        const double ur[5] = {r.rho, r.rho * r.u, r.rho * r.h - r.p,
                              r.rho * r.yAir, r.rho * r.yFuel};
        const double ffl[5] = {fl.m, fl.mom, fl.e, fl.air, fl.fuel};
        const double ffr[5] = {fr.m, fr.mom, fr.e, fr.air, fr.fuel};
        const double factor = area * inv;
        return {
            (sr * ffl[0] - sl * ffr[0] + sl * sr * (ur[0] - ul[0])) * factor,
            (sr * ffl[1] - sl * ffr[1] + sl * sr * (ur[1] - ul[1])) * factor,
            (sr * ffl[2] - sl * ffr[2] + sl * sr * (ur[2] - ul[2])) * factor,
            (sr * ffl[3] - sl * ffr[3] + sl * sr * (ur[3] - ul[3])) * factor,
            (sr * ffl[4] - sl * ffr[4] + sl * sr * (ur[4] - ul[4])) * factor,
        };
    }

    void Step(double dt) {
        State pr[kMaxCells];
        Flux cellFlux[kMaxCells];
        double fastest = 50.0;
        for (int i = 0; i < cells_; ++i) {
            pr[i] = Primitive(i);
            fastest = std::max(fastest, std::abs(pr[i].u) + pr[i].c);
            const double m = pr[i].rho * pr[i].u;
            cellFlux[i] = {m, m * pr[i].u + pr[i].p, m * pr[i].h,
                           m * pr[i].yAir, m * pr[i].yFuel};
        }
        cfl_ = std::clamp(kCfl * dx_ / fastest, 1e-7, 2e-3);
        // Right ghost: ambient pressure with entropy/composition extrapolated
        // from the stinger. The open end may briefly inhale, but it draws back
        // its own exhaust rather than filling the chamber with room air.
        State rightGhost{};
        rightGhost.p = kP0;
        rightGhost.t = std::clamp(pr[cells_ - 1].t, 250.0, 1200.0);
        rightGhost.rho = kP0 / (kGasR * rightGhost.t);
        // Zero-gradient velocity: the end is open, so the gas leaves without
        // ramming into a stagnant reservoir. The pressure is fixed at ambient.
        rightGhost.u = std::clamp(pr[cells_ - 1].u, -600.0, 600.0);
        rightGhost.c = std::sqrt(kGamma * kP0 / rightGhost.rho);
        rightGhost.h = (kGamma / (kGamma - 1.0)) * kP0 / rightGhost.rho +
                       0.5 * rightGhost.u * rightGhost.u;
        rightGhost.yAir = pr[cells_ - 1].yAir;
        rightGhost.yFuel = pr[cells_ - 1].yFuel;
        const double mg = rightGhost.rho * rightGhost.u;
        const Flux ghostFlux{mg, mg * rightGhost.u + rightGhost.p, mg * rightGhost.h,
                             mg * rightGhost.yAir, mg * rightGhost.yFuel};
        Flux faces[kMaxCells + 1];
        // Left boundary is the closed port wall behind cell 0: zero mass flux
        // and pressure carries the force. The orifice exchange is applied
        // separately by the cylinder between pipe steps.
        faces[0] = {0.0, areaFace_[0] * pr[0].p, 0.0, 0.0, 0.0};
        for (int j = 1; j < cells_; ++j)
            faces[j] = Hll(pr[j - 1], pr[j], cellFlux[j - 1], cellFlux[j],
                           areaFace_[j]);
        faces[cells_] = Hll(pr[cells_ - 1], rightGhost, cellFlux[cells_ - 1],
                            ghostFlux, areaFace_[cells_]);

        for (int i = 0; i < cells_; ++i) {
            const Flux& fl = faces[i];
            const Flux& fr = faces[i + 1];
            double mass = m_[i] + dt * (fl.m - fr.m);
            double mom = mom_[i] + dt * (fl.mom - fr.mom +
                                         pr[i].p * (areaFace_[i + 1] - areaFace_[i]));
            double energy = e_[i] + dt * (fl.e - fr.e);
            double air = air_[i] + dt * (fl.air - fr.air);
            double fuel = fuel_[i] + dt * (fl.fuel - fr.fuel);

            // Distributed wall shear and heat loss. The pipe walls are cooler
            // than blowdown gas; cold starting gas is not heated by a hot wall.
            const double speed = pr[i].u;
            const double wallArea = perimeter_[i] * dx_;
            const double shear = 0.5 * kFriction * pr[i].rho * speed * std::abs(speed) * wallArea;
            const double heat = std::max(0.0, pr[i].t - kWallTemp) * kWallHeat * wallArea;
            mom -= dt * shear;
            energy -= dt * heat;

            if (!(mass > 1e-12) || !std::isfinite(mass)) {
                const double rho0 = kP0 / (kGasR * kT0);
                mass = rho0 * volume_[i];
                mom = 0;
                energy = mass * kCv * kT0;
                air = mass;
                fuel = 0;
            }
            const double u = std::clamp(mom / mass, -600.0, 600.0);
            mom = u * mass;
            const double kinetic = 0.5 * mass * u * u;
            const double floorE = mass * kCv * 100.0 + kinetic;
            const double ceilE = mass * kCv * 3000.0 + kinetic;
            if (!std::isfinite(energy)) energy = floorE;
            energy = std::clamp(energy, floorE, ceilE);
            if (!std::isfinite(air)) air = 0;
            if (!std::isfinite(fuel)) fuel = 0;
            air = std::clamp(air, 0.0, mass);
            fuel = std::clamp(fuel, 0.0, mass - air);
            m_[i] = mass;
            mom_[i] = mom;
            e_[i] = energy;
            air_[i] = air;
            fuel_[i] = fuel;
        }
    }

    Geometry geometry_{};
    int cells_ = 0;
    double dx_ = 0, acc_ = 0, cfl_ = 0;
    bool active_ = false, coupled_ = false;
    double x_[6]{};
    double areaFace_[kMaxCells + 1]{};
    double diameter_[kMaxCells + 1]{};
    double areaCell_[kMaxCells]{};
    double volume_[kMaxCells]{};
    double perimeter_[kMaxCells]{};
    double m_[kMaxCells]{}, mom_[kMaxCells]{}, e_[kMaxCells]{};
    double air_[kMaxCells]{}, fuel_[kMaxCells]{};
};

} // namespace engine
