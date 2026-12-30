// Build: bash scripts/test_native.sh (from the repo root) or directly:
//   g++ -std=c++17 -O3 -fno-fast-math -pthread -Inative
//   native/tests/workbench_physics_test.cpp native/engine/core/cold_start.cpp
//   -o workbench_physics_test
#include "engine/core/cold_start.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace engine;

static void testJsonRoundTrip() {
    EngineAssemblySpec s{};
    s.fuel = {5, 105.0, 85.0};
    s.oil = {3, 32.0};
    s.seals.crankSealMaterial = 1;
    s.gaskets = {0.80, 0.30, 2, 1, 16.0, 25.0};
    s.topEnd = {1, 1, 0.065, 1, 1, 3, 54.0, 0.35};
    const auto parsed = EngineAssemblySpec::FromJson(s.ToJson());
    assert(parsed.fuel.preset == 5 && std::abs(parsed.fuel.ron - 105.0) < 0.01);
    assert(std::abs(parsed.fuel.ethanolPct - 85.0) < 0.1);
    assert(parsed.oil.type == 3 && std::abs(parsed.oil.ratio - 32.0) < 0.1);
    assert(parsed.seals.crankSealMaterial == 1);
    assert(std::abs(parsed.gaskets.baseGasketMm - 0.80) < 0.01);
    assert(std::abs(parsed.gaskets.headTorqueNm - 16.0) < 0.1);
    assert(parsed.topEnd.borePlating == 1 && parsed.topEnd.pistonAlloy == 1);
    assert(parsed.topEnd.ringCount == 1 && parsed.topEnd.ringCoating == 3);
    assert(std::abs(parsed.topEnd.ringNominalBoreMm - 54.0) < 0.01);
    std::printf("PASS json round-trip\n");
}

static void testReboreWithoutSwappingRings() {
    EngineConfig cfg{};
    cfg.bore = 54.50; // +0.50 mm rebore
    ColdStart matched(1, cfg);
    EngineAssemblySpec specOk{};
    specOk.topEnd.ringNominalBoreMm = 0.0; // properly matched 54.50 rings
    matched.SetSpec(specOk);
    const auto dOk = matched.RunDiagnostics();

    ColdStart unswapped(1, cfg);
    EngineAssemblySpec specOld{};
    specOld.topEnd.ringNominalBoreMm = 54.00; // forgot to swap old 54.00 rings!
    unswapped.SetSpec(specOld);
    const auto dBad = unswapped.RunDiagnostics();

    std::printf("Rebore +0.50: matched gap=%.2fmm comp=%.2fbar leak=%.1f%% | "
                "old rings gap=%.2fmm comp=%.2fbar leak=%.1f%%\n",
                dOk.liveRingGapMm, dOk.compressionBar, dOk.leakDownPct,
                dBad.liveRingGapMm, dBad.compressionBar, dBad.leakDownPct);
    assert(dBad.valid && dOk.valid && dBad.motoringRpm == 300);
    assert(dBad.focusCylinder == 0 && dBad.ringNominalBoreMm == 54.00);
    assert(std::abs(dBad.coldRingGapMm - (0.28 + 3.141592653589793 * .5)) < 1e-12);
    assert(dBad.liveRingGapMm == dBad.coldRingGapMm);
    assert(dBad.liveRingGapMm > dOk.liveRingGapMm + 1.4);
    assert(std::abs(dBad.compressionPsi - dBad.compressionBar * 14.5038) < 1e-9);
    assert(dBad.ToJson().find("\"valid\":true") != std::string::npos);
    assert(dBad.ToJson().find("\"coldRingGapMm\":1.8508") != std::string::npos);
    assert(dBad.leakDownPct > dOk.leakDownPct + 15.0);
    assert(dBad.ringLeakPct > dBad.headGasketLeakPct);
    assert(dBad.compressionBar < dOk.compressionBar - 0.5);

    // Granular service: swap rings only restores gap & compression.
    unswapped.ServicePart(1);
    const auto dFixed = unswapped.RunDiagnostics();
    assert(dFixed.liveRingGapMm < 0.35);
    assert(dFixed.leakDownPct < dBad.leakDownPct * 0.5);
    assert(dFixed.valid && dFixed.compressionBar == dOk.compressionBar);
    assert(dFixed.leakDownPct == dOk.leakDownPct && dFixed.ringNominalBoreMm == cfg.bore);
    // A later bore change does not change the size stamped on this set.
    cfg.bore += .5;
    ColdStart again(1, cfg);
    again.SetSpec(unswapped.Spec());
    assert(again.FittedTopEnd(0).ringNominalBoreMm == 54.50);
    assert(again.ColdRingGapMm(0) == dBad.coldRingGapMm);
}

