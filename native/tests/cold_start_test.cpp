// From project root: g++ -std=c++17 -O3 -Inative native/tests/cold_start_test.cpp native/engine/core/cold_start.cpp -o /tmp/cw-test && /tmp/cw-test
#include "../engine/core/cold_start.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

using engine::ColdStart;
using engine::RunState;
constexpr double deg = 3.141592653589793 / 180;

static void liftLaw() {
    for (bool intake : {true, false}) {
        const double open = intake ? 710 : 505;
        for (double offset : {-720., 0., 720.}) {
            const auto lift = [&](double d) { return ColdStart::LiftMm((open + offset + d) * deg, intake); };
            assert(lift(-1) == 0 && lift(226) == 0);
            assert(lift(0) < 1e-12 && lift(225) < 1e-12);
            assert(std::abs(lift(56.25) - 2.5) < 1e-12);
            assert(std::abs(lift(112.5) - 5) < 1e-12);
        }
    }
}

static void cycleTelemetry() {
    ColdStart s;
    auto prev = s.Telemetry();
    assert(std::abs(prev.temperatureK - 293.15) < 1e-9);
    assert(std::abs(prev.pressureBar - 1.01325) < 1e-9);
    assert(prev.intakeMm > 0 && prev.exhaustMm > 0); // overlap, but no gas motion
    assert(!prev.intakeFlow && !prev.exhaustFlow && !prev.spark && !prev.burn && !prev.traceReady);
    s.SetRpm(1200);
    // Independently bracket the first trace with observable 0.5 ms tick endpoints.
    std::array<double, 145> reference{prev.pressureBar};
    int sample = 1;
    int wraps = 0;
    bool spark = false, glow = false, decay = false;
    bool intake = false, blowdown = false, reverseIntake = false, reverseExhaust = false;
    double hottest = 0;
    for (int i = 0; i < 4000 && wraps < 3; ++i) {
        const double phase = s.Angle();
        s.Advance(0.0005);
        const auto t = s.Telemetry();
        const double angle = s.Angle();
        assert(t.volumeCc == ColdStart::Volume(angle) * 1e6);
        assert(t.temperatureK > 100 && t.temperatureK < 4000);
        hottest = std::max(hottest, t.temperatureK);
        assert(t.intakeMm == ColdStart::LiftMm(angle, true));
        assert(t.exhaustMm == ColdStart::LiftMm(angle, false));
        assert(std::abs(t.intakeFlow) < 1 && std::abs(t.exhaustFlow) < 1);
        if (!t.intakeMm) assert(!t.intakeFlow);
        if (!t.exhaustMm) assert(!t.exhaustFlow);
        intake |= t.intakeFlow > 1e-3;
        blowdown |= t.exhaustFlow < -1e-3;
        reverseIntake |= t.intakeFlow < -1e-6;
        reverseExhaust |= t.exhaustFlow > 1e-6;
        assert(t.spark >= 0 && t.spark <= 1 && t.burn >= 0 && t.burn <= 1);
        if (!t.fires) assert(!t.burn);
        if (t.spark > 0) {
            assert(angle >= 345 * deg && angle < 370 * deg);
            if (!spark) assert(!t.fires && !t.burn);
            spark = true;
        }
        if (t.burn > 0) {
            assert(spark && angle >= 345 * deg && angle < 505 * deg);
            glow |= t.burn > 0.9;
            if (t.burn < prev.burn) {
                assert(angle > 360 * deg);
                decay = true;
            }
        }
        if (wraps == 0) {
            const double end = angle < phase ? angle + 720 * deg : angle;
            while (sample <= 144 && sample * 5 * deg <= end) {
                const double u = (sample * 5 * deg - phase) / (end - phase);
                reference[sample++] = prev.pressureBar + u * (t.pressureBar - prev.pressureBar);
            }
            if (angle < phase) {
                assert(sample == 145);
                for (int j = 0; j < sample; ++j)
                    assert(std::abs(t.pressureTrace[j] - reference[j]) < 0.02 * reference[j]);
            }
        }
        if (angle < phase) {
            ++wraps;
            assert(t.traceReady && t.pressureTrace.size() == 145);
            assert(std::abs(t.pressureTrace.front() - (wraps == 1 ? 1.01325 : prev.pressureTrace.back())) < 1e-9);
            for (double p : t.pressureTrace) assert(p > 0 && p < 150);
            const auto peak = std::max_element(t.pressureTrace.begin(), t.pressureTrace.end());
            assert(peak >= t.pressureTrace.begin() + 72 && peak < t.pressureTrace.begin() + 80);
            assert(std::abs(*peak - t.peakBar) < 0.05 * t.peakBar);
        } else {
            assert(t.traceReady == (wraps != 0));
            assert(t.pressureTrace == prev.pressureTrace); // never publish partial samples
        }
        prev = t;
    }
    assert(wraps == 3 && spark && glow && decay && hottest > 1500);
    assert(intake && blowdown && reverseIntake && reverseExhaust);
}

