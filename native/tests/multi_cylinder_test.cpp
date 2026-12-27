// g++ -std=c++17 -O3 -Inative native/tests/multi_cylinder_test.cpp native/engine/core/{cold_start,engine_audio}.cpp -o /tmp/cw-multi-test
// /tmp/cw-multi-test
#include "engine/core/cold_start.h"
#include "engine/core/engine_audio.h"
#include "engine/core/geometry_2t.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using engine::ColdStart;
using engine::CylinderDisplay;
using engine::EngineAudio;
using engine::EngineConfig;
using engine::EngineTune;
using engine::RunState;

namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double deg = pi / 180.0;
constexpr double kTick = 0.0005;

double wrap2pi(double a) {
    a = std::fmod(a, 2 * pi);
    return a < 0 ? a + 2 * pi : a;
}

CylinderDisplay displayOf(const ColdStart& s, int slot) { return s.DisplayAt(slot); }

bool sameDisplay(const CylinderDisplay& a, const CylinderDisplay& b) {
    return a.angleDeg == b.angleDeg && a.pressureBar == b.pressureBar &&
           a.caseBar == b.caseBar && a.temperatureK == b.temperatureK &&
           a.volumeCc == b.volumeCc && a.caseCc == b.caseCc &&
           a.reedMm == b.reedMm && a.reedFlow == b.reedFlow &&
           a.transferFlow == b.transferFlow && a.exhaustFlow == b.exhaustFlow &&
           a.spark == b.spark && a.burn == b.burn && a.burnProgress == b.burnProgress;
}

EngineConfig countConfig(int n, bool custom = false) {
    EngineConfig c;
    c.cylinders = n;
    if (custom) {
        c.bore = 52;
        c.stroke = 52;
        c.rod = 104;
        c.compression = 11;
        c.exhaustTiming = 100;
        c.transferTiming = 124;
        c.reedLift = 4;
    }
    return c;
}

void construction() {
    const int clamped = [](int n) { return EngineConfig{54, 54.5, 105, 11.853656254212979,
                                                        95, 118, 4, n}.Clamped().cylinders; }(0);
    assert(clamped == 1);
    const EngineConfig five{54, 54.5, 105, 11.853656254212979, 95, 118, 4, 9};
    assert(five.Clamped().cylinders == 5);

    for (int n = 1; n <= ColdStart::kMaxCylinders; ++n) {
        ColdStart s(1, countConfig(n));
        const auto g = MakeGeometry2T(countConfig(n));
        assert(s.CylinderCount() == n);
        assert(s.FocusCylinder() == 0);
        assert(std::abs(s.TotalDisplacementCc() - g.displacementCc * n) < 1e-9);
        assert(std::abs(s.inertia - .0145 * n) < 1e-12);
        assert(std::abs(s.dryFriction - 1.55 * n) < 1e-12);
        assert(std::abs(s.viscousFriction - .0015 * n) < 1e-12);
        const auto t = s.Telemetry();
        assert(t.engineId == 1 && t.cycleDeg == 360);
        assert(t.cylinders == n && t.focusCylinder == 0);
        const double spacing = 2 * pi / n;
        for (int i = 0; i < n; ++i) {
            const auto d = displayOf(s, i);
            const double local = i * spacing;
            assert(std::abs(wrap2pi(s.LocalAngleFor(i) - local)) < 1e-12);
            assert(std::abs(d.angleDeg - local / deg) < 1e-4);
            assert(std::abs(d.volumeCc - g.Volume(local) * 1e6) < 1e-9);
            assert(std::abs(d.caseCc - g.CaseVolume(local) * 1e6) < 1e-9);
            assert(std::abs(d.pressureBar - 1.01325) < 1e-9);
            assert(std::abs(d.caseBar - 1.01325) < 1e-9);
            assert(std::isfinite(d.temperatureK) && d.temperatureK > 280 && d.temperatureK < 310);
            assert(d.reedMm == 0 && d.reedFlow == 0);
            assert(d.transferFlow == 0 && d.exhaustFlow == 0);
            assert(d.spark == 0 && d.burn == 0 && d.burnProgress == 0);
        }
        // Focus is clamped to a live slot and changes only local readouts.
        s.SetFocusCylinder(n + 5);
        assert(s.FocusCylinder() == n - 1);
        assert(s.Telemetry().focusCylinder == n - 1);
        s.SetFocusCylinder(-3);
        assert(s.FocusCylinder() == 0);
        // A four-stroke ignores inline cylinder selection.
        ColdStart four;
        four.SetFocusCylinder(3);
        assert(four.FocusCylinder() == 0 && four.CylinderCount() == 1);
        assert(four.TotalDisplacementCc() == 0);
    }
}

