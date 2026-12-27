// Build: g++ -std=c++17 -O3 -fno-fast-math -static -pthread -Inative -Inative/engine/core \
//   native/tests/workbench_physics_test.cpp native/engine/core/cold_start.cpp -o workbench_physics_test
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
    assert(dBad.liveRingGapMm > dOk.liveRingGapMm + 1.4);
    assert(dBad.leakDownPct > dOk.leakDownPct + 15.0);
    assert(dBad.ringLeakPct > dBad.headGasketLeakPct);
    assert(dBad.compressionBar < dOk.compressionBar - 0.5);

    // Granular service: swap rings only restores gap & compression.
    unswapped.ServicePart(1);
    const auto dFixed = unswapped.RunDiagnostics();
    assert(dFixed.liveRingGapMm < 0.35);
    assert(dFixed.leakDownPct < dBad.leakDownPct * 0.5);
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
    assert(thickBase.Geometry().trappedCompression < stock.Geometry().trappedCompression - 0.3);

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
    assert(seized && d.seizureCause == 1);
}

int main() {
    testJsonRoundTrip();
    testReboreWithoutSwappingRings();
    testElastomerSealsAndCrankcasePressure();
    testGasketShiftAndHeadTorqueLeak();
    testFuelRonAndEthanolLeaning();
    testForgedColdSeizure();
    std::printf("ALL WORKBENCH PHYSICS TESTS PASSED\n");
    return 0;
}