static void run(ColdStart& sim, int seconds, int fps = 60) {
    for (int i = 0; i < seconds * fps; ++i) {
        sim.Advance(1.0 / fps);
        const auto t = sim.Telemetry();
        assert(sim.Angle() >= 0 && sim.Angle() < 4 * std::acos(-1.0));
        assert(t.pressureBar > 0 && t.pressureBar < 150);
        // A coasting shaft may rebound backwards against compression; powered
        // states remain forward-only.
        if (sim.State() != RunState::Coasting) assert(sim.ActualRpm() >= 0);
        assert(sim.ActualRpm() > -4000 && sim.ActualRpm() < 4000);
    }
}

static void idleAndStop() {
    ColdStart s;
    s.SetRpm(1200);
    assert(s.State() == RunState::Cranking);
    const auto initial = s.Telemetry();
    assert(std::abs(initial.busVolts - 9.559) < 0.005);
    assert(std::abs(initial.currentAmps - 183.82) < 0.05);
    double first = 0, released = 0, running = 0, peak = 0;
    int wraps = 0;
    for (int i = 1; i <= 20000; ++i) {
        const double phase = s.Angle();
        s.Advance(0.0005);
        const auto t = s.Telemetry();
        if (t.fires && !first) first = i * 0.0005;
        if (s.State() == RunState::Catching && !released) released = i * 0.0005;
        if (released) {
            assert(t.currentAmps == 0);
            if (phase > s.Angle()) ++wraps;
        }
        if (s.State() == RunState::Running && !running) {
            assert(wraps >= 4 && t.fires >= 4);
            running = i * 0.0005;
        }
        peak = std::max(peak, t.pressureBar);
    }
    assert(std::abs(first - 0.6290) < 0.001);
    assert(std::abs(released - 0.6435) < 0.001);
    assert(std::abs(running - 0.9465) < 0.001);
    assert(std::abs(peak - 34.75) < 0.05);
    assert(s.State() == RunState::Running && std::abs(s.Telemetry().meanRpm - 1200) <= 60);
    std::printf("Healthy: fire %.4f s, release %.4f s, running %.4f s, peak %.2f bar, mean at 10 s %.1f rpm\n",
                first, released, running, peak, s.Telemetry().meanRpm);
    const int fires = s.Telemetry().fires;
    s.SetRpm(0);
    assert(s.State() == RunState::Coasting);
    run(s, 3);
    assert(s.State() == RunState::Stopped && s.ActualRpm() == 0);
    const auto stopped = s.Telemetry();
    assert(stopped.fires == fires && stopped.traceReady && s.Angle() != 0);
    assert(!stopped.intakeFlow && !stopped.exhaustFlow && !stopped.spark && !stopped.burn);
    s.SetRpm(1200);
    // A warm restart needs the remainder of this cycle plus a whole fresh cycle.
    int warmWraps = 0;
    for (int i = 0; i < 4000 && warmWraps < 2; ++i) {
        const double phase = s.Angle();
        s.Advance(0.0005);
        if (s.Angle() < phase) ++warmWraps;
        const auto t = s.Telemetry();
        assert(t.traceReady == (warmWraps == 2));
        if (!t.traceReady) {
            assert(t.meanRpm == 0 && t.peakBar == 0);
            for (double p : t.pressureTrace) assert(p == 0);
        } else {
            for (double p : t.pressureTrace) assert(p > 0);
        }
    }
    assert(warmWraps == 2);
    run(s, 5);
    assert(s.State() == RunState::Running);
}