static void testFocusedService() {
    EngineConfig cfg;
    cfg.bore = 54.50;
    cfg.cylinders = 3;
    ColdStart sim(1, cfg);
    auto spec = sim.Spec();
    spec.topEnd.ringNominalBoreMm = 54.00;
    spec.topEnd.coldEndGapMm = .36;
    sim.SetSpec(spec);
    sim.SetFocusCylinder(1);
    auto h = sim.HealthAt(1);
    h.ringWear = .075;
    h.boreWear = .11;
    h.sealWear = .19;
    h.gasketDamage = .08;
    h.fouling = .37;
    h.knocks = 8;
    h.heatDamage = .18;
    h.knockDamage = .16;
    h.overRevDamage = .41;
    sim.RestoreHealthAt(1, h);
    const auto left = sim.HealthAt(0).ToJson(), right = sim.HealthAt(2).ToJson();
    const auto before = sim.RunDiagnostics();
    assert(before.valid && before.focusCylinder == 1 && before.ringWear == h.ringWear);
    sim.ServicePart(1);
    const auto after = sim.RunDiagnostics();
    assert(after.valid && after.compressionBar > before.compressionBar + 1);
    assert(after.ringLeakPct < before.ringLeakPct && after.leakDownPct < before.leakDownPct);
    assert(after.livePtwClearanceMm == before.livePtwClearanceMm);
    assert(std::abs(after.coldRingGapMm - (.28 + 3.141592653589793 * .08 * h.boreWear)) < 1e-12);
    h.ringWear = 0;
    h.wear = h.boreWear * .25;
    h.ringNominalBoreMm = cfg.bore;
    h.coldEndGapMm = .28;
    assert(sim.HealthAt(1).ToJson() == h.ToJson());
    assert(sim.HealthAt(0).ToJson() == left && sim.HealthAt(2).ToJson() == right);
    sim.ServicePart(1); // no repeated discounts on the same liner
    sim.ResetCold();
    assert(sim.RunDiagnostics().ToJson() == after.ToJson());
    spec.gaskets.headGasketMm = .75;
    sim.SetSpec(spec);
    assert(sim.HealthAt(1).ToJson() == h.ToJson());
    assert(sim.HealthAt(0).ToJson() == left && sim.HealthAt(2).ToJson() == right);
    sim.SetFocusCylinder(2);
    const auto other = sim.RunDiagnostics();
    assert(other.focusCylinder == 2 && other.ringNominalBoreMm == 54);
    assert(other.compressionBar == sim.RunDiagnostics().compressionBar);
    cfg.cylinders = 1;
    ColdStart single(1, cfg);
    single.SetSpec(spec);
    assert(single.RunDiagnostics().compressionBar == other.compressionBar);
    sim.SetFocusCylinder(1);
    assert(sim.RunDiagnostics().compressionBar > other.compressionBar + 1);
    sim.ServicePart(2);
    assert(sim.HealthAt(1).boreWear == 0 && sim.ColdRingGapMm(1) == .28);
}

