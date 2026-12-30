// Link with native/engine/core/cold_start.cpp, -Inative.
#include "engine/core/cold_start.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>

using namespace engine;

namespace {

constexpr double kPi = 3.14159265358979323846;

double BmepBar(double torqueNm, double displacementCc) {
    return torqueNm * 2 * kPi / (displacementCc * 1e-6) / 1e5;
}

EngineConfig TzM() {
    return EngineConfig{59, 54, 110, 9.5, 95, 118, 4.5};
}
EngineConfig Mx250() {
    return EngineConfig{66.4, 72, 130, 9, 90, 120, 5};
}

void geometryAndLimits() {
    const EngineConfig stockCfg;
    const Geometry2T stock = MakeGeometry2T(stockCfg);
    assert(std::abs(stock.cutRpm - 21.0 * 30.0 / (reed::stroke * 1e-3)) < 1e-6);
    assert(stock.pipeLengthMm > 0 && stock.pipeTotalMm > stock.pipeLengthMm);
    assert(std::abs(stock.pipePeakRpm -
        kExhaustWaveSpeed * (360.0 - 2.0 * stock.exhaustTiming) /
        (12.0 * stock.pipeLengthMm * 1e-3)) < 1e-6);

    const EngineConfig tzmCfg = TzM();
    const Geometry2T tzm = MakeGeometry2T(tzmCfg);
    assert(std::abs(tzm.cutRpm - 21.0 * 30.0 / 0.054) < 1e-6);
    const Geometry2T mx = MakeGeometry2T(Mx250());
    assert(std::abs(mx.cutRpm - 21.0 * 30.0 / 0.072) < 1e-6);
    assert(mx.cutRpm < tzm.cutRpm);
    // A higher mean-piston-speed ceiling scales the derived limiter directly.
    EngineConfig faster = tzmCfg;
    faster.maxMeanPistonSpeed = 24.0;
    assert(std::abs(MakeGeometry2T(faster).cutRpm - tzm.cutRpm * 24.0 / 21.0) < 1e-6);
    EngineConfig clamped = tzmCfg;
    clamped.maxMeanPistonSpeed = 100.0;
    assert(clamped.Clamped().maxMeanPistonSpeed == EngineConfig::kMpsMax);

    // Explicit pipe length overrides the automatic target; shorter tunes higher.
    EngineConfig shortCfg = tzmCfg, longCfg = tzmCfg;
    shortCfg.pipeLength = 700.0;
    longCfg.pipeLength = 950.0;
    const Geometry2T shortPipe = MakeGeometry2T(shortCfg);
    const Geometry2T longPipe = MakeGeometry2T(longCfg);
    assert(std::abs(shortPipe.pipeLengthMm - 700.0) < 1e-9);
    assert(std::abs(longPipe.pipeLengthMm - 950.0) < 1e-9);
    assert(shortPipe.pipePeakRpm > tzm.pipePeakRpm &&
           tzm.pipePeakRpm > longPipe.pipePeakRpm);
    assert(std::abs(shortPipe.pipeTotalMm - 700.0 / kPipeTunedFrac) < 1e-9);
    assert(std::abs(longPipe.pipeTotalMm -
        (longPipe.pipeHeaderMm + longPipe.pipeDiffuserMm +
         longPipe.pipeBellyMm + longPipe.pipeBaffleMm +
         longPipe.pipeStingerMm)) < 1e-9);
    assert(longPipe.pipeHeaderDiameterMm > 0 &&
           longPipe.pipeBellyDiameterMm > longPipe.pipeHeaderDiameterMm &&
           longPipe.pipeStingerDiameterMm > 0);
    EngineConfig tooShort = tzmCfg;
    tooShort.pipeLength = 10.0;
    assert(tooShort.Clamped().pipeLength == EngineConfig::kPipeLengthMin);
    std::printf("limits: stock %.0f rpm, TZM %.0f rpm, 250 MX %.0f rpm; "
                "pipe %.0f/%.0f mm -> %.0f/%.0f rpm\n",
                stock.cutRpm, tzm.cutRpm, mx.cutRpm, shortPipe.pipeLengthMm,
                longPipe.pipeLengthMm, shortPipe.pipePeakRpm, longPipe.pipePeakRpm);
}

void limiter() {
    const EngineConfig cfg = Mx250();
    ColdStart s(1, cfg);
    s.SetRpm(1200);
    for (int i = 0; i < 300; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.01);
    }
    assert(s.State() == RunState::Running);
    s.SetIdle(false, .7);
    s.SetThrottle(1);
    bool cut = false, recovered = false;
    double peak = 0;
    for (int i = 0; i < 1500; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.01);
        const auto t = s.Telemetry();
        const double rpm = s.ActualRpm();
        assert(std::isfinite(rpm) && std::isfinite(t.pipeBar) &&
               std::isfinite(t.deliveryRatio) && std::isfinite(t.trappingPct));
        assert(t.pressureBar > 0 && t.pressureBar < 150);
        assert(t.pipeBar > 0.1 && t.pipeBar < 100);
        assert(rpm < s.CutRpm() + 150);
        assert(s.State() == RunState::Running);
        peak = std::max(peak, rpm);
        if (t.reason == 8) cut = true;
        if (cut && t.reason == 0 && t.burn > 0) recovered = true;
    }
    assert(cut && recovered);
    assert(peak >= s.CutRpm() - 100 && peak <= s.CutRpm() + 150);
    std::printf("250 MX limiter: peak %.0f rpm (ceiling %.0f), cut and recovered\n",
                peak, s.CutRpm());
}

