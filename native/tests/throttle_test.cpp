// Link with native/engine/core/cold_start.cpp, -Inative.
#include "engine/core/cold_start.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace engine;

struct Charge : AudioSink {
    double intake = 0, energy = 0;
    void Push(const AudioSource& s, float) noexcept override {
        intake += s.intake * kAudioTickSeconds;
        energy += s.heat;
    }
};

static void run(ColdStart& s, int seconds, int hz = 60, AudioSink* sink = nullptr) {
    for (int i = 0; i < seconds * hz; ++i) {
        s.Advance(1.0 / hz, sink);
        const auto t = s.Telemetry();
        assert(t.pressureBar > 0 && t.pressureBar < 150 && t.caseBar > 0 && t.caseBar < 2);
        assert(t.throttleOpening >= 0 && t.throttleOpening <= 1);
        assert(s.ActualRpm() < s.CutRpm() + 150);
    }
}

static void sweep(int id, double idle, bool mechanical = false) {
    ColdStart base(id);
    if (mechanical) base.SetIdle(true, .5);
    base.SetThrottle(1);
    assert(!base.Telemetry().throttleDemand && base.State() == RunState::Stopped);
    base.SetRpm(idle);
    base.SetThrottle(1);
    assert(!base.Telemetry().throttleDemand);
    run(base, 10);
    assert(base.State() == RunState::Running);
    double previous = 0;
    for (double demand : {0., .2, 1.}) {
        auto s = base, silent = base;
        Charge charge;
        s.SetThrottle(demand);
        silent.SetThrottle(demand);
        assert(s.Target() == idle && s.Omega() == base.Omega());
        run(s, 1, 30, &charge);
        run(silent, 1, 120);
        assert(s.Angle() == silent.Angle() && s.Omega() == silent.Omega());
        assert(s.Telemetry().pressureBar == silent.Telemetry().pressureBar);
        assert(s.Telemetry().throttleOpening == demand && charge.energy > 0);
        const double mean = s.Telemetry().meanRpm;
        assert(mean > previous + 100);
        previous = mean;
        std::printf("%dT %s idle %.0f travel %.0f%% after 1s: %.0f rpm, %.2f g inducted, %.0f J\n",
                    id ? 2 : 4, mechanical ? "screw" : "lab", idle, demand * 100, mean,
                    charge.intake * 1000, charge.energy);
        if (demand == 1) {
            bool cut = false, recovered = false;
            for (int i = 0; i < 8000; ++i) {
                s.Advance(.0005);
                const auto t = s.Telemetry();
                assert(s.ActualRpm() < s.CutRpm() + 150 && t.peakBar < 150);
                cut |= t.reason == 8;
                recovered |= cut && t.reason == 0 && t.burn > 0;
            }
            assert(cut && recovered);
            auto stop = s;
            stop.SetRpm(0);
            stop.SetThrottle(1);
            assert(!stop.Telemetry().throttleDemand && !stop.Telemetry().throttleOpening);
            run(stop, 7);
            assert(stop.State() == RunState::Stopped);
        }
        s.SetThrottle(0);
        s.Advance(.005);
        if (demand) assert(s.Telemetry().throttleOpening > 0 && s.Telemetry().throttleOpening < demand);
        s.Advance(.04);
        s.Advance(.02);
        assert(!s.Telemetry().throttleOpening && s.Target() == idle);
        run(s, 10);
        // A screw-set two-stroke has no governor and drifts with head
        // temperature on the coupled pipe; the lab governor stays tighter.
        assert(s.State() == RunState::Running &&
               std::abs(s.Telemetry().meanRpm - idle) < (id == 1 && mechanical ? 180 : 60));
    }
    base.SetThrottle(2);
    assert(base.Telemetry().throttleDemand == 1);
    base.Advance(.05);
    base.SetThrottle(NAN);
    assert(!base.Telemetry().throttleDemand);
    base.Advance(.05);
    assert(!base.Telemetry().throttleOpening);
    base.SetThrottle(.5);
    base.ResetCold();
    assert(!base.Telemetry().throttleDemand && !base.Telemetry().throttleOpening);
}