void portTiming() {
    const auto stock = MakeGeometry2T(EngineConfig{});
    double tr = 0, ex = 0;
    stock.PortAreas(94.9 * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);
    stock.PortAreas(95.1 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    stock.PortAreas(117.9 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    stock.PortAreas(118.1 * deg, &tr, &ex);
    assert(ex > 0 && tr > 0);
    stock.PortAreas(241.9 * deg, &tr, &ex);
    assert(ex > 0 && tr > 0);
    stock.PortAreas(242.1 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    stock.PortAreas(264.9 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    stock.PortAreas(265.1 * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);

    const auto custom = MakeGeometry2T(countConfig(4, true));
    custom.PortAreas(99.9 * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);
    custom.PortAreas(100.1 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    custom.PortAreas(123.9 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    custom.PortAreas(124.1 * deg, &tr, &ex);
    assert(ex > 0 && tr > 0);
    custom.PortAreas(235.9 * deg, &tr, &ex);
    assert(ex > 0 && tr > 0);
    custom.PortAreas(236.1 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    custom.PortAreas(259.9 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    custom.PortAreas(260.1 * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);

    // Each inline cylinder starts at its own crank phase and reports its real
    // local volume and port area through the focused telemetry.
    for (int n : {2, 3, 4, 5}) {
        ColdStart s(1, countConfig(n, true));
        for (int i = 0; i < n; ++i) {
            s.SetFocusCylinder(i);
            const auto t = s.Telemetry();
            const double local = s.LocalAngleFor(i);
            double trArea = 0, exArea = 0;
            custom.PortAreas(local, &trArea, &exArea);
            assert(std::abs(t.exhaustAreaMm2 - exArea) < 1e-9);
            assert(std::abs(t.transferAreaMm2 - trArea) < 1e-9);
            assert(std::abs(t.volumeCc - custom.Volume(local) * 1e6) < 1e-9);
            assert(std::abs(t.caseCc - custom.CaseVolume(local) * 1e6) < 1e-9);
            assert(t.cylinders == n && t.focusCylinder == i);
            assert(std::abs(t.boreMm - 52) < 1e-12);
            assert(std::abs(t.exhaustTiming - 100) < 1e-12);
            assert(std::abs(t.transferTiming - 124) < 1e-12);
            assert(t.configCustom);
        }
    }
}

struct RunStats {
    double meanRpm = 0, torque = 0, power = 0, bmep = 0, ve = 0, fuel = 0;
    int fires = 0, misses = 0;
    int readyTicks = 0, runningAt = -1;
    double maxPressure = 0, minPressure = 1e9, maxTemperature = 0;
    std::array<double, 145> trace{};
    bool traceReady = false;
};

RunStats runLoaded(int n, double seconds, double brake) {
    ColdStart s(1, countConfig(n));
    s.SetRpm(1200);
    RunStats out;
    const int ticks = int(std::lround(seconds / kTick));
    bool braked = false;
    double torqueSum = 0, powerSum = 0, bmepSum = 0, veSum = 0, fuelSum = 0;
    int collectAt = int(1.0 / kTick);
    for (int tick = 0; tick < ticks; ++tick) {
        // Let the flare settle before applying load: the coupled pipe and
        // governor need about two seconds to establish a warm idle charge.
        if (!braked && tick >= int(2.5 / kTick) && s.State() == RunState::Running) {
            s.SetBrake(brake);
            braked = true;
        }
        s.Advance(kTick);
        const auto t = s.Telemetry();
        if (s.State() == RunState::Running && out.runningAt < 0) out.runningAt = tick;
        if (t.dynoReady && braked && tick >= collectAt) {
            ++out.readyTicks;
            torqueSum += t.torqueNm;
            powerSum += t.powerKw;
            bmepSum += t.bmepBar;
            veSum += t.vePct;
            fuelSum += t.fuelGph;
        }
        const double p = t.pressureBar;
        assert(std::isfinite(p) && std::isfinite(t.caseBar));
        assert(std::isfinite(t.temperatureK) && std::isfinite(t.volumeCc));
        assert(p > 0.05 && p < 150 && t.caseBar > 0.05 && t.caseBar < 12);
        assert(std::isfinite(s.Omega()) && s.Omega() >= 0);
        out.maxPressure = std::max(out.maxPressure, p);
        out.minPressure = std::min(out.minPressure, p);
        out.maxTemperature = std::max(out.maxTemperature, t.temperatureK);
        out.fires = t.fires;
        out.misses = t.misses;
        if (t.traceReady) {
            out.trace = t.pressureTrace;
            out.traceReady = true;
        }
    }
    const auto t = s.Telemetry();
    out.meanRpm = t.meanRpm;
    if (out.readyTicks > 0) {
        out.torque = torqueSum / out.readyTicks;
        out.power = powerSum / out.readyTicks;
        out.bmep = bmepSum / out.readyTicks;
        out.ve = veSum / out.readyTicks;
        out.fuel = fuelSum / out.readyTicks;
    }
    assert(s.State() == RunState::Running);
    return out;
}

void runningPhases() {
    for (int n = 1; n <= ColdStart::kMaxCylinders; ++n) {
        ColdStart s(1, countConfig(n));
        const auto g = MakeGeometry2T(countConfig(n));
        s.SetRpm(1200);
        const double spacing = 2 * pi / n;
        std::array<double, ColdStart::kMaxCylinders> peak{};
        std::array<bool, ColdStart::kMaxCylinders> sawBurn{};
        int started = -1;
        const int ticks = int(8.0 / kTick);
        for (int tick = 0; tick < ticks; ++tick) {
            s.Advance(kTick);
            if (s.State() == RunState::Running && started < 0) started = tick;
            assert(s.State() != RunState::Failed);
            const double base = s.LocalAngleFor(0);
            for (int i = 0; i < n; ++i) {
                const double local = s.LocalAngleFor(i);
                const double expected = wrap2pi(base + i * spacing);
                double error = std::abs(local - expected);
                error = std::min(error, 2 * pi - error);
                assert(error < 1e-9);
                const auto d = displayOf(s, i);
                assert(std::isfinite(d.pressureBar) && d.pressureBar > 0.05 && d.pressureBar < 150);
                assert(std::isfinite(d.caseBar) && d.caseBar > 0.05 && d.caseBar < 12);
                assert(std::isfinite(d.temperatureK) && d.temperatureK > 150 && d.temperatureK < 5000);
                assert(std::abs(d.volumeCc - g.Volume(local) * 1e6) < 1e-6);
                assert(std::abs(d.caseCc - g.CaseVolume(local) * 1e6) < 1e-6);
                double trArea = 0, exArea = 0;
                g.PortAreas(local, &trArea, &exArea);
                if (trArea == 0) assert(d.transferFlow == 0);
                if (exArea == 0) assert(d.exhaustFlow == 0);
                if (d.reedMm <= 1e-9) assert(d.reedFlow == 0);
                assert(d.spark >= 0 && d.spark <= 1);
                assert(d.burn >= 0 && d.burn <= 1);
                assert(d.burnProgress >= 0 && d.burnProgress <= 1);
                peak[i] = std::max(peak[i], d.pressureBar);
                sawBurn[i] |= d.burn > 0;
            }
        }
        assert(started >= 0 && started < int(4.0 / kTick));
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Running);
        assert(std::abs(t.meanRpm - 1200) < 250);
        assert(t.fires > 0);
        // Every cylinder fired on its own phase and built real pressure.
        for (int i = 0; i < n; ++i) {
            assert(sawBurn[i]);
            assert(peak[i] > 4.0);
            assert(s.HealthAt(i).wear >= 0 && s.HealthAt(i).wear < .5);
            s.SetFocusCylinder(i);
            const auto local = s.Telemetry();
            assert(local.focusCylinder == i);
            assert(local.traceReady);
            assert(std::abs(local.pressureBar - displayOf(s, i).pressureBar) < 1e-9);
            for (double q : local.pressureTrace) assert(std::isfinite(q) && q > 0 && q < 150);
            const auto ct = s.CaseTrace();
            for (double q : ct) assert(std::isfinite(q) && q > 0 && q < 12);
        }
        std::printf("N=%d: first running at %.3fs, fires=%d, mean %.0f rpm, peaks", n,
                    started * kTick, t.fires, t.meanRpm);
        for (int i = 0; i < n; ++i) std::printf(" %.1f", peak[i]);
        std::printf("\n");
    }
}

void focusIsReadOnly() {
    const int n = 5;
    ColdStart a(1, countConfig(n)), b(1, countConfig(n));
    a.SetFocusCylinder(0);
    b.SetFocusCylinder(3);
    a.SetRpm(1200);
    b.SetRpm(1200);
    bool differingReadouts = false;
    for (int tick = 0; tick < int(6.0 / kTick); ++tick) {
        // Same throttle schedule on both engines, independent of focus.
        if (tick == int(2.5 / kTick)) {
            a.SetThrottle(.65);
            b.SetThrottle(.65);
        }
        if (tick == int(4.0 / kTick)) {
            a.SetThrottle(0);
            b.SetThrottle(0);
        }
        a.Advance(kTick);
        b.Advance(kTick);
        assert(a.Omega() == b.Omega());
        assert(a.Angle() == b.Angle());
        assert(a.State() == b.State());
        for (int i = 0; i < n; ++i) {
            assert(sameDisplay(displayOf(a, i), displayOf(b, i)));
            const auto ha = a.HealthAt(i), hb = b.HealthAt(i);
            assert(ha.wear == hb.wear && ha.fouling == hb.fouling && ha.knocks == hb.knocks &&
                   ha.knockDamage == hb.knockDamage && ha.overRevDamage == hb.overRevDamage &&
                   ha.heatDamage == hb.heatDamage);
        }
        const auto ta = a.Telemetry(), tb = b.Telemetry();
        assert(ta.meanRpm == tb.meanRpm && ta.fires == tb.fires && ta.misses == tb.misses);
        assert(ta.torqueNm == tb.torqueNm && ta.powerKw == tb.powerKw);
        assert(ta.bmepBar == tb.bmepBar && ta.vePct == tb.vePct && ta.fuelGph == tb.fuelGph);
        assert(ta.egtK == tb.egtK && ta.lambda == tb.lambda);
        assert(ta.headTempK != tb.headTempK || ta.pressureBar != tb.pressureBar ||
               !ta.traceReady || ta.pressureTrace != tb.pressureTrace);
        differingReadouts |= ta.pressureBar != tb.pressureBar || ta.pressureTrace != tb.pressureTrace;
        assert(ta.cylinders == tb.cylinders && ta.cylinders == n);
        assert(ta.focusCylinder == 0 && tb.focusCylinder == 3);
    }
    assert(differingReadouts);
    assert(a.State() == b.State());
    // Focus switching after a run returns the selected cylinder's stored trace,
    // while the shaft state and all cylinders stay untouched.
    const double angle = a.Angle(), omega = a.Omega();
    const auto before = displayOf(a, 2);
    a.SetFocusCylinder(2);
    assert(a.Angle() == angle && a.Omega() == omega);
    assert(sameDisplay(displayOf(a, 2), before));
    const auto switched = a.Telemetry();
    assert(switched.focusCylinder == 2);
    assert(switched.traceReady);
    assert(std::abs(switched.pressureBar - before.pressureBar) < 1e-9);
    std::printf("focus independent: C1 %.3f bar, C4 %.3f bar before switch\n",
                b.Telemetry().pressureBar, a.Telemetry().pressureBar);
}

void torqueScaling() {
    std::array<RunStats, 6> stats;
    for (int n = 1; n <= 5; ++n) {
        // Each added cylinder carries its own 2 N m share of the same shaft
        // brake, so the summed gas torque must supply every cylinder's share
        // and friction rather than reusing one cylinder's torque.
        stats[n] = runLoaded(n, 10.0, 2.0 * n);
        std::printf("N=%d: %.0f rpm, torque %.3f Nm, power %.3f kW, BMEP %.3f bar, VE %.1f%%, fuel %.2f g/h\n",
                    n, stats[n].meanRpm, stats[n].torque, stats[n].power, stats[n].bmep,
                    stats[n].ve, stats[n].fuel);
        assert(stats[n].readyTicks > 100);
        assert(stats[n].torque > 0 && stats[n].power > 0 && stats[n].bmep > 0);
        assert(stats[n].fuel > 0 && stats[n].ve > 0);
        assert(stats[n].meanRpm > 500 && stats[n].meanRpm < 1000);
        if (n > 1) {
            assert(stats[n].torque > stats[n - 1].torque);
            assert(stats[n].power > stats[n - 1].power);
        }
    }
    // One shaft carries every cylinder; the same per-cylinder load scales the
    // measured output nearly linearly with N. BMEP and delivery ratio use the
    // total displacement, so they stay in the same physical range.
    for (int n = 1; n <= 5; ++n) {
        const double expected = stats[1].torque * n;
        assert(stats[n].torque > expected * 0.9 && stats[n].torque < expected * 1.1);
        assert(stats[n].bmep > 0.4 && stats[n].bmep < 3);
        assert(stats[n].ve > 1 && stats[n].ve < 100);
    }
}

void coastStallRestart() {
    for (int n : {2, 4, 5}) {
        ColdStart s(1, countConfig(n));
        s.SetRpm(1200);
        for (int i = 0; i < int(5.0 / kTick); ++i) s.Advance(kTick);
        assert(s.State() == RunState::Running);
        const double runningRpm = s.ActualRpm();
        s.SetRpm(0);
        assert(s.State() == RunState::Coasting);
        double previous = s.Omega();
        int ticks = 0;
        double least = previous;
        while (s.State() == RunState::Coasting && ticks < int(25.0 / kTick)) {
            s.Advance(kTick);
            ++ticks;
            assert(std::isfinite(s.Omega()) && std::abs(s.Omega()) < 1000);
            assert(s.State() != RunState::Running && s.State() != RunState::Failed);
            least = std::min(least, s.Omega());
            previous = s.Omega();
        }
        (void)previous;
        assert(s.State() == RunState::Stopped && s.Omega() == 0);
        assert(ticks < int(25.0 / kTick));
        assert(least > -80);
        const double rest = s.Angle();
        s.Advance(1.0);
        assert(s.State() == RunState::Stopped && s.Angle() == rest && s.Omega() == 0);
        // Restart after coasting uses the starter and catches again.
        s.SetRpm(1200);
        assert(s.State() == RunState::Cranking);
        for (int i = 0; i < int(5.0 / kTick); ++i) s.Advance(kTick);
        assert(s.State() == RunState::Running);
        assert(s.Telemetry().fires > 0);
        std::printf("N=%d coast: %.0f rpm to rest in %.2fs, restarted at %.0f rpm\n",
                    n, runningRpm, ticks * kTick, s.ActualRpm());
    }

    // Closing the idle screw fully starves a running inline engine; the
    // starter restarts it once the idle opening is restored.
    for (int n : {2, 4}) {
        ColdStart s(1, countConfig(n));
        s.SetIdle(true, .5);
        s.SetRpm(1200);
        for (int i = 0; i < int(8.0 / kTick) && s.State() != RunState::Running; ++i) s.Advance(kTick);
        assert(s.State() == RunState::Running);
        const double runningRpm = s.ActualRpm();
        s.SetIdle(true, -1);
        assert(s.Telemetry().idleScrew == 0);
        int ticks = 0;
        while (s.State() == RunState::Running && ticks < int(10.0 / kTick)) {
            s.Advance(kTick);
            ++ticks;
            if (s.State() == RunState::Running) {
                assert(std::isfinite(s.Omega()) && s.Omega() >= 0);
            }
        }
        assert(s.State() == RunState::Failed);
        assert(s.Telemetry().reason == 10);
        assert(s.Omega() == 0);
        assert(s.Telemetry().currentAmps == 0); // starter is not powering a failed engine
        const double stalledAngle = s.Angle();
        s.SetIdle(true, .5);
        s.Advance(.2);
        assert(s.State() == RunState::Failed && s.Angle() == stalledAngle && s.Omega() == 0);
        s.SetRpm(1200);
        assert(s.State() == RunState::Cranking);
        for (int i = 0; i < int(8.0 / kTick) && s.State() != RunState::Running; ++i) s.Advance(kTick);
        assert(s.State() == RunState::Running);
        // A stalled crankcase restarts rich; let residual charge flush before
        // requiring a clean last spark.
        for (int i = 0; i < 20 && s.Telemetry().reason != 0; ++i) s.Advance(.05);
        const auto t = s.Telemetry();
        assert(t.reason == 0 && t.fires > 0);
        std::printf("N=%d stall: reason 10 after %.2fs from %.0f rpm, restart %.0f rpm\n",
                    n, ticks * kTick, runningRpm, s.ActualRpm());
    }
}

void healthPerCylinder() {
    ColdStart s(1, countConfig(4));
    s.SetCylinderHealth(1, .42, .17, 6, .21, .08, .05);
    for (int i = 0; i < 4; ++i) {
        const auto h = s.HealthAt(i);
        if (i == 1) {
            assert(std::abs(h.wear - .42) < 1e-12 && std::abs(h.fouling - .17) < 1e-12);
            assert(h.knocks == 6 && std::abs(h.knockDamage - .21) < 1e-12);
            assert(std::abs(h.overRevDamage - .08) < 1e-12);
            assert(std::abs(h.heatDamage - .05) < 1e-12);
        } else {
            assert(h.wear == 0 && h.fouling == 0 && h.knocks == 0 && h.knockDamage == 0 &&
                   h.overRevDamage == 0 && h.heatDamage == 0);
        }
    }
    s.SetFocusCylinder(1);
    auto t = s.Telemetry();
    assert(std::abs(t.wear - .42) < 1e-12 && t.knocks == 6);
    s.SetFocusCylinder(0);
    t = s.Telemetry();
    assert(t.wear == 0 && t.knocks == 0);
    // Legacy whole-engine health applies to every live cylinder.
    s.SetHealth(.3, .2, 2, .1, .04, .03);
    for (int i = 0; i < 4; ++i) assert(std::abs(s.HealthAt(i).wear - .3) < 1e-12);
    s.SetCylinderHealth(3, .9, .8, 11, .7, .5, .6);
    // Cold reset preserves each slot; rebuild clears all of them.
    s.ResetCold();
    assert(std::abs(s.HealthAt(0).wear - .3) < 1e-12);
    assert(std::abs(s.HealthAt(3).wear - .9) < 1e-12 && s.HealthAt(3).knocks == 11);
    s.Rebuild();
    for (int i = 0; i < 4; ++i) {
        const auto h = s.HealthAt(i);
        assert(h.wear == 0 && h.fouling == 0 && h.knocks == 0 && h.knockDamage == 0 &&
               h.overRevDamage == 0 && h.heatDamage == 0);
    }
    assert(s.CylinderCount() == 4);
}

struct BurnMonitor final : engine::AudioSink {
    ColdStart* sim = nullptr;
    int ticks = 0, starts = 0;
    bool burning = false;
    double lastStartAngle = -1;
    std::vector<double> spacingDeg;
    void Push(const engine::AudioSource& a, float scale) noexcept override {
        assert(scale == 1.f);
        assert(std::isfinite(a.omega) && std::isfinite(a.pressure) && a.pressure > 0);
        assert(a.heat >= 0 && a.intake >= -1e9f && a.exhaust >= -1e9f);
        ++ticks;
        if (a.heat > 0 && !burning) {
            const double angle = sim->Angle() / deg;
            if (lastStartAngle >= 0) {
                double gap = angle - lastStartAngle;
                while (gap < 0) gap += 360;
                spacingDeg.push_back(gap);
            }
            lastStartAngle = angle;
            ++starts;
        }
        burning = a.heat > 0;
    }
};

void audio() {
    for (int n : {1, 2, 5}) {
        ColdStart s(1, countConfig(n));
        BurnMonitor monitor;
        monitor.sim = &s;
        s.SetRpm(1200);
        // Run in; the first ticks contain starter transients, not steady firing.
        for (int i = 0; i < int(1.5 / kTick); ++i) s.Advance(kTick);
        assert(s.State() == RunState::Running);
        monitor = {};
        monitor.sim = &s;
        for (int i = 0; i < int(2.0 / kTick); ++i) s.Advance(kTick, &monitor);
        assert(monitor.ticks == int(2.0 / kTick));
        assert(monitor.starts >= 2 * n);
        // Actual burn onsets from the mixed tick stream are evenly phased.
        const double expected = 360.0 / n;
        double sum = 0;
        int counted = 0;
        for (size_t i = 0; i < monitor.spacingDeg.size(); ++i) {
            const double gap = monitor.spacingDeg[i];
            // Ignore a misfire or a tick straddling a phase edge; the median
            // spacing is the real firing interval.
            assert(gap > 0 && gap < 360);
            if (std::abs(gap - expected) < 25) {
                sum += gap;
                ++counted;
            }
        }
        assert(counted > int(monitor.spacingDeg.size() / 2));
        const double mean = sum / counted;
        assert(std::abs(mean - expected) < 8);
        std::printf("audio N=%d: %d ticks, %d burn onsets, mean spacing %.1f deg (expected %.1f)\n",
                    n, monitor.ticks, monitor.starts, mean, expected);

        // The mixed event stream drives the real synth within limits and can
        // be rendered offline without clicks, NaNs or clipping.
        EngineAudio out;
        out.Configure(48000);
        ColdStart a(1, countConfig(n));
        a.SetRpm(1200);
        for (int i = 0; i < 48000; ++i) {
            a.Advance(1.0 / 48000.0, &out);
            if (i % 480 == 0) {
                float pcm[480];
                out.Render(pcm, 480);
                for (float v : pcm) {
                    assert(std::isfinite(v));
                    assert(std::abs(v) <= .86f);
                }
            }
        }
        float block[480];
        double energy = 0;
        for (int b = 0; b < 20; ++b) {
            out.Render(block, 480);
            for (float v : block) {
                assert(std::isfinite(v) && std::abs(v) <= .86f);
                energy += v * v;
            }
        }
        const double rms = std::sqrt(energy / (20 * 480));
        assert(rms > .005 && rms < .86);
        std::printf("audio N=%d: rendered RMS %.4f\n", n, rms);
    }
}

void determinismAndCost() {
    // Equal simulated time steps produce identical physics regardless of how
    // render/capture work is interleaved. ColdStart itself has no renderer.
    ColdStart a(1, countConfig(5)), b(1, countConfig(5));
    a.SetRpm(1200);
    b.SetRpm(1200);
    a.Advance(2.0);
    b.Advance(2.0);
    assert(a.State() == b.State() && a.Angle() == b.Angle() && a.Omega() == b.Omega());
    for (int i = 0; i < 5; ++i) assert(sameDisplay(displayOf(a, i), displayOf(b, i)));
    const auto ta = a.Telemetry(), tb = b.Telemetry();
    assert(ta.fires == tb.fires && ta.meanRpm == tb.meanRpm && ta.torqueNm == tb.torqueNm);
    assert(ta.pressureTrace == tb.pressureTrace);

    // A single simulation advanced in different fixed-tick groupings stays
    // deterministic; the five-cylinder solve is not specialized for one rate.
    ColdStart c(1, countConfig(5)), d(1, countConfig(5));
    c.SetRpm(1200);
    d.SetRpm(1200);
    for (int i = 0; i < 200; ++i) c.Advance(0.01);
    for (int i = 0; i < 400; ++i) d.Advance(0.005);
    assert(c.State() == d.State());
    assert(std::abs(c.Angle() - d.Angle()) < 1e-9);
    assert(std::abs(c.Omega() - d.Omega()) < 1e-9);
    assert(c.Telemetry().fires == d.Telemetry().fires);

    // Measure a complete five-cylinder simulation and mixed audio render. These
    // are generous sanity gates for CI/ASan hosts; the printed numbers are the
    // useful figures for the ARM64 profile.
    ColdStart bench(1, countConfig(5));
    EngineAudio audioOut;
    audioOut.Configure(48000);
    bench.SetRpm(1200);
    const int ticks = int(10.0 / kTick); // 10 s simulated
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < ticks; ++i) bench.Advance(kTick);
    const double simSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    assert(bench.State() == RunState::Running);
    assert(bench.Telemetry().fires > 0);
    std::printf("5-cylinder simulation: 10.0 s in %.3f s wall (%.1fx real time), %d ticks, %d fires\n",
                simSeconds, 10.0 / std::max(simSeconds, 1e-9), ticks, bench.Telemetry().fires);
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
    constexpr double kSimCostLimit = 30.0, kAudioCostLimit = 20.0;
#else
    constexpr double kSimCostLimit = 5.0, kAudioCostLimit = 5.0;
#endif
    assert(simSeconds < kSimCostLimit);

    ColdStart audioBench(1, countConfig(5));
    audioBench.SetRpm(1200);
    const auto audioStart = std::chrono::steady_clock::now();
    for (int i = 0; i < int(5.0 / kTick); ++i) audioBench.Advance(kTick, &audioOut);
    std::vector<float> pcm(48000 * 5);
    audioOut.Render(pcm.data(), int(pcm.size()));
    const double audioSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - audioStart).count();
    for (float v : pcm) assert(std::isfinite(v) && std::abs(v) <= .86f);
    std::printf("5-cylinder audio: 5.0 s simulated + 5.0 s PCM in %.3f s wall (%.1fx real time)\n",
                audioSeconds, 5.0 / std::max(audioSeconds, 1e-9));
    assert(audioSeconds < kAudioCostLimit);
}
} // namespace

int main() {
    static_assert(sizeof(ColdStart) < 64 * 1024);
    construction();
    portTiming();
    runningPhases();
    focusIsReadOnly();
    torqueScaling();
    coastStallRestart();
    healthPerCylinder();
    audio();
    determinismAndCost();
    std::puts("multi-cylinder tests passed");
}