static void testAirOnlyIsolation() {
    for (int engine : {0, 1}) {
        ColdStart sim(engine);
        const auto fresh = sim.RunDiagnostics();
        assert(fresh.valid && fresh.compressionBar > 8 && fresh.compressionBar < 20);
        sim.SetFault(3); // retained fuel in the case must not enter the test
        sim.SetIdle(true, 0);
        sim.SetBrake(10);
        assert(sim.RunDiagnostics().ToJson() == fresh.ToJson());
        sim.SetFault(0);
        sim.ResetCold();
        sim.SetIdle(false, .5);
        sim.SetRpm(1800);
        for (int i = 0; i < 200; ++i) sim.Advance(.01);
        assert(sim.State() == RunState::Running);
        sim.SetThrottle(.42);
        const auto before = sim.Telemetry();
        ColdStart control = sim;
        sim.ServicePart(1); // running shaft: refuse rather than editing live health
        assert(sim.HealthAt(0).ToJson() == control.HealthAt(0).ToJson());
        const auto hot = sim.RunDiagnostics();
        assert(hot.valid && hot.compressionBar == fresh.compressionBar);
        assert(hot.ToJson() == sim.RunDiagnostics().ToJson());
        if (engine) assert(std::abs(hot.liveRingGapMm - hot.coldRingGapMm) > 1e-5);
        assert(sim.HealthAt(0).ToJson() == control.HealthAt(0).ToJson());
        assert(sim.Telemetry().pressureTrace == before.pressureTrace);
        assert(sim.Telemetry().throttleDemand == before.throttleDemand);
        for (int i = 0; i < 50; ++i) {
            sim.Advance(.01);
            control.Advance(.01);
        }
        assert(sim.Angle() == control.Angle() && sim.Omega() == control.Omega());
        assert(sim.HealthAt(0).ToJson() == control.HealthAt(0).ToJson());
        assert(sim.Telemetry().pressureTrace == control.Telemetry().pressureTrace);
        sim.SetHealth(0, 0, 0, 0, 1, 0);
        const auto invalid = sim.RunDiagnostics();
        assert(!invalid.valid && invalid.compressionBar == 0 && invalid.compressionPsi == 0);
    }
    EngineConfig cfg;
    cfg.cylinders = 2;
    ColdStart locked(1, cfg);
    locked.SetCylinderHealth(1, 0, 0, 0, 0, 0, 1);
    assert(!locked.RunDiagnostics().valid); // seized neighbour
    locked.Rebuild();
    auto spec = locked.Spec();
    spec.topEnd.ringNominalBoreMm = cfg.bore + .5;
    locked.SetSpec(spec);
    assert(locked.ColdRingGapMm(0) == 0 && !locked.RunDiagnostics().valid);
    locked.ServicePart(1);
    assert(!locked.RunDiagnostics().valid); // C2 still interferes
    locked.SetFocusCylinder(1);
    locked.ServicePart(1);
    assert(locked.RunDiagnostics().valid);
}

static void testElastomerSealsAndCrankcasePressure() {
    ColdStart nbr(1), viton(1), silicone(1);
    EngineAssemblySpec sNbr{}, sViton{}, sSil{};
    sNbr.fuel = {5, 105.0, 85.0}; sNbr.seals.crankSealMaterial = 0;
    sViton.fuel = {5, 105.0, 85.0}; sViton.seals.crankSealMaterial = 1;
    sSil.fuel = {0, 95.0, 0.0}; sSil.seals.crankSealMaterial = 2;
    nbr.SetSpec(sNbr);
    viton.SetSpec(sViton);
    silicone.SetSpec(sSil);

    // Age +10 h soak on E85 / gasoline.
    nbr.ServicePart(7);
    viton.ServicePart(7);
    silicone.ServicePart(7);

    const auto dNbr = nbr.RunDiagnostics();
    const auto dViton = viton.RunDiagnostics();
    const auto dSil = silicone.RunDiagnostics();
    std::printf("Elastomer +10h: Viton wear=%.3f pass=%d | NBR(E85) wear=%.3f pass=%d | Silicone wear=%.3f pass=%d\n",
                dViton.sealWear, dViton.casePass, dNbr.sealWear, dNbr.casePass, dSil.sealWear, dSil.casePass);
    assert(dViton.casePass && dViton.sealWear < 0.05);
    assert(!dNbr.casePass && dNbr.sealWear > 0.5);
    assert(!dSil.casePass && dSil.sealWear > 0.8);

    // Replace crank seals restores crankcase pressure hold.
    nbr.ServicePart(4);
    assert(nbr.RunDiagnostics().casePass);
}

static void testGasketShiftAndHeadTorqueLeak() {
    ColdStart stock(1), thickBase(1), looseHead(1);
    EngineAssemblySpec sBase{};
    sBase.gaskets.baseGasketMm = 1.00; // +0.50 mm thicker base gasket
    thickBase.SetSpec(sBase);
    std::printf("Base gasket +0.50mm: exh %.2f->%.2f deg, CR %.2f->%.2f\n",
                stock.Geometry().exhaustTiming, thickBase.Geometry().exhaustTiming,
                stock.Geometry().trappedCompression, thickBase.Geometry().trappedCompression);
    assert(thickBase.Geometry().exhaustTiming < stock.Geometry().exhaustTiming - 1.0);
    const auto& shifted = thickBase.Geometry();
    assert(shifted.trappedCompression < stock.Geometry().trappedCompression - 0.3);
    assert(std::abs(thickBase.Telemetry().pressureBar - 1.01325) < 1e-10);
    assert(std::abs(thickBase.Telemetry().caseBar - 1.01325) < 1e-10);
    const auto thick = thickBase.RunDiagnostics();
    assert(thick.valid && thick.compressionBar < stock.RunDiagnostics().compressionBar);
    thickBase.ResetCold();
    assert(thick.ToJson() == thickBase.RunDiagnostics().ToJson());

    EngineAssemblySpec sLoose{};
    sLoose.gaskets.headTorqueNm = 8.0;
    sLoose.gaskets.headTorqueSpreadPct = 40.0;
    looseHead.SetSpec(sLoose);
    const auto dLoose = looseHead.RunDiagnostics();
    std::printf("Loose head torque: leakDown=%.1f%% (head=%.1f%%, rings=%.1f%%)\n",
                dLoose.leakDownPct, dLoose.headGasketLeakPct, dLoose.ringLeakPct);
    assert(dLoose.headGasketLeakPct > 15.0);
    assert(dLoose.headGasketLeakPct > dLoose.ringLeakPct);
}