static void blips(int id) {
    ColdStart s(id);
    const double idle = s.Telemetry().minIdle;
    s.SetRpm(idle);
    run(s, 4, 100);
    bool cut = false;
    for (int i = 0; i < 6; ++i) {
        s.SetThrottle(.7);
        for (int j = 0; j < 30; ++j) s.Advance(.01);
        s.SetThrottle(0);
        for (int j = 0; j < 90; ++j) {
            s.Advance(.01);
            if (s.Telemetry().reason == 9) {
                cut = true;
                assert(!s.Telemetry().burn);
            }
        }
        assert(s.State() == RunState::Running);
    }
    run(s, 6);
    assert(cut == (id == 0));
    assert(s.State() == RunState::Running && std::abs(s.Telemetry().meanRpm - idle) < 60);
}

static void mechanicalBlips(int id) {
    ColdStart a(id), b(id);
    a.SetIdle(true, .5);
    b.SetIdle(true, .5);
    a.SetRpm(1);
    b.SetRpm(3000);
    Charge observed;
    // Compare each 30 Hz frame to four silent 120 Hz steps, from first
    // cranking through catching, speed cut, spring return and recovery.
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            a.Advance(1. / 30, &observed, .25f);
            for (int j = 0; j < 4; ++j) b.Advance(1. / 120);
            const auto x = a.Telemetry(), y = b.Telemetry();
            assert(a.Omega() == b.Omega() && a.Angle() == b.Angle() && a.State() == b.State());
            assert(x.pressureTrace == y.pressureTrace && x.pressureBar == y.pressureBar);
            assert(x.meanRpm == y.meanRpm && x.caseBar == y.caseBar);
            assert(x.fires == y.fires && x.misses == y.misses && x.reason == y.reason);
            assert(x.reason != 9 && a.ActualRpm() < a.CutRpm() + 150);
        }
    };
    frames(180);
    assert(a.State() == RunState::Running && observed.energy > 0);
    assert(std::abs(a.Telemetry().meanRpm - 1200) < (id == 1 ? 180 : 30));
    a.SetRpm(3000);
    b.SetRpm(900);
    for (int i = 0; i < 6; ++i) {
        a.SetThrottle(.7);
        b.SetThrottle(.7);
        frames(9);
        assert(a.Telemetry().meanRpm > 1400);
        a.SetThrottle(0);
        b.SetThrottle(0);
        frames(27);
        assert(a.State() == RunState::Running && !a.Telemetry().throttleOpening);
    }
    frames(240);
    assert(a.State() == RunState::Running &&
           std::abs(a.Telemetry().meanRpm - 1200) < (id == 1 ? 180 : 30));
}

static void loadResponse(int id, bool mechanical) {
    ColdStart s(id);
    s.SetIdle(mechanical, .5);
    s.SetRpm(1200);
    run(s, 11);
    const double idle = s.Telemetry().meanRpm;
    const double speed = s.Omega();
    const double drag = s.dryFriction;
    s.dryFriction += .4; // constant additional resisting torque, N m
    assert(s.Omega() == speed);
    run(s, 10);
    const double loaded = s.Telemetry().meanRpm;
    const double idleTol = id == 1 && mechanical ? 180 : 20;
    assert(s.State() == RunState::Running && std::abs(idle - 1200) < idleTol);
    if (mechanical) assert(loaded < idle - 40);
    else assert(std::abs(loaded - 1200) < 10);
    s.dryFriction = drag;
    run(s, 10);
    const double recoveryTol = id == 1 && mechanical ? 180 : 10;
    assert(s.State() == RunState::Running &&
           std::abs(s.Telemetry().meanRpm - idle) < recoveryTol);
    std::printf("%dT %s +0.4 Nm: %.0f -> %.0f -> %.0f rpm\n", id ? 2 : 4,
                mechanical ? "screw" : "lab", idle, loaded, s.Telemetry().meanRpm);
}

int main() {
    for (int id : {0, 1}) {
        blips(id);
        mechanicalBlips(id);
        for (bool mechanical : {false, true}) loadResponse(id, mechanical);
        for (double idle : {1200., 2400.}) sweep(id, idle);
        sweep(id, 1200, true);
    }
}