struct CurvePoint {
    double rpm = 0, torque = 0, bmep = 0, delivery = 0, trapping = 0;
    double pipeMax = 0, returnPulse = 0;
    int misses = 0, badReason = 0;
};

CurvePoint steady(const EngineConfig& cfg, double targetRpm) {
    ColdStart s(1, cfg);
    EngineTune tune;
    tune.carbMm = 28;
    tune.reedPct = 100;
    tune.advanceDeg = 6;
    s.SetTune(tune);
    s.SetRpm(1200);
    for (int i = 0; i < 40; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.05);
    }
    assert(s.State() == RunState::Running);
    s.SetIdle(false, .7);
    s.SetThrottle(1);
    for (int i = 0; i < 20; ++i) s.Advance(.025);
    const double limit = s.BrakeLimit();
    constexpr double dt = .01, kp = .004, ki = .03;
    double brake = 0, integral = 0;
    const auto tick = [&]() {
        const double error = s.ActualRpm() - targetRpm;
        integral = std::clamp(integral + error * dt, -limit / ki, limit / ki);
        brake = std::clamp(kp * error + ki * integral, 0.0, limit);
        s.SetBrake(brake);
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(dt);
    };
    for (int i = 0; i < 800; ++i) tick();
    const int misses0 = s.Telemetry().misses;
    CurvePoint out;
    int samples = 0;
    for (int i = 0; i < 300; ++i) {
        tick();
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Running);
        assert(std::isfinite(s.ActualRpm()) && std::isfinite(t.pipeBar) &&
               std::isfinite(t.returnPulseBar) && std::isfinite(t.deliveryRatio) &&
               std::isfinite(t.trappingPct) && std::isfinite(t.pressureBar));
        assert(t.pressureBar > 0 && t.pressureBar < 150);
        assert(t.pipeBar > 0.05 && t.pipeBar < 100);
        assert(t.deliveryRatio >= 0 && t.deliveryRatio <= 3);
        assert(t.trappingPct >= 0 && t.trappingPct <= 100);
        if (t.reason != 0) ++out.badReason;
        out.rpm += s.ActualRpm();
        out.torque += brake;
        out.delivery += t.deliveryRatio;
        out.trapping += t.trappingPct;
        out.pipeMax = std::max(out.pipeMax, t.pipeBar);
        out.returnPulse += t.returnPulseBar;
        ++samples;
    }
    out.rpm /= samples;
    out.torque /= samples;
    out.bmep = BmepBar(out.torque, s.TotalDisplacementCc());
    out.delivery /= samples;
    out.trapping /= samples;
    out.returnPulse /= samples;
    out.misses = s.Telemetry().misses - misses0;
    assert(out.misses == 0 && out.badReason == 0);
    assert(std::abs(out.rpm - targetRpm) < targetRpm * .03);
    return out;
}

void printCurve(const char* name, double pipeLength, double target, const CurvePoint& p) {
    std::printf("%s L=%.0f @%.0f: torque %.2f Nm, BMEP %.2f bar, "
                "delivery %.2f, trapping %.0f%%, pipe %.2f bar, return %.2f bar\n",
                name, pipeLength, target, p.torque, p.bmep, p.delivery,
                p.trapping, p.pipeMax, p.returnPulse);
}