static void testFuelRonAndEthanolLeaning() {
    EngineConfig highCr{};
    highCr.compression = 13.8;
    ColdStart lowRon(1, highCr), highRon(1, highCr);
    EngineAssemblySpec sLow{}, sHigh{};
    sLow.fuel = {1, 88.0, 0.0};
    sHigh.fuel = {3, 105.0, 0.0};
    lowRon.SetSpec(sLow);
    highRon.SetSpec(sHigh);
    lowRon.SetRpm(1800); highRon.SetRpm(1800);
    for (int i = 0; i < 60 * 18; ++i) {
        if (lowRon.State() == RunState::Running) { lowRon.SetBrake(2.5); lowRon.SetThrottle(0.70); }
        if (highRon.State() == RunState::Running) { highRon.SetBrake(2.5); highRon.SetThrottle(0.70); }
        lowRon.Advance(1.0 / 60.0);
        highRon.Advance(1.0 / 60.0);
    }
    const int kLow = lowRon.Telemetry().knocks;
    const int kHigh = highRon.Telemetry().knocks;
    std::printf("High CR knock: 88 RON=%d (%.0fK %.0frpm st=%d) | 105 RON=%d (%.0fK %.0frpm st=%d)\n",
                kLow, lowRon.Telemetry().headTempK, lowRon.ActualRpm(), (int)lowRon.State(),
                kHigh, highRon.Telemetry().headTempK, highRon.ActualRpm(), (int)highRon.State());
    std::fflush(stdout);
    assert(kLow > kHigh);

    // Chrome ring on Chrome bore galling multiplier check.
    EngineAssemblySpec sGall{};
    sGall.topEnd.borePlating = 2; // Hard Chrome
    sGall.topEnd.ringCoating = 1; // Hard Chrome ring
    assert(sGall.topEnd.GallingWearMultiplier() >= 15.0);
}

static void testForgedColdSeizure() {
    ColdStart tightForged(1);
    EngineAssemblySpec s{};
    s.topEnd.borePlating = 0;       // Cast iron (low CTE)
    s.topEnd.pistonAlloy = 1;       // Forged 2618 (high CTE)
    s.topEnd.coldClearanceMm = 0.022; // Way too tight for forged!
    tightForged.SetSpec(s);
    tightForged.SetRpm(1500);
    bool seized = false;
    for (int i = 0; i < 60 * 12; ++i) {
        if (tightForged.State() == RunState::Running) {
            tightForged.SetBrake(2.5);
            tightForged.SetThrottle(0.85);
        }
        tightForged.Advance(1.0 / 60.0);
        if (tightForged.State() == RunState::Failed) { seized = true; break; }
    }
    const auto d = tightForged.RunDiagnostics();
    std::printf("Tight forged 2618 cold WOT: seized=%d cause=%d head=%.0fK piston=%.0fK ptw=%.4fmm\n",
                seized, d.seizureCause, tightForged.Telemetry().headTempK, d.pistonTempK, d.livePtwClearanceMm);
    std::fflush(stdout);
    assert(seized && !d.valid && d.seizureCause == 1);
    tightForged.ServicePart(1);
    tightForged.ResetCold();
    assert(!tightForged.RunDiagnostics().valid && tightForged.HealthAt(0).seizureCause == 1);
}

int main() {
    testJsonRoundTrip();
    testReboreWithoutSwappingRings();
    testFocusedService();
    testAirOnlyIsolation();
    testElastomerSealsAndCrankcasePressure();
    testGasketShiftAndHeadTorqueLeak();
    testFuelRonAndEthanolLeaning();
    testForgedColdSeizure();
    std::printf("ALL WORKBENCH PHYSICS TESTS PASSED\n");
    return 0;
}