static void mechanicalIdle(int id) {
    ColdStart s(id);
    assert(!s.Telemetry().mechanicalIdle && s.Telemetry().idleScrew == .5);
    s.SetIdle(true, 2);
    assert(s.Telemetry().idleScrew == 1);
    s.SetIdle(true, .4);
    s.ResetCold();
    assert(s.Telemetry().mechanicalIdle && s.Telemetry().idleScrew == .4);
    s.SetIdle(true, NAN);
    assert(s.Telemetry().idleScrew == .5 && s.State() == RunState::Stopped);
    s.SetRpm(3000);
    run(s, 6);
    const auto nominal = s.Telemetry();
    // A fixed two-stroke idle screw holds less speed as the chamber and pipe
    // warm up (leaner trapping and stronger wave scavenging), so the nominal
    // 1,200 rpm pierces a realistic warm-up drift that the four-stroke map
    // does not have.
    const double nominalTol = id ? 100.0 : 30.0;
    double low = s.ActualRpm(), high = low;
    for (int i = 0; i < 6000; ++i) {
        s.Advance(.0005);
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Running && !t.currentAmps && !t.reason);
        assert(!t.throttleDemand && !t.throttleOpening && t.misses == nominal.misses);
        assert(std::abs(t.meanRpm - 1200) < nominalTol);
        low = std::min(low, s.ActualRpm());
        high = std::max(high, s.ActualRpm());
    }
    assert(low > 950 && high < 1400 && high - low > 50); // real compression ripple
    assert(s.Telemetry().fires > nominal.fires + 20);
    std::printf("%dT mechanical idle: mean %.1f, instantaneous %.1f–%.1f rpm\n",
                id ? 2 : 4, nominal.meanRpm, low, high);

    double previous = 0;
    for (double screw : {.4, .5, .7, 1.}) {
        const double speed = s.Omega();
        s.SetIdle(true, screw);
        assert(s.Omega() == speed && !s.Telemetry().currentAmps);
        run(s, 7);
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Running && t.meanRpm > previous + 100);
        assert(t.idleScrew == screw && !t.throttleDemand && !t.throttleOpening);
        previous = t.meanRpm;
    }
    // Changing modes while running must engage/disengage the lab controller.
    s.SetIdle(false, .5);
    run(s, 12);
    assert(std::abs(s.Telemetry().meanRpm - 3000) < 60);
    const double warmTol = id ? 180.0 : 30.0;
    s.SetIdle(true, .5);
    run(s, 8);
    assert(std::abs(s.Telemetry().meanRpm - 1200) < warmTol);

    const double speed = s.Omega();
    s.SetIdle(true, -1);
    assert(s.Omega() == speed && s.Telemetry().idleScrew == 0);
    s.Advance(.05);
    assert(s.State() == RunState::Running && s.Omega() > 0);
    run(s, 5);
    assert(s.State() == RunState::Failed && s.Telemetry().reason == 10);
    assert(!s.Omega() && !s.Target() && !s.Telemetry().currentAmps);
    const double stalledAngle = s.Angle();
    s.SetIdle(true, .5);
    run(s, 1);
    assert(s.State() == RunState::Failed && s.Angle() == stalledAngle && !s.Omega());
    s.SetRpm(900);
    assert(s.State() == RunState::Cranking && !s.Omega() && !s.Telemetry().reason);
    const double restartTol = id ? 180.0 : 30.0;
    run(s, 7);
    assert(s.State() == RunState::Running && std::abs(s.Telemetry().meanRpm - 1200) < restartTol);
    s.SetRpm(0);
    assert(s.State() == RunState::Coasting && s.Omega() > 0);
    run(s, 4);
    assert(s.State() == RunState::Stopped && !s.Telemetry().reason && !s.Omega());
}