void powerbandHumps() {
    const EngineConfig tzmCfg = TzM();
    const CurvePoint low = steady(tzmCfg, 7500);
    const CurvePoint mid = steady(tzmCfg, 9500);
    const CurvePoint high = steady(tzmCfg, 10400);
    printCurve("TZM", MakeGeometry2T(tzmCfg).pipeLengthMm, 7500, low);
    printCurve("TZM", MakeGeometry2T(tzmCfg).pipeLengthMm, 9500, mid);
    printCurve("TZM", MakeGeometry2T(tzmCfg).pipeLengthMm, 10400, high);
    assert(mid.torque > low.torque * 1.15 && mid.torque > high.torque * 1.15);
    assert(mid.bmep > low.bmep * 1.15 && mid.bmep > high.bmep * 1.15);
    assert(mid.trapping > low.trapping + 1.5 && mid.trapping > high.trapping + 4.0);
    assert(mid.delivery > low.delivery + .05);
    assert(mid.returnPulse > low.returnPulse * 1.05 &&
           mid.returnPulse > high.returnPulse * 1.05);
    assert(mid.pipeMax > 1.3);

    const EngineConfig mxCfg = Mx250();
    const CurvePoint mxLow = steady(mxCfg, 5500);
    const CurvePoint mxMid = steady(mxCfg, 7200);
    const CurvePoint mxHigh = steady(mxCfg, 7800);
    printCurve("250 MX", MakeGeometry2T(mxCfg).pipeLengthMm, 5500, mxLow);
    printCurve("250 MX", MakeGeometry2T(mxCfg).pipeLengthMm, 7200, mxMid);
    printCurve("250 MX", MakeGeometry2T(mxCfg).pipeLengthMm, 7800, mxHigh);
    assert(mxMid.torque > mxLow.torque * 1.30 && mxMid.torque > mxHigh.torque * 1.25);
    assert(mxMid.bmep > mxLow.bmep * 1.30 && mxMid.bmep > mxHigh.bmep * 1.25);
    assert(mxMid.trapping > mxLow.trapping + 3.0 && mxMid.trapping > mxHigh.trapping + 2.0);
    assert(mxMid.delivery > mxLow.delivery + .10 && mxMid.delivery > mxHigh.delivery + .10);
    assert(mxMid.returnPulse > mxLow.returnPulse * 1.04 &&
           mxMid.returnPulse > mxHigh.returnPulse * 1.04);
    assert(mxMid.pipeMax > 1.2);
}

void pipeLengthShift() {
    EngineConfig shortCfg = TzM(), longCfg = TzM();
    shortCfg.pipeLength = 700.0;
    longCfg.pipeLength = 950.0;
    const Geometry2T shortGeo = MakeGeometry2T(shortCfg);
    const Geometry2T longGeo = MakeGeometry2T(longCfg);
    const CurvePoint shortLow = steady(shortCfg, 7500);
    const CurvePoint shortHigh = steady(shortCfg, 11000);
    const CurvePoint longLow = steady(longCfg, 7500);
    const CurvePoint longHigh = steady(longCfg, 11000);
    printCurve("TZM short", shortGeo.pipeLengthMm, 7500, shortLow);
    printCurve("TZM short", shortGeo.pipeLengthMm, 11000, shortHigh);
    printCurve("TZM long", longGeo.pipeLengthMm, 7500, longLow);
    printCurve("TZM long", longGeo.pipeLengthMm, 11000, longHigh);
    assert(shortGeo.pipePeakRpm > longGeo.pipePeakRpm);
    // The short pipe's stronger end of the range is the high-rpm one; the long
    // pipe reverses it. This is the tuned-length shift, measured at fixed rpm.
    assert(shortHigh.torque > shortLow.torque * 1.15);
    assert(longLow.torque > longHigh.torque * 1.50);
    assert(longLow.torque > shortLow.torque * 1.40);
    assert(shortHigh.torque > longHigh.torque * 1.40);
    assert(shortHigh.delivery > shortLow.delivery + .05);
    assert(longLow.delivery > longHigh.delivery + .05);
}

