// g++ -std=c++17 -O3 -Inative native/tests/two_stroke_test.cpp native/engine/core/cold_start.cpp -o /tmp/cw-2t-test
// /tmp/cw-2t-test
#include "engine/core/cold_start.h"
#include "engine/core/geometry_2t.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

using engine::ColdStart;
using engine::RunState;
namespace rd = engine::reed;
constexpr double pi = 3.14159265358979323846;
constexpr double deg = pi / 180.0;

static double D(double mm) { return mm * 0.001; }

static void geometry() {
    assert(std::abs(rd::bore - 54.0) < 1e-12 && std::abs(rd::stroke - 54.5) < 1e-12);
    assert(std::abs(rd::radius * 2 - rd::stroke) < 1e-12 && rd::rod == 105.0);
    const double displacement = pi * D(rd::bore) * D(rd::bore) / 4 * D(rd::stroke) * 1e6;
    assert(std::abs(rd::displacementCc - displacement) < 1e-9);
    const double vTdc = ColdStart::VolumeFor(1, 0) * 1e6;
    const double vBdc = ColdStart::VolumeFor(1, pi) * 1e6;
    assert(std::abs(vTdc - rd::clearanceCc) < 1e-9);
    assert(std::abs(vBdc - vTdc - displacement) < 1e-9);
    assert(std::abs(rd::compression - vBdc / vTdc) < 1e-9);
    // Exhaust closes at 265°: trapped volume is V(265°), not V(360°).
    const double trapped = ColdStart::VolumeFor(1, 265 * deg) / ColdStart::VolumeFor(1, 0);
    assert(std::abs(rd::trappedCompression - trapped) < 1e-9);
    assert(rd::trappedCompression > 7.0 && rd::trappedCompression < 8.0);
    // Crankcase volume shrinks by the same swept volume.
    for (double a = 0; a <= 2 * pi + 1e-9; a += 0.13) {
        const double sum = ColdStart::VolumeFor(1, a) + ColdStart::CaseVolume(a);
        assert(std::abs(sum - (rd::clearanceCc * 1e-6 + rd::caseMinCc * 1e-6 +
                               pi * D(rd::bore) * D(rd::bore) / 4 * D(rd::stroke))) < 1e-9);
    }
    assert(std::abs(ColdStart::CaseVolume(0) * 1e6 -
                    (rd::caseMinCc + rd::displacementCc)) < 1e-6);
    assert(std::abs(ColdStart::CaseVolume(pi) * 1e6 - rd::caseMinCc) < 1e-9);
    // Port roofs sit at the stated timings and close symmetrically.
    double tr0 = 0, ex0 = 0, tr = 0, ex = 0;
    ColdStart::PortAreas(1, 0, &tr0, &ex0);
    assert(tr0 == 0 && ex0 == 0);
    ColdStart::PortAreas(1, 94.9 * deg, &tr, &ex);
    assert(ex == 0);
    ColdStart::PortAreas(1, 95.1 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    ColdStart::PortAreas(1, 117.9 * deg, &tr, &ex);
    assert(tr == 0 && ex > 0);
    ColdStart::PortAreas(1, 118.1 * deg, &tr, &ex);
    assert(tr > 0);
    double trBdc, exBdc;
    ColdStart::PortAreas(1, pi, &trBdc, &exBdc);
    const double crownBdc = rd::crownY - rd::stroke;
    assert(crownBdc > rd::portBottomY);
    assert(std::abs(exBdc - rd::exhaustWidth *
                    (rd::exhaustRoofY - crownBdc)) < 1e-9);
    assert(std::abs(trBdc - 2 * rd::transferWidth *
                    (rd::transferRoofY - crownBdc)) < 1e-9);
    ColdStart::PortAreas(1, 264.9 * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    ColdStart::PortAreas(1, 265.1 * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);
    ColdStart::PortAreas(1, 241.9 * deg, &tr, &ex);
    assert(tr > 0);
    ColdStart::PortAreas(1, 242.1 * deg, &tr, &ex);
    assert(tr == 0);
    // Geometry landmarks follow the recovery used by the solver.
    assert(std::abs((rd::crownY - rd::exhaustRoof) - rd::exhaustRoofY) < 1e-9);
    assert(std::abs((rd::crownY - rd::transferRoof) - rd::transferRoofY) < 1e-9);
    assert(rd::exhaustRoof < rd::transferRoof);
    assert(rd::exhaustRoofY > rd::transferRoofY);
    assert(rd::reedMaxLift == 4.0 && rd::reedMaxAngle > 0);
    assert(rd::minIdle == 1000.0 && rd::maxIdle == 3000.0);
}

static void initial() {
    ColdStart s(1);
    const auto t = s.Telemetry();
    assert(s.EngineId() == 1 && t.engineId == 1 && t.cycleDeg == 360);
    assert(std::abs(t.pressureBar - 1.01325) < 1e-9);
    assert(std::abs(t.caseBar - 1.01325) < 1e-9);
    assert(std::abs(t.volumeCc - rd::clearanceCc) < 1e-9);
    assert(std::abs(t.caseCc - (rd::caseMinCc + rd::displacementCc)) < 1e-6);
    assert(t.boreMm == rd::bore && t.strokeMm == rd::stroke && t.rodMm == rd::rod);
    assert(std::abs(t.compression - rd::compression) < 1e-9);
    assert(std::abs(t.trappedCompression - rd::trappedCompression) < 1e-9);
    assert(t.minIdle == rd::minIdle && t.maxIdle == rd::maxIdle);
    assert(t.reedMm == 0 && t.reedFlow == 0 && t.transferFlow == 0 && t.exhaustFlow == 0);
    assert(t.transferAreaMm2 == 0 && t.exhaustAreaMm2 == 0);
    assert(!t.spark && !t.burn && !t.traceReady);
    const auto ct = s.CaseTrace();
    assert(ct[0] == 0 && ct[72] == 0); // no complete cycle yet
    // The smaller rotating assembly has less inertia and drag than the OHV.
    ColdStart f;
    assert(s.inertia > 0 && s.inertia < f.inertia);
    assert(s.dryFriction > 0 && s.dryFriction < f.dryFriction);
    assert(s.viscousFriction > 0 && s.viscousFriction < f.viscousFriction);
    assert(f.EngineId() == 0 && f.Telemetry().engineId == 0 &&
           f.Telemetry().cycleDeg == 720);
    assert(std::abs(f.Telemetry().boreMm - 60.0) < 1e-12);
}

static void healthyCycle() {
    ColdStart s(1);
    s.SetRpm(1200);
    bool reedBlocked = false, trForward = false, trReverse = false;
    bool exOut = false, exRev = false, sawSpark = false, sawBurn = false;
    bool closedTrZero = true, closedExZero = true, reedZeroZero = true;
    double reedMax = 0, caseMin = 1e9, caseMax = 0, pMax = 0;
    double firstFireAngle = -1;
    double fireStep = -1;
    for (int i = 0; i < 12000; ++i) { // 6 s of 0.5 ms ticks
        s.Advance(0.0005);
        const auto t = s.Telemetry();
        const double a = s.Angle();
        assert(a >= 0 && a < 2 * pi + 1e-12);
        assert(std::isfinite(t.pressureBar) && std::isfinite(t.caseBar));
        assert(t.pressureBar > 0 && t.caseBar > 0);
        assert(t.pressureBar < 150 && t.caseBar < 10);
        assert(t.reedMm >= 0 && t.reedMm <= rd::reedMaxLift + 1e-9);
        assert(t.transferAreaMm2 >= 0 && t.exhaustAreaMm2 >= 0);
        assert(t.spark >= 0 && t.spark <= 1 && t.burn >= 0 && t.burn <= 1);
        assert(std::abs(t.volumeCc - ColdStart::VolumeFor(1, a) * 1e6) < 1e-6);
        assert(std::abs(t.caseCc - ColdStart::CaseVolume(a) * 1e6) < 1e-6);
        double trArea, exArea;
        ColdStart::PortAreas(1, a, &trArea, &exArea);
        assert(std::abs(t.transferAreaMm2 - trArea) < 1e-9);
        assert(std::abs(t.exhaustAreaMm2 - exArea) < 1e-9);
        assert(t.intakeFlow == t.reedFlow);
        if (trArea == 0) closedTrZero &= t.transferFlow == 0;
        if (exArea == 0) closedExZero &= t.exhaustFlow == 0;
        if (t.reedMm == 0) reedZeroZero &= t.reedFlow == 0;
        reedBlocked |= t.reedMm == 0 && t.reedFlow == 0;
        reedMax = std::max(reedMax, t.reedMm);
        caseMin = std::min(caseMin, t.caseBar);
        caseMax = std::max(caseMax, t.caseBar);
        pMax = std::max(pMax, t.pressureBar);
        trForward |= t.transferFlow > 1e-4;
        trReverse |= t.transferFlow < -1e-4;
        exOut |= t.exhaustFlow < -1e-4;
        exRev |= t.exhaustFlow > 1e-4;
        sawSpark |= t.spark > 0;
        sawBurn |= t.burn > 0;
        if (firstFireAngle < 0 && t.fires > 0) {
            firstFireAngle = a;
            fireStep = i;
        }
        if (t.fires == 0) assert(t.burn == 0);
    }
    assert(s.State() == RunState::Running);
    assert(reedBlocked && reedMax > 1.0);
    assert(trForward && trReverse); // transfer can reverse when cylinder pressure wins
    assert(exOut && exRev); // blowdown out and exhaust reversion
    assert(closedTrZero && closedExZero && reedZeroZero);
    assert(sawSpark && sawBurn);
    assert(firstFireAngle > 344 * deg && firstFireAngle < 360 * deg);
    assert(fireStep > 0);
    assert(caseMin > 0.5 && caseMax > 1.2 && caseMax < 2.0); // crankcase pumping
    assert(pMax > 20 && pMax < 150);
    const auto t = s.Telemetry();
    assert(t.fires >= 80 && t.misses <= 8); // 1200 rpm gives 20 opportunities/s
    assert(t.traceReady && t.peakBar > 12);
    // A complete 2T trace has 73 cylinder + 73 crankcase samples at 5°.
    int cylinder = 0, crankcase = 0;
    for (int i = 0; i < 73; ++i) {
        assert(t.pressureTrace[i] > 0.2 && t.pressureTrace[i] < 150);
        ++cylinder;
        if (i < 72) {
            assert(t.pressureTrace[73 + i] > 0.2 && t.pressureTrace[73 + i] < 10);
            ++crankcase;
        }
    }
    assert(cylinder == 73 && crankcase == 72);
    assert(std::abs(t.pressureTrace[0] - t.pressureTrace[72]) < 1.0);
    const auto ct = s.CaseTrace();
    assert(ct[0] == t.pressureTrace[73]);
    assert(std::abs(ct[72] - ct[0]) < 1e-9 || std::abs(ct[72] - ct[0]) < 0.2);
    assert(ct[36] > 0.2 && ct[36] < 10);
    assert(std::abs(t.pressureTrace[0] - t.pressureTrace[72]) < 1.0);
    // Endpoints remain continuous across successive published cycles.
    for (int i = 0; i < 4000; ++i) {
        s.Advance(0.0005);
        const auto q = s.Telemetry();
        if (q.traceReady) {
            assert(std::abs(q.pressureTrace[0] - q.pressureTrace[72]) < 1.0);
            assert(std::abs(q.pressureTrace[73] - s.CaseTrace()[0]) < 1e-12);
        }
    }
    std::printf("2T healthy: fires=%d miss=%d case %.2f–%.2f bar reed %.2f mm\n",
                t.fires, t.misses, caseMin, caseMax, reedMax);
}

static void idleRange() {
    for (double target : {1000.0, 1200.0, 1800.0, 2400.0, 3000.0}) {
        ColdStart s(1);
        s.SetRpm(target);
        for (int i = 0; i < 20 * 60; ++i) s.Advance(1.0 / 60);
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Running);
        assert(std::abs(t.meanRpm - target) < 0.03 * target);
        assert(std::abs(s.ActualRpm() - target) < 0.10 * target);
        assert(t.fires > 0 && t.misses <= 8);
        assert(t.traceReady);
        std::printf("2T idle target %.0f -> mean %.1f actual %.1f (misses %d)\n",
                    target, t.meanRpm, s.ActualRpm(), t.misses);
    }
}

static void cadenceAndDeterminism() {
    ColdStart s(1);
    s.SetRpm(1200);
    for (int i = 0; i < 20000; ++i) s.Advance(0.0005); // settle
    const int f0 = s.Telemetry().fires;
    double elapsed = 0;
    int revs = 0;
    double prev = s.Angle();
    for (int i = 0; i < 5000; ++i) {
        s.Advance(0.0005);
        elapsed += 0.0005;
        const double a = s.Angle();
        if (a < prev) ++revs;
        prev = a;
    }
    const double opportunities = revs / elapsed;
    const double burned = (s.Telemetry().fires - f0) / elapsed;
    assert(std::abs(opportunities - 20.0) < 1.0); // 2T: one per revolution
    assert(std::abs(burned - 20.0) < 1.5);
    std::printf("2T cadence: %.2f firing opportunities/s at ~1200 rpm\n", opportunities);

    ColdStart a(1), b(1);
    a.SetRpm(1800);
    b.SetRpm(1800);
    for (int i = 0; i < 30 * 10; ++i) a.Advance(1.0 / 30);
    for (int i = 0; i < 120 * 10; ++i) b.Advance(1.0 / 120);
    const auto x = a.Telemetry(), y = b.Telemetry();
    assert(std::abs(a.Angle() - b.Angle()) < 1e-12);
    assert(std::abs(a.ActualRpm() - b.ActualRpm()) < 1e-9);
    assert(x.fires == y.fires && x.misses == y.misses);
    assert(std::abs(x.meanRpm - y.meanRpm) < 1e-9);
    assert(std::abs(x.pressureBar - y.pressureBar) < 1e-9);
    assert(x.peakBar == y.peakBar);
    std::printf("2T 30/120 Hz deterministic: angle %.9f rpm %.9f\n",
                a.Angle(), a.ActualRpm());
}

static void floodedRestart() {
    ColdStart s(1);
    s.SetIdle(true, .5);
    s.SetRpm(1200);
    for (int i = 0; i < 140; ++i) s.Advance(.05);
    assert(s.State() == RunState::Running);
    s.SetFault(3);
    for (int i = 0; i < 120; ++i) s.Advance(.05);
    assert(s.State() == RunState::Failed && !s.Omega() && s.Telemetry().reason == 10);
    const auto stalled = s.Telemetry();
    s.SetFault(0);
    s.SetRpm(1200);
    // Clearing the fault doesn't magically replace the trapped charge. The
    // starter must scavenge excess fuel before a spark can light the mixture.
    assert(s.Telemetry().caseBar == stalled.caseBar && s.Telemetry().pressureBar == stalled.pressureBar);
    bool richMiss = false;
    for (int i = 0; i < 14000; ++i) {
        s.Advance(.0005);
        const auto t = s.Telemetry();
        richMiss |= !t.fires && t.reason == 3 && t.misses > 0;
    }
    assert(richMiss && s.State() == RunState::Running);
    // A fixed screw speeds up as the coupled pipe and case warm up; it
    // remains well outside the lab governor's tight 1,200 rpm regulation.
    assert(std::abs(s.Telemetry().meanRpm - 1200) < 180);
}

static void failuresRestartReset() {
    for (int fault : {1, 2, 3}) {
        ColdStart s(1);
        s.SetFault(fault);
        s.SetRpm(1200);
        bool sawSpark = false, sawBurn = false;
        double sparkAngle = -1, sparkAt = -1;
        for (int i = 0; i < 12000; ++i) {
            s.Advance(0.0005);
            const auto t = s.Telemetry();
            sawSpark |= t.spark > 0;
            sawBurn |= t.burn > 0;
            if (sparkAngle < 0 && t.spark > 0) {
                sparkAngle = s.Angle();
                sparkAt = i * 0.0005;
            }
            assert(t.fires == 0);
            assert(t.burn == 0);
        }
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Failed && t.reason == fault);
        assert(t.fires == 0 && t.misses > 0);
        assert(sawSpark == (fault == 3));
        assert(!sawBurn);
        if (fault == 3) assert(sparkAngle > 0 && sparkAt > 0);
        else assert(sparkAngle < 0 && sparkAt < 0);
        std::printf("2T fault %d: reason %d misses %d spark %d burn %d\n",
                    fault, t.reason, t.misses, sawSpark, sawBurn);
        // Cold reset keeps fault and preset; re-running fails the same way.
        s.ResetCold();
        assert(s.EngineId() == 1 && s.Telemetry().fault == fault);
        assert(s.State() == RunState::Stopped && s.ActualRpm() == 0);
        assert(std::abs(s.Telemetry().pressureBar - 1.01325) < 1e-9);
        s.SetRpm(1200);
        assert(s.State() == RunState::Cranking);
    }

    ColdStart s(1);
    s.SetFault(3);
    ColdStart r(1);
    r.SetRpm(1200);
    for (int i = 0; i < 60; ++i) r.Advance(1.0 / 60); // warm restart from mid-cycle
    r.ResetCold();
    assert(r.EngineId() == 1 && r.Telemetry().fault == 0);
    assert(r.State() == RunState::Stopped && r.Angle() == 0);
    assert(!r.Telemetry().traceReady && r.Telemetry().fires == 0);
    s.SetFault(0);

    // Coast to rest and restart warm from the resulting crank angle.
    ColdStart e(1);
    e.SetRpm(1200);
    for (int i = 0; i < 6000; ++i) e.Advance(0.0005);
    assert(e.State() == RunState::Running && e.Telemetry().fires > 0);
    e.SetRpm(0);
    int guard = 0;
    while (guard++ < 40000 && e.State() != RunState::Stopped) e.Advance(0.0005);
    assert(e.State() == RunState::Stopped && e.ActualRpm() == 0);
    const auto stopT = e.Telemetry();
    assert(stopT.intakeFlow == 0 && stopT.exhaustFlow == 0 && stopT.reedFlow == 0);
    assert(stopT.transferFlow == 0 && stopT.spark == 0 && stopT.burn == 0);
    assert(stopT.reedMm == 0);
    const double stopAngle = e.Angle();
    e.SetRpm(1200);
    assert(e.State() == RunState::Cranking && e.Omega() == 0);
    for (int i = 0; i < 60 * 6; ++i) e.Advance(1.0 / 60);
    const auto warm = e.Telemetry();
    assert(e.State() == RunState::Running);
    assert(warm.traceReady && warm.fires > 0);
    assert(e.Angle() >= 0 && e.Angle() < 2 * pi);
    std::printf("2T coast at %.1f° then warm restart: fires=%d trace=%d\n",
                stopAngle / deg, warm.fires, warm.traceReady);
}