static void faults() {
    for (int fault : {1, 2, 3}) {
        ColdStart s;
        s.SetFault(fault);
        s.SetRpm(1200);
        double lo = 1e9, hi = 0;
        bool discharged = false;
        for (int i = 1; i <= 10000; ++i) {
            s.Advance(0.0005);
            if (i % 20 == 0 && i > 2000 && i < 8000) {
                lo = std::min(lo, s.ActualRpm());
                hi = std::max(hi, s.ActualRpm());
            }
            const auto sample = s.Telemetry();
            assert(sample.fault == fault && sample.fires == 0 && sample.burn == 0);
            discharged |= sample.spark > 0;
            assert(s.State() == RunState::Cranking || s.State() == RunState::Failed);
        }
        assert(discharged == (fault == 3)); // rich mixture can miss despite a discharge
        run(s, 2);
        const auto t = s.Telemetry();
        assert(s.State() == RunState::Failed && t.currentAmps == 0);
        assert(t.traceReady && !t.spark && !t.burn && !t.intakeFlow && !t.exhaustFlow);
        assert(t.reason == fault && t.misses > 0 && hi - lo > 40);
        std::printf("Fault %d: %.1f–%.1f rpm, %d misses, %d fires, reason %d\n", fault, lo, hi, t.misses, t.fires, t.reason);
        s.ResetCold();
        const auto reset = s.Telemetry();
        assert(s.State() == RunState::Stopped && reset.fault == fault && !reset.misses);
        assert(!reset.traceReady && !reset.spark && !reset.burn);
        for (double p : reset.pressureTrace) assert(p == 0);
        s.SetFault(0);
        s.SetRpm(1200);
        run(s, 5);
        assert(s.State() == RunState::Running);
    }
    ColdStart s;
    s.SetRpm(1200);
    s.Advance(0.05);
    s.SetRpm(0);
    assert(s.Telemetry().currentAmps == 0);
    run(s, 2);
    assert(s.State() == RunState::Stopped && !s.Telemetry().fires);
}

static void passiveCoast(int id) {
    ColdStart base(id);
    base.SetRpm(2100);
    run(base, 10);
    assert(base.State() == RunState::Running);
    // Cut on an unfired induction stroke, with no remaining chemical release.
    for (int i = 0; i < 400 && (base.Angle() < 165*deg || base.Angle() > 195*deg); ++i)
        base.Advance(.0005);
    const auto start = base.Telemetry();
    assert(!start.burn && !start.spark);
    base.SetRpm(0);
    auto s = base;
    bool reversed = false;
    double travel = 0, work = 0, peak = 0;
    for (int i = 0; i < 12000 && s.State() == RunState::Coasting; ++i) {
        const double a = s.Angle(), speed = s.Omega();
        const auto prev = s.Telemetry();
        s.Advance(.0005);
        const auto t = s.Telemetry();
        assert(!t.currentAmps && !t.burn && !t.spark && !t.burnProgress);
        assert(t.fires == start.fires && t.misses == start.misses && !t.dynoReady);
        assert(s.Angle() >= 0 && s.Angle() < (id ? 360 : 720)*deg);
        if (s.Omega() >= 0 && speed >= 0) continue;
        // Independently integrate net pressure work (bar * cc = .1 J).
        // A pressure rebound can increase kinetic energy, but cannot supply
        // more than the gas released, even while the crank turns backwards.
        const double da = std::remainder(s.Angle()-a, (id ? 360 : 720)*deg);
        assert(da < 0 && s.Omega() <= 0);
        travel -= da;
        work += .05 * (prev.pressureBar-prev.caseBar+t.pressureBar-t.caseBar) *
                      (t.volumeCc-prev.volumeCc);
        const double kinetic = .5*s.inertia*s.Omega()*s.Omega();
        assert(kinetic + s.dryFriction*travel <= work + .002);
        peak = std::max(peak, kinetic);
        if (!reversed) {
            assert(speed == 0 && prev.pressureBar > prev.caseBar);
            auto restart = s;
            restart.SetRpm(1200);
            assert(restart.State() == RunState::Cranking && restart.Angle() == s.Angle());
            run(restart, 5);
            assert(restart.State() == RunState::Running);
            s.SetRpm(0); // repeated stop requests must not pin a reversing shaft
            reversed = true;
        }
    }
    assert(reversed && travel > 5*deg && travel < 180*deg && peak > .1 && peak < 25);
    assert(s.State() == RunState::Stopped && !s.Omega());
    const auto settled = s.Telemetry();
    const double rest = s.Angle();
    run(s, 20);
    assert(s.State() == RunState::Stopped && s.Angle() == rest && !s.Omega());
    assert(s.Telemetry().pressureBar == settled.pressureBar);
    // No bench drag: seal friction and gas losses still lead to true rest,
    // not an indefinitely creeping crank close to a pressure equilibrium.
    ColdStart light(id);
    light.SetRpm(3000);
    run(light, 10);
    for (int phase = 0; phase < 10; ++phase) {
        light.Advance(.002);
        auto free = light;
        free.dryFriction = free.viscousFriction = 0;
        free.SetRpm(0);
        for (int i = 0; i < 400 && free.State() == RunState::Coasting; ++i) free.Advance(.05);
        assert(free.State() == RunState::Stopped && !free.Omega());
    }
    for (double brake : {0., 16.}) {
        auto other = base;
        other.SetBrake(brake);
        for (int i = 0; i < 120; ++i) other.Advance(.05);
        assert(other.State() == RunState::Stopped && !other.Omega());
        if (!brake) assert(other.Angle() == rest);
    }
}

