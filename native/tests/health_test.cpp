// Engine configuration, thermal/wear health and failure model (v0.8.0).
// g++ -std=c++17 -O3 -Inative native/tests/health_test.cpp native/engine/core/cold_start.cpp -o /tmp/cw-health
#include "engine/core/cold_start.h"
#include "engine/core/engine_config.h"
#include "engine/core/geometry_2t.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

using engine::ColdStart;
using engine::EngineConfig;
using engine::Geometry2T;
using engine::MakeGeometry2T;
using engine::RunState;
namespace rd = engine::reed;
constexpr double pi = 3.14159265358979323846;
constexpr double deg = pi / 180.0;

static void configClamping() {
    EngineConfig c;
    assert(c.IsStock());
    assert(c == EngineConfig{});
    assert(MakeGeometry2T(c).IsStock());
    // Stock geometry is exactly the reference constants.
    const Geometry2T& g = MakeGeometry2T(EngineConfig{});
    assert(g.bore == rd::bore && g.stroke == rd::stroke && g.rod == rd::rod);
    assert(g.displacementCc == rd::displacementCc);
    assert(g.compression == rd::compression && g.trappedCompression == rd::trappedCompression);
    assert(g.Volume(0) == rd::clearanceCc * 1e-6);
    assert(g.AcousticLengthScale() == 1.0 && g.AcousticDiameterScale() == 1.0);

    c.bore = 2; c.stroke = 999; c.rod = -5; c.compression = 100;
    c.exhaustTiming = 0; c.transferTiming = 200; c.reedLift = 99;
    auto k = c.Clamped();
    assert(k.bore == EngineConfig::kBoreMin);
    assert(k.stroke == EngineConfig::kStrokeMax);
    assert(k.rod == EngineConfig::kRodMin);
    assert(k.compression == EngineConfig::kCompressionMax);
    assert(k.exhaustTiming == EngineConfig::kExhaustMin);
    assert(k.transferTiming == EngineConfig::kTransferMax);
    assert(k.reedLift == EngineConfig::kReedMax);
    // Non-finite input falls back to the lower bound rather than propagating NaN.
    c = EngineConfig{};
    c.bore = std::numeric_limits<double>::quiet_NaN();
    assert(c.Clamped().bore == EngineConfig::kBoreMin);
    // Exhaust and transfer must keep a minimum port separation.
    c = EngineConfig{};
    c.exhaustTiming = 104; c.transferTiming = 106;
    k = c.Clamped();
    assert(k.transferTiming >= k.exhaustTiming + EngineConfig::kMinPortGap);
    assert(std::abs(k.transferTiming - 116) < 1e-9);
    c = EngineConfig{};
    c.exhaustTiming = 108; c.transferTiming = 115;
    k = c.Clamped();
    assert(k.transferTiming >= k.exhaustTiming + EngineConfig::kMinPortGap);
    // New real-world window: 59 x 54 Yamaha TZM/TZR-class and 250 cc singles.
    assert((EngineConfig{59, 54, 110, 9.5, 95, 118, 4.5}.Clamped() ==
            EngineConfig{59, 54, 110, 9.5, 95, 118, 4.5}));
    assert((EngineConfig{66.4, 72, 130, 9, 90, 120, 5}.Clamped() ==
            EngineConfig{66.4, 72, 130, 9, 90, 120, 5}));
    // Adaptive crown: a long rod/stroke raises the crown to keep pin depth.
    c = EngineConfig{};
    c.bore = 66.4; c.stroke = 72; c.rod = 130;
    k = c.Clamped();
    const Geometry2T tall = MakeGeometry2T(k);
    assert(tall.fullShell);
    assert(std::abs(tall.pinY - (36.0 + 130.0)) < 1e-12);
    assert(std::abs(tall.crownY - 184.0) < 1e-12);
    assert(tall.crownY - tall.pinY >= EngineConfig::kMinPinDepth - 1e-9);
    assert(std::abs(tall.pistonHeight - (184.0 - 43.5 - 72.0)) < 1e-12);
    // Transfer timing outside the exhaust window is clamped, never crossed.
    assert(EngineConfig{}.Clamped().IsStock());
}

