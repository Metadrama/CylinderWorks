// g++ -std=c++17 -O3 -Inative native/tests/dyno_test.cpp native/engine/core/cold_start.cpp -o /tmp/dyno
#include "engine/core/cold_start.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace engine;
namespace {
constexpr double pi = 3.141592653589793;
void run(ColdStart& s, int ms) {
    for (int n = 0; n < ms; n += 10) s.Advance(.01);
}

void manual(int id) {
    ColdStart s(id);
    s.SetIdle(true, .5);
    s.SetRpm(1200);
    assert(!s.Telemetry().dynoReady);
    run(s, 3000);
    assert(s.State() == RunState::Running && s.Telemetry().dynoReady);
    auto loaded = s;
    loaded.SetBrake(1);
    assert(!loaded.Telemetry().dynoReady);
    s.SetThrottle(1);
    loaded.SetThrottle(1);
    run(s, 400);
    run(loaded, 400);
    auto t = loaded.Telemetry();
    assert(t.dynoReady && t.meanRpm < s.Telemetry().meanRpm);
    assert(t.powerKw > t.brakeKw && t.brakeKw > 0);
    assert(std::abs(t.brakeKw - t.meanRpm * pi / 30000) < 1e-9);
    assert(std::abs(t.powerKw - t.torqueNm * t.meanRpm * pi / 30000) < 1e-9);
    const double disp = id ? loaded.Geometry().displacementCc : pi * 30 * 30 * 80 / 1000;
    assert(std::abs(t.bmepBar - (id ? 2 : 4) * pi * t.torqueNm * 10 / disp) < 1e-9);
    assert(t.egtK > 300 && t.fuelGph > 0 && t.vePct > 0 && t.lambda > 0);
    loaded.SetBrake(0);
    run(loaded, 150);
    assert(loaded.Telemetry().meanRpm > t.meanRpm);
    loaded.SetBrake(100);
    assert(loaded.Telemetry().brakeNm == 16);
    loaded.SetThrottle(0);
    run(loaded, 3000);
    assert(loaded.State() == RunState::Failed && loaded.Telemetry().reason == 10);
    assert(loaded.ActualRpm() == 0 && !loaded.Telemetry().dynoReady);
    loaded.SetBrake(-5);
    assert(loaded.Telemetry().brakeNm == 0);
    loaded.SetBrake(NAN);
    assert(loaded.Telemetry().brakeNm == 0);
}

DynoPull pull(EngineTune tune = {}, double nm = 2, double step = .02) {
    ColdStart s(1);
    s.SetTune(tune);
    const double inertia = s.inertia;
    s.SetTune(tune);
    s.Rebuild();
    assert(s.inertia == inertia);
    s.SetIdle(false, .7);
    s.SetPull(true, nm);
    assert(s.Pull().status == DynoPull::Preparing && s.Telemetry().mechanicalIdle);
    assert(s.Telemetry().idleScrew == .5 && s.Telemetry().brakeNm == 0);
    run(s, 3000);
    assert(s.Pull().status == DynoPull::Collecting && s.Telemetry().brakeNm == nm);
    assert(s.Telemetry().throttleDemand == 1 && !s.Pull().count);
    for (int i = 0; i < 20000 && s.Pull().Active(); ++i) s.Advance(step);
    auto p = s.Pull();
    assert(!s.Telemetry().mechanicalIdle && s.Telemetry().idleScrew == .7);
    assert(!s.Telemetry().brakeNm && !s.Telemetry().throttleDemand);
    if (nm == 16) {
        assert(p.status == DynoPull::Interrupted && s.Telemetry().reason == 10);
        return p;
    }
    assert(p.status == DynoPull::Complete && p.elapsed <= 8.0001);
    assert(p.count > 10 && p.count <= 128);
    for (int i = 0; i < p.count; ++i) {
        const auto* a = &p.samples[7 * i];
        for (int j = 0; j < 7; ++j) assert(std::isfinite(a[j]));
        assert(std::abs(a[2] - a[0] * pi * a[1] / 30000) < 1e-10);
        assert(a[4] > 0 && a[5] > 0 && a[6] > 300);
    }
    // Pulls now end near the mean-piston-speed cut rather than the old
    // 5,400 rpm ceiling; an added flywheel still coasts down from ~11,000 rpm
    // inside 12 s.
    run(s, 12000);
    assert(s.State() == RunState::Stopped && !s.ActualRpm() && s.Pull().samples == p.samples);
    return p;
}
} // namespace

int main() {
    const auto t = EngineTune{INFINITY, 0, 150, -20, 5, NAN, 200}.Clamped();
    assert(t.carbMm == 28 && t.pilotPct == 75 && t.mainPct == 125 && t.advanceDeg == -6);
    assert(t.flywheelKg == 2 && t.reedPct == 100 && t.coolingPct == 150);
    manual(0);
    manual(1);
    const auto stock = pull();
    assert(stock.samples == pull({}, 2, .0005).samples);
    assert(stock.samples == pull({}, 2, .05).samples);
    const auto zero = pull({}, 0);
    const auto five = pull({}, 5);
    std::fprintf(stderr, "pull elapsed: stock=%.3f zero=%.3f five=%.3f stockRows=%d zeroRows=%d\n",
                 stock.elapsed, zero.elapsed, five.elapsed, stock.count, zero.count);
    // The coupled expansion chamber and scavenging model intentionally
    // re-baselined the two-stroke torque curve: a 5 Nm load now keeps the
    // engine on the pipe instead of lugging below the old 5,400 rpm ceiling.
    assert(stock.elapsed > zero.elapsed && five.elapsed > stock.elapsed);
    assert(five.elapsed <= 8.0001);
    pull({}, 16);
    EngineTune fly;
    fly.flywheelKg = 2;
    const auto heavy = pull(fly);
    assert(heavy.elapsed > stock.elapsed + .5);
    assert(pull({22}).elapsed > stock.elapsed);
    assert(pull({28, 100, 80}).elapsed > stock.elapsed);
    assert(pull({28, 85}).samples != stock.samples);
    assert(pull({28, 100, 100, 6}).elapsed < stock.elapsed);
    assert(pull({28, 100, 100, 0, 0, 150}).elapsed > stock.elapsed);
    ColdStart hot(1), cool(1), four(0);
    four.SetPull(true, 2);
    assert(!four.Pull().Active());
    hot.SetTune({28,100,100,0,0,100,50});
    for (auto* s : {&hot, &cool}) {
        s->SetPull(true, 2);
        run(*s, 4100);
        s->SetPull(false, 2);
        assert(s->Pull().status == DynoPull::Interrupted && !s->Telemetry().brakeNm);
        assert(s->State() == RunState::Coasting && !s->Telemetry().throttleDemand);
    }
    assert(hot.Telemetry().headTempK > cool.Telemetry().headTempK);
    hot.ResetCold();
    hot.SetFault(2);
    hot.SetPull(true, 2);
    run(hot, 4000);
    assert(hot.Pull().status == DynoPull::Interrupted && !hot.Pull().count);
    assert(hot.Telemetry().fault == 2 && hot.Telemetry().wear > 0);
    std::printf("Dyno checks passed: 2 Nm, stock %.4f s (%d samples), +2 kg %.4f s (%d samples) after settling\n",
                stock.elapsed-3, stock.count, heavy.elapsed-3, heavy.count);
}