static void tunedBurn() {
    for (double advance : {-6., 6.}) {
        ColdStart s(1);
        engine::EngineTune tune;
        tune.advanceDeg = advance;
        s.SetTune(tune);
        s.SetRpm(1200);
        for (int i = 0; i < 100; ++i) s.Advance(.05);
        assert(s.State() == RunState::Running);
        const double ignition = (344 - advance) * deg;
        bool spark = false, beforeTdc = false, acrossTdc = false, fading = false;
        // The 0.5 ms solver tick can hold several micro-substeps, so the outer
        // tick that crosses the spark edge may already release a negligible
        // sliver of the finite ignition delay by its end.
        for (int i = 0; i < 400; ++i) {
            const double prev = s.Angle();
            const auto p = s.Telemetry();
            s.Advance(.0005);
            const auto t = s.Telemetry();
            assert(t.burnProgress >= t.burn && t.burnProgress <= 1);
            if (!t.burn) assert(!t.burnProgress);
            if (prev < ignition && s.Angle() >= ignition) {
                assert(t.spark > 0 && t.burnProgress < .01); // finite ignition delay
                spark = true;
            }
            if (!spark || !t.burn) continue;
            assert(t.burnProgress >= p.burnProgress);
            beforeTdc |= s.Angle() > ignition;
            acrossTdc |= prev > s.Angle() && p.burnProgress > 0;
            if (t.burn < p.burn && p.burn < p.burnProgress) {
                // Both samples are in the fade, not straddling final release.
                assert(t.burnProgress == p.burnProgress);
                fading = true;
            }
        }
        assert(spark && beforeTdc && acrossTdc && fading);
    }
}

int main() {
    tunedBurn();
    geometry();
    initial();
    healthyCycle();
    idleRange();
    cadenceAndDeterminism();
    failuresRestartReset();
    floodedRestart();
    std::printf("two_stroke_test: all checks passed\n");
    return 0;
}