void extremeAndDeterminism() {
    EngineConfig low;
    low.bore = 40; low.stroke = 40; low.rod = 80; low.compression = 6;
    low.exhaustTiming = 80; low.transferTiming = 95; low.reedLift = 2.5;
    low.maxMeanPistonSpeed = 14; low.pipeLength = 300;
    EngineConfig high;
    high.bore = 90; high.stroke = 90; high.rod = 160; high.compression = 16;
    high.exhaustTiming = 112; high.transferTiming = 140; high.reedLift = 7;
    high.maxMeanPistonSpeed = 26; high.pipeLength = 1800;
    for (const EngineConfig& cfg : {low, high}) {
        ColdStart a(1, cfg), b(1, cfg);
        a.SetRpm(1800);
        b.SetRpm(1800);
        for (int i = 0; i < 300; ++i) {
            a.SetHealth(0, 0, 0, 0, 0, 0);
            b.SetHealth(0, 0, 0, 0, 0, 0);
            a.Advance(.01);
            b.Advance(.01);
        }
        assert(a.State() == RunState::Running);
        a.SetIdle(false, .7);
        b.SetIdle(false, .7);
        a.SetThrottle(1);
        b.SetThrottle(1);
        double minRpm = 1e9, maxRpm = 0, maxPressure = 0, maxPipe = 0;
        for (int i = 0; i < 400; ++i) {
            a.SetHealth(0, 0, 0, 0, 0, 0);
            b.SetHealth(0, 0, 0, 0, 0, 0);
            a.Advance(.01);
            b.Advance(.01);
            const auto t = a.Telemetry(), u = b.Telemetry();
            assert(a.State() == RunState::Running && b.State() == RunState::Running);
            assert(a.Angle() == b.Angle() && a.Omega() == b.Omega());
            assert(t.pressureBar == u.pressureBar && t.pipeBar == u.pipeBar);
            // The high-compression extreme can flicker a rich miss during the
            // cold transition and clip the limiter later; neither may fail.
            assert(t.reason == 0 || t.reason == 5 || t.reason == 8);
            assert(std::isfinite(a.ActualRpm()) && std::isfinite(t.pressureBar) &&
                   std::isfinite(t.caseBar) && std::isfinite(t.pipeBar) &&
                   std::isfinite(t.deliveryRatio) && std::isfinite(t.trappingPct));
            assert(a.ActualRpm() > 0 && a.ActualRpm() < a.CutRpm() + 150);
            assert(t.pressureBar > 0 && t.pressureBar < 150);
            assert(t.caseBar > 0.2 && t.caseBar < 5);
            assert(t.pipeBar > 0.1 && t.pipeBar < 100);
            assert(t.deliveryRatio >= 0 && t.deliveryRatio <= 3);
            assert(t.trappingPct >= 0 && t.trappingPct <= 100);
            minRpm = std::min(minRpm, a.ActualRpm());
            maxRpm = std::max(maxRpm, a.ActualRpm());
            maxPressure = std::max(maxPressure, t.pressureBar);
            maxPipe = std::max(maxPipe, t.pipeBar);
        }
        std::printf("extreme %.0fx%.0f L=%.0f: %.0f..%.0f rpm (cut %.0f), "
                    "peak %.1f bar, pipe %.2f bar\n",
                    cfg.bore, cfg.stroke, MakeGeometry2T(cfg).pipeLengthMm,
                    minRpm, maxRpm, a.CutRpm(), maxPressure, maxPipe);
    }
}

void highRevCost() {
    EngineConfig cfg = TzM();
    cfg.cylinders = 5;
    ColdStart s(1, cfg);
    s.SetRpm(1200);
    for (int i = 0; i < 120; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.01);
    }
    assert(s.State() == RunState::Running);
    s.SetIdle(false, .7);
    s.SetThrottle(1);
    for (int i = 0; i < 250; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.01);
    }
    assert(s.State() == RunState::Running);
    const double startRpm = s.ActualRpm();
    assert(startRpm > s.CutRpm() * .85);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) {
        s.SetHealth(0, 0, 0, 0, 0, 0);
        s.Advance(.01);
    }
    const double seconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - start).count();
    assert(s.State() == RunState::Running);
    const auto t = s.Telemetry();
    assert(std::isfinite(s.ActualRpm()) && std::isfinite(t.pipeBar));
    assert(s.ActualRpm() > s.CutRpm() * .85 && s.ActualRpm() < s.CutRpm() + 150);
    std::printf("5-cylinder high-rpm (%.0f rpm): 2.0 s in %.3f s wall (%.1fx real time)\n",
                s.ActualRpm(), seconds, 2.0 / std::max(seconds, 1e-9));
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    // Same five-cylinder-at-high-rpm work the multi_cylinder sanitizer gate
    // allows 25 s for; measured 10.3 s under ASan on the reference sandbox.
    assert(seconds < 25.0);
#else
    assert(seconds < 5.0);
#endif
}

void fourStrokeUnchanged() {
    EngineConfig wild;
    wild.maxMeanPistonSpeed = 26.0;
    wild.pipeLength = 1800.0;
    wild.cylinders = 5;
    ColdStart four(0, wild);
    assert(four.CutRpm() == 4200.0);
    assert(!four.CustomConfig() && four.Config().IsStock());
    assert(four.CylinderCount() == 1);
    four.SetRpm(1200);
    for (int i = 0; i < 800; ++i) {
        four.SetHealth(0, 0, 0, 0, 0, 0);
        four.Advance(.01);
    }
    const auto t = four.Telemetry();
    assert(four.State() == RunState::Running && t.fires > 0 && t.reason == 0);
    assert(std::abs(t.meanRpm - 1200) < 80);
    assert(t.pressureBar > 0 && t.pressureBar < 150);
    std::printf("4T unchanged: ceiling %.0f rpm, idle %.1f rpm\n",
                four.CutRpm(), t.meanRpm);
}

} // namespace

int main() {
    geometryAndLimits();
    limiter();
    powerbandHumps();
    pipeLengthShift();
    extremeAndDeterminism();
    highRevCost();
    fourStrokeUnchanged();
    std::printf("powerband_test: all checks passed\n");
    return 0;
}