int main() {
    // Fixed storage for up to five inline cylinders (each with its own trace
    // buffers and telemetry) plus the existing four-stroke state; no per-tick heap.
    // Each two-stroke cylinder owns a 96-cell exhaust pipe, so five cylinders
    // plus the four-stroke state remain well within 64 KiB of fixed storage.
    static_assert(sizeof(ColdStart) < 64 * 1024);
    static_assert(ColdStart::kRadius == 0.04 && ColdStart::kRod == 0.1204);
    const double pi = std::acos(-1.0);
    assert(std::abs(ColdStart::Volume(0) * 1e6 - 30.15929) < 0.001);
    assert(std::abs(ColdStart::Volume(pi / 2) * 1e6 - 162.59270) < 0.001);
    assert(std::abs(ColdStart::Volume(pi) * 1e6 - 256.35396) < 0.001);
    assert(std::abs(ColdStart::StarterCurrent(250 * pi / 30, false) - 29.82) < 0.05);
    assert(ColdStart::StarterCurrent(310 * pi / 30, false) == 0);
    assert(std::abs(ColdStart::BurnFraction(0.5) - 0.57890) < 0.0001);
    assert(ColdStart::BurnFraction(0) == 0 && ColdStart::BurnFraction(1) == 1);
    liftLaw();
    cycleTelemetry();
    idleAndStop();
    for (int id : {0, 1}) passiveCoast(id);
    faults();
    for (int id : {0, 1}) mechanicalIdle(id);
    for (int target : {900, 1200, 1800, 2400, 3000}) {
        ColdStart a, b;
        a.SetRpm(target);
        b.SetRpm(target);
        run(a, 10, 30);
        run(b, 10, 120);
        const auto x = a.Telemetry(), y = b.Telemetry();
        assert(a.State() == RunState::Running && b.State() == a.State());
        assert(std::abs(x.meanRpm - target) < (target == 3000 ? 250 : 60));
        assert(a.ActualRpm() == b.ActualRpm() && a.Angle() == b.Angle());
        assert(x.fires == y.fires && x.misses == y.misses);
        assert(x.meanRpm == y.meanRpm && x.peakBar == y.peakBar && x.pressureBar == y.pressureBar);
        assert(x.temperatureK == y.temperatureK && x.volumeCc == y.volumeCc);
        assert(x.intakeMm == y.intakeMm && x.exhaustMm == y.exhaustMm);
        assert(x.intakeFlow == y.intakeFlow && x.exhaustFlow == y.exhaustFlow);
        assert(x.spark == y.spark && x.burn == y.burn);
        assert(x.traceReady && y.traceReady && x.pressureTrace == y.pressureTrace);
    }
    std::puts("Cold-start tests passed");
}