static void customGeometry() {
    EngineConfig cfg;
    cfg.bore = 58; cfg.stroke = 50; cfg.rod = 110; cfg.compression = 10;
    cfg.exhaustTiming = 100; cfg.transferTiming = 122; cfg.reedLift = 4.5;
    const Geometry2T g = MakeGeometry2T(cfg);
    assert(!g.IsStock());
    const double area = pi * cfg.bore * cfg.bore / 4;
    assert(std::abs(g.areaMm2 - area) < 1e-9);
    assert(std::abs(g.displacementCc - area * cfg.stroke / 1000) < 1e-9);
    assert(std::abs(g.radius - cfg.stroke / 2) < 1e-12);
    assert(std::abs(g.pinY - (g.radius + cfg.rod)) < 1e-12);
    assert(std::abs(g.clearanceCc - g.displacementCc / (cfg.compression - 1)) < 1e-9);
    assert(std::abs((g.chamberRoofY - g.crownY) - g.clearanceCc * 1000 / area) < 1e-9);
    // Volume relations follow the configured bore and stroke.
    const double vTdc = g.Volume(0), vBdc = g.Volume(pi);
    assert(std::abs(vTdc * 1e6 - g.clearanceCc) < 1e-9);
    assert(std::abs((vBdc - vTdc) * 1e6 - g.displacementCc) < 1e-9);
    assert(std::abs(vBdc / vTdc - cfg.compression) < 1e-9);
    const double close = (360 - cfg.exhaustTiming) * deg;
    assert(std::abs(g.trappedCompression - g.Volume(close) / g.Volume(0)) < 1e-9);
    // Cylinder + crankcase swept volumes still sum to a constant.
    for (double a = 0; a < 2 * pi; a += 0.21) {
        const double sum = g.Volume(a) + g.CaseVolume(a);
        assert(std::abs(sum - (g.clearanceM3 + g.caseMinM3 + g.areaM2 * 2 * g.radiusM)) < 1e-12);
    }
    // Port windows open and close at the configured timings.
    double tr = 0, ex = 0;
    g.PortAreas((cfg.exhaustTiming - 0.1) * deg, &tr, &ex);
    assert(ex == 0);
    g.PortAreas((cfg.exhaustTiming + 0.1) * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    g.PortAreas((cfg.transferTiming + 0.1) * deg, &tr, &ex);
    assert(tr > 0);
    g.PortAreas((360 - cfg.exhaustTiming - 0.1) * deg, &tr, &ex);
    assert(ex > 0 && tr == 0);
    g.PortAreas((360 - cfg.exhaustTiming + 0.1) * deg, &tr, &ex);
    assert(ex == 0 && tr == 0);
    double trBdc = 0, exBdc = 0;
    g.PortAreas(pi, &trBdc, &exBdc);
    const double crownBdc = g.crownY - g.stroke;
    assert(crownBdc > g.portBottomY);
    assert(std::abs(exBdc - g.exhaustWidth * (g.exhaustRoofY - crownBdc)) < 1e-9);
    assert(std::abs(trBdc - 2 * g.transferWidth * (g.transferRoofY - crownBdc)) < 1e-9);
    assert(g.exhaustRoofY > g.transferRoofY);
    // Acoustic scaling: exactly stock at stock, monotonic with displacement.
    EngineConfig big = cfg;
    const Geometry2T gb = MakeGeometry2T(big);
    assert(gb.AcousticLengthScale() > 0.8 && gb.AcousticLengthScale() < 1.2);
    assert(gb.AcousticDiameterScale() > 0.8 && gb.AcousticDiameterScale() < 1.2);
    EngineConfig larger = cfg;
    larger.stroke = 56;
    assert(MakeGeometry2T(larger).AcousticLengthScale() > gb.AcousticLengthScale());
    EngineConfig shorter = cfg;
    shorter.exhaustTiming = 108;
    assert(MakeGeometry2T(shorter).AcousticLengthScale() < gb.AcousticLengthScale());
    // The TZM 150 (59 x 54) and a 250 cc single build a full procedural shell,
    // while retaining exact volume/compression relations.
    for (const EngineConfig& reality : {
             EngineConfig{59, 54, 110, 9.5, 95, 118, 4.5},
             EngineConfig{66.4, 72, 130, 9, 90, 120, 5},
             EngineConfig{90, 90, 160, 6, 112, 140, 7}}) {
        const Geometry2T real = MakeGeometry2T(reality);
        assert(real.fullShell && !real.IsStock());
        assert(real.bore == reality.bore && real.stroke == reality.stroke);
        assert(real.pinY == reality.rod + reality.stroke * 0.5);
        assert(real.crownY >= real.pinY + EngineConfig::kMinPinDepth - 1e-9);
        assert(real.pistonHeight > 0 && real.chamberHeightMm > 0);
        assert(real.barrelOuterRadius > real.linerOuterRadius);
        assert(real.crankcaseRadius >= real.barrelOuterRadius + 8.0 - 1e-9);
        assert(real.inlinePitchMm >= reality.bore + 48.0 - 1e-9);
        assert(std::abs(real.Volume(0) * 1e6 - real.clearanceCc) < 1e-9);
        assert(std::abs(real.Volume(pi) / real.Volume(0) - reality.compression) < 1e-9);
        assert(real.caseMinCc > rd::caseMinCc);
    }
}

static void customSolver() {
    EngineConfig cfg;
    cfg.bore = 58; cfg.stroke = 50; cfg.rod = 110; cfg.compression = 10;
    cfg.exhaustTiming = 100; cfg.transferTiming = 122; cfg.reedLift = 4.5;
    ColdStart s(1, cfg);
    assert(s.EngineId() == 1 && s.CustomConfig());
    assert(s.Config() == cfg);
    auto t = s.Telemetry();
    assert(t.configCustom && t.boreMm == 58 && t.strokeMm == 50 && t.rodMm == 110);
    assert(std::abs(t.compression - 10) < 1e-9);
    assert(std::abs(t.exhaustTiming - 100) < 1e-9 && std::abs(t.transferTiming - 122) < 1e-9);
    assert(std::abs(t.reedLiftMax - 4.5) < 1e-9);
    const Geometry2T& g = s.Geometry();
    assert(std::abs(t.trappedCompression - g.trappedCompression) < 1e-9);
    assert(std::abs(t.volumeCc - g.clearanceM3 * 1e6) < 1e-6);
    assert(std::abs(t.caseCc - g.CaseVolume(0) * 1e6) < 1e-6);
    // A stock engine reports configCustom false and the reference geometry.
    ColdStart stock(1);
    assert(!stock.CustomConfig() && !stock.Telemetry().configCustom);
    assert(stock.Telemetry().boreMm == rd::bore);
    s.SetRpm(1800);
    double reedMax = 0, pMax = 0;
    for (int i = 0; i < 20 * 60; ++i) {
        s.Advance(1.0 / 60);
        const auto q = s.Telemetry();
        assert(std::abs(q.volumeCc - g.Volume(s.Angle()) * 1e6) < 1e-6);
        assert(std::abs(q.caseCc - g.CaseVolume(s.Angle()) * 1e6) < 1e-6);
        assert(q.reedMm >= 0 && q.reedMm <= cfg.reedLift + 1e-9);
        reedMax = std::max(reedMax, q.reedMm);
        pMax = std::max(pMax, q.pressureBar);
    }
    t = s.Telemetry();
    assert(s.State() == RunState::Running);
    assert(std::abs(t.meanRpm - 1800) < 0.03 * 1800);
    assert(t.fires > 100 && t.misses <= 8);
    assert(reedMax > 1.0 && pMax > 15 && pMax < 150);
    // Port timing transitions occur at the configured angles.
    double tr = 0, ex = 0;
    s.PortAreasAt(99.9 * deg, &tr, &ex);
    assert(ex == 0);
    s.PortAreasAt(100.1 * deg, &tr, &ex);
    assert(ex > 0);
    s.PortAreasAt(121.9 * deg, &tr, &ex);
    assert(tr == 0);
    s.PortAreasAt(122.1 * deg, &tr, &ex);
    assert(tr > 0);
    std::printf("custom 2T: %.1f x %.1f mm, %.1f cc, CR %.1f, mean %.0f rpm, reed %.2f mm\n",
                cfg.bore, cfg.stroke, g.displacementCc, g.compression, t.meanRpm, reedMax);
    // Extreme but valid configurations stay numerically healthy.
    EngineConfig lo;
    lo.bore = 40; lo.stroke = 40; lo.rod = 80; lo.compression = 6;
    lo.exhaustTiming = 80; lo.transferTiming = 95; lo.reedLift = 2.5;
    EngineConfig hi;
    hi.bore = 90; hi.stroke = 90; hi.rod = 160; hi.compression = 16;
    hi.exhaustTiming = 112; hi.transferTiming = 140; hi.reedLift = 7;
    const EngineConfig tzm{59, 54, 110, 9.5, 95, 118, 4.5};
    const EngineConfig mx{66.4, 72, 130, 9, 90, 120, 5};
    for (const EngineConfig& c : {lo, hi, tzm, mx}) {
        ColdStart e(1, c);
        e.SetRpm(1800);
        for (int i = 0; i < 10 * 60; ++i) e.Advance(1.0 / 60);
        const auto q = e.Telemetry();
        assert(e.State() == RunState::Running);
        assert(q.fires > 50 && std::isfinite(q.pressureBar) && q.pressureBar < 180);
        assert(std::isfinite(q.caseBar) && q.caseBar > 0.3 && q.caseBar < 5);
        assert(std::abs(q.meanRpm - 1800) < 0.04 * 1800);
    }
    // The 4T ignores a 2T configuration.
    ColdStart four(0, cfg);
    assert(!four.CustomConfig() && four.Config().IsStock());
    assert(four.Telemetry().boreMm == 60.0);
}

static void healthBookkeeping() {
    ColdStart s(1);
    s.SetHealth(-1, 2, -3, std::numeric_limits<double>::quiet_NaN(), 0.5, 0.25);
    auto t = s.Telemetry();
    assert(t.wear == 0 && t.fouling == 1 && t.knocks == 0);
    assert(t.knockDamage == 0 && t.overRevDamage == 0.5 && t.heatDamage == 0.25);
    assert(t.headTempK < 300);
    // Cold reset keeps accumulated damage, wear and configuration.
    EngineConfig cfg;
    cfg.bore = 56;
    ColdStart c(1, cfg);
    c.SetHealth(0.21, 0.33, 7, 0.11, 0.22, 0.44);
    c.ResetCold();
    t = c.Telemetry();
    assert(c.Config() == cfg && c.CustomConfig());
    assert(std::abs(t.wear - 0.21) < 1e-12 && std::abs(t.fouling - 0.33) < 1e-12);
    assert(t.knocks == 7 && std::abs(t.knockDamage - 0.11) < 1e-12);
    assert(std::abs(t.overRevDamage - 0.22) < 1e-12 && std::abs(t.heatDamage - 0.44) < 1e-12);
    // A rebuild renews everything and keeps the configuration.
    c.Rebuild();
    t = c.Telemetry();
    assert(c.Config() == cfg && c.CustomConfig());
    assert(t.wear == 0 && t.fouling == 0 && t.knocks == 0);
    assert(t.knockDamage == 0 && t.overRevDamage == 0 && t.heatDamage == 0);
    assert(c.State() == RunState::Stopped && c.ActualRpm() == 0);
    // Bench faults map onto the health state.
    ColdStart f(1);
    f.SetFault(6);
    assert(f.Telemetry().fouling >= 0.88);
    f.SetFault(7);
    assert(f.Telemetry().wear >= 0.72);
    assert(f.HealthAt(0).boreWear == 0 && f.HealthAt(0).ringWear > 0);
    f.ServicePart(1);
    assert(!f.Telemetry().fault && !f.Telemetry().wear && f.Telemetry().fouling >= .88);
    f.SetFault(0);
    f.Rebuild();
    assert(f.Telemetry().fouling == 0 && f.Telemetry().wear == 0);
    // Cold reset keeps injected faults; a rebuild removes them with the damage.
    for (int fault : {6, 7}) {
        f.SetFault(fault);
        f.ResetCold();
        assert(f.Telemetry().fault == fault);
        f.Rebuild();
        assert(!f.Telemetry().fault && !f.Telemetry().wear && !f.Telemetry().fouling);
    }
}

static void persistentSlotHealth() {
    using engine::HealthState;
    const auto legacy = HealthState::FromJson(R"({"wear":0.36,"knocks":13,"heatDamage":0.15})");
    assert(legacy.ringWear == .36 && legacy.boreWear == .36);
    ColdStart original(1);
    auto spec = original.Spec();
    spec.topEnd.coldEndGapMm = .32;
    original.SetSpec(spec);
    original.RestoreHealthAt(0, legacy);
    auto h = original.HealthAt(0);
    assert(h.wear == .36 && h.knocks == 13 && h.heatDamage == .15);
    assert(h.coldEndGapMm == .32 && h.ringNominalBoreMm == 54);
    h.ringWear = .67;
    h.boreWear = .16;
    h.sealWear = .48;
    h.gasketDamage = .31;
    h.knockDamage = .23456789012345;
    h.overRevDamage = .052;
    h.fouling = .38;
    original.RestoreHealthAt(0, h);
    const auto json = original.HealthAt(0).ToJson();
    assert(HealthState::FromJson(json).ToJson() == json);

    EngineConfig rebore;
    rebore.bore = 54.5;
    ColdStart restored(1, rebore);
    restored.RestoreHealthAt(0, HealthState::FromJson(json));
    restored.ResetCold();
    assert(restored.HealthAt(0).ToJson() == json);
    assert(restored.FittedTopEnd(0).ringNominalBoreMm == 54);
    assert(std::abs(restored.ColdRingGapMm(0) - (.32 + pi * (.5 + .08 * .16))) < 1e-12);
    const auto d = restored.RunDiagnostics();
    assert(d.valid && d.sealWear == .48 && d.headGasketLeakPct > 0);
    assert(d.liveRingGapMm == d.coldRingGapMm && d.coldRingGapMm == restored.ColdRingGapMm(0));
    assert(std::abs(d.livePtwClearanceMm - (.055 + .08 * .16)) < 1e-12);
    restored.RestoreHealthAt(-1, {});
    restored.RestoreHealthAt(1, {});
    assert(restored.HealthAt(0).ToJson() == json);
    const auto bad = HealthState::FromJson(
        R"({"wear":1e999,"knocks":-3,"boreWear":-1,"ringWear":3,"sealWear":null})");
    assert(bad.wear == 0 && bad.knocks == 0 && bad.boreWear == 0 && bad.ringWear == 1 && bad.sealWear == 0);
}

static double runUntil(ColdStart& s, double seconds, double step) {
    const int ticks = static_cast<int>(seconds / step + 0.5);
    for (int i = 0; i < ticks; ++i) {
        s.Advance(step);
        if (s.State() == RunState::Failed) return (i + 1) * step;
    }
    return -1;
}

static void thermalNominal() {
    ColdStart s(1);
    s.SetRpm(1200);
    assert(runUntil(s, 60, 0.002) < 0);
    auto t = s.Telemetry();
    assert(s.State() == RunState::Running);
    assert(t.headTempK > 293.15 + 30 && t.headTempK < 450);
    assert(t.knocks == 0 && t.knockDamage == 0 && t.heatDamage == 0);
    assert(t.overRevDamage == 0 && t.wear > 0 && t.wear < 0.05);
    const double idleHead = t.headTempK;
    ColdStart hot(1);
    hot.SetRpm(3000);
    assert(runUntil(hot, 30, 0.002) < 0);
    auto h = hot.Telemetry();
    assert(hot.State() == RunState::Running);
    assert(h.headTempK > idleHead && h.headTempK < 470 && h.knocks == 0);
    ColdStart four(0);
    four.SetRpm(1200);
    assert(runUntil(four, 30, 0.002) < 0);
    auto f = four.Telemetry();
    assert(four.State() == RunState::Running);
    assert(f.headTempK > 293.15 + 30 && f.headTempK < 460);
    assert(f.knocks == 0 && f.heatDamage == 0);
    std::printf("thermal nominal: 2T idle %.0f C, 2T 3000 %.0f C, 4T idle %.0f C\n",
                idleHead - 273.15, h.headTempK - 273.15, f.headTempK - 273.15);
}

static void blockedCooling() {
    for (int engine = 0; engine < 2; ++engine) {
        ColdStart s(engine);
        s.SetRpm(2400);
        s.SetFault(5);
        const double at = runUntil(s, 90, 0.002);
        const auto t = s.Telemetry();
        assert(at > 10 && s.State() == RunState::Failed && t.reason == 11);
        assert(t.heatDamage >= 1.0 && t.headTempK > 543.15);
        assert(!s.Omega());
        std::printf("%s blocked cooling: seizure at %.1f s, head %.0f C, damage %.2f\n",
                    engine ? "2T" : "4T", at, t.headTempK - 273.15, t.heatDamage);
    }
}

static void detonation() {
    EngineConfig cfg;
    cfg.compression = 15;
    ColdStart s(1, cfg);
    s.SetRpm(2400);
    s.SetFault(5);
    const double at = runUntil(s, 90, 0.002);
    const auto t = s.Telemetry();
    assert(at > 5 && s.State() == RunState::Failed && t.reason == 14);
    assert(t.knocks > 20 && t.knockDamage >= 1.0);
    std::printf("CR 15 detonation: %d knocks, failure at %.1f s, head %.0f C\n",
                t.knocks, at, t.headTempK - 273.15);
}

static void startFailures() {
    struct Case { int fault; int reason; const char* name; };
    for (int engine = 0; engine < 2; ++engine) {
        for (const Case c : {Case{4, 13, "fuel starvation"}, Case{6, 12, "fouled plug"},
                             Case{7, 5, "worn rings"}}) {
            ColdStart s(engine);
            s.SetFault(c.fault);
            s.SetRpm(1200);
            const double at = runUntil(s, 6, 0.0005);
            const auto t = s.Telemetry();
            assert(at > 0 && s.State() == RunState::Failed);
            assert(t.reason == c.reason && t.fires == 0 && t.misses > 0);
            std::printf("%s %-16s: reason %d after %.1f s (%d misses)\n",
                        engine ? "2T" : "4T", c.name, t.reason, at, t.misses);
        }
        // Gradual wear from the health state behaves the same as the bench fault.
        ColdStart w(engine);
        w.SetHealth(0.8, 0, 0, 0, 0, 0);
        w.SetRpm(1200);
        assert(runUntil(w, 6, 0.0005) > 0 && w.State() == RunState::Failed);
        assert(w.Telemetry().reason == 5);
        // Partial fouling still sparks, but misses more and burns slower.
        ColdStart p(engine);
        p.SetHealth(0, 0.4, 0, 0, 0, 0);
        p.SetRpm(1200);
        for (int i = 0; i < 10 * 60; ++i) p.Advance(1.0 / 60);
        assert(p.State() == RunState::Running && p.Telemetry().fires > 0);
    }
}

static void overRev() {
    // Sustained full throttle past the limiter's soft threshold wears the engine out.
    ColdStart s(1);
    s.SetIdle(true, 0.5);
    s.SetRpm(1200);
    for (int i = 0; i < 2 * 60; ++i) s.Advance(1.0 / 60);
    assert(s.State() == RunState::Running);
    s.SetThrottle(1);
    for (int i = 0; i < 8 * 60; ++i) s.Advance(1.0 / 60);
    auto warm = s.Telemetry();
    assert(s.State() == RunState::Running && warm.overRevDamage > 0);
    assert(warm.overRevDamage < 1.0 && warm.knockDamage == 0);
    // With pre-existing over-rev damage the same abuse finishes the failure.
    s.SetHealth(warm.wear, warm.fouling, warm.knocks, warm.knockDamage, 0.9, warm.heatDamage);
    const double at = runUntil(s, 30, 1.0 / 60);
    auto t = s.Telemetry();
    assert(at > 0 && s.State() == RunState::Failed && t.reason == 15);
    assert(t.overRevDamage >= 1.0 && !s.Omega());
    // The 4T also accumulates over-rev damage near its limiter.
    ColdStart f(0);
    f.SetIdle(true, 0.5);
    f.SetRpm(1200);
    for (int i = 0; i < 2 * 60; ++i) f.Advance(1.0 / 60);
    f.SetThrottle(1);
    for (int i = 0; i < 8 * 60; ++i) f.Advance(1.0 / 60);
    assert(f.State() == RunState::Running && f.Telemetry().overRevDamage > 0);
    std::printf("over-rev: 2T failure after %.1f s at WOT, 4T damage %.3f\n",
                at, f.Telemetry().overRevDamage);
}

static void deterministicHealth() {
    ColdStart a(1), b(1);
    for (ColdStart* s : {&a, &b}) {
        s->SetIdle(true, 0.5);
        s->SetRpm(1200);
    }
    for (int i = 0; i < 2 * 30; ++i) a.Advance(1.0 / 30);
    for (int i = 0; i < 2 * 120; ++i) b.Advance(1.0 / 120);
    a.SetThrottle(1);
    b.SetThrottle(1);
    for (int i = 0; i < 10 * 30; ++i) a.Advance(1.0 / 30);
    for (int i = 0; i < 10 * 120; ++i) b.Advance(1.0 / 120);
    const auto x = a.Telemetry(), y = b.Telemetry();
    assert(x.overRevDamage > 0 && x.wear > 0.001 && x.headTempK > 293.15);
    assert(std::abs(a.Angle() - b.Angle()) < 1e-12);
    assert(std::abs(x.headTempK - y.headTempK) < 1e-9);
    assert(std::abs(x.wear - y.wear) < 1e-12 && std::abs(x.fouling - y.fouling) < 1e-12);
    assert(std::abs(x.overRevDamage - y.overRevDamage) < 1e-12);
    assert(x.knocks == y.knocks && x.fires == y.fires && x.misses == y.misses);
    std::printf("health 30/120 Hz deterministic: over-rev %.6f wear %.6f head %.3f K\n",
                x.overRevDamage, x.wear, x.headTempK);
}

int main() {
    configClamping();
    customGeometry();
    customSolver();
    healthBookkeeping();
    persistentSlotHealth();
    thermalNominal();
    blockedCooling();
    detonation();
    startFailures();
    overRev();
    deterministicHealth();
    std::printf("health_test: all checks passed\n");
    return 0;
}
