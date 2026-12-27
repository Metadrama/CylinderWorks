// g++ -std=c++17 -O3 -Inative native/tests/engine_audio_test.cpp native/engine/core/{engine_audio,cold_start}.cpp -o /tmp/audio-test
// /tmp/audio-test [optional-output.wav]
#include "engine/core/cold_start.h"
#include "engine/core/engine_audio.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace engine;
using Samples = std::vector<float>;
constexpr int rate = 48000;

static double rms(const Samples& pcm, int begin, int end) {
    double sum = 0;
    for (int i = begin; i < end; ++i) {
        assert(std::isfinite(pcm[i]) && std::abs(pcm[i]) <= .86f);
        sum += pcm[i] * pcm[i];
    }
    return std::sqrt(sum / (end - begin));
}

static int transit(float metres, int hz, float speed) {
    return int(std::lround(metres * hz / speed));
}

static void chamber(int hz) {
    ExpansionChamber pipe;
    const auto impulse = [&](const ChamberGeometry& g, int firstReturn, float sign) {
        pipe.Tune(hz, g);
        const auto travel = [&](float m) { return transit(m, hz, g.soundSpeed); };
        const int arrival = travel(g.header) + 3 * travel(g.diffuser / 3) + travel(g.belly)
                            + 3 * travel(g.baffle / 3) + travel(g.stinger);
        double energy = 0, late = 0;
        for (int i = 0; i < hz / 10; ++i) {
            const auto w = pipe.Step(i == 0 ? 1.f : 0.f);
            if (i < firstReturn) assert(w.returning == 0);
            if (i == firstReturn) assert(sign * w.returning > 0);
            if (i < arrival) assert(w.outlet == 0);
            if (i == arrival) assert(w.outlet > 0);
            const double e = w.returning * w.returning + w.outlet * w.outlet;
            energy += e;
            if (i > hz / 25) late += e;
        }
        assert(energy > .001 && energy < 1 && late < energy * 1.e-10);
        return arrival;
    };
    ChamberGeometry g;
    const auto travel = [&](float m) { return transit(m, hz, g.soundSpeed); };
    const int header = travel(g.header);
    const int stock = impulse(g, 2 * header, -1);
    g.header += .08f;
    assert(impulse(g, 2 * travel(g.header), -1) > stock);
    g.soundSpeed = 610;
    assert(impulse(g, 2 * travel(g.header), -1) < stock);

    // Flatten the diffuser: first return is now the positive baffle echo.
    // With both cones flat, only the inverted open-end reflection remains.
    g.inletDiameter = g.bellyDiameter;
    const int baffle = travel(g.header) + 3 * travel(g.diffuser / 3) + travel(g.belly);
    const int length = impulse(g, 2 * baffle, 1);
    g.outletDiameter = g.bellyDiameter;
    impulse(g, 2 * length, -1);

    // Retuning must remove live travelling waves as well as filter history.
    for (int i = 0; i < hz / 10; ++i) pipe.Step(1);
    pipe.Tune(hz);
    for (int i = 0; i < hz / 100; ++i) {
        const auto w = pipe.Step(0);
        assert(w.returning == 0 && w.outlet == 0);
    }
    std::printf("%d Hz: header echo %d, stinger %d samples\n", hz, 2 * header, stock);
}

static int impulseOutlet(const ChamberGeometry& g, int hz) {
    ExpansionChamber pipe;
    pipe.Tune(hz, g);
    for (int i = 0; i < hz / 4; ++i)
        if (pipe.Step(i == 0 ? 1.f : 0.f).outlet != 0) return i;
    return -1;
}

static Samples scaledPcm(float lengthScale, float diameterScale, float caseScale) {
    EngineAudio audio;
    audio.Configure(rate);
    AudioSource src{};
    src.engineId = 1;
    src.omega = 180;
    src.pressure = 101325;
    src.acousticLength = lengthScale;
    src.acousticDiameter = diameterScale;
    src.acousticCase = caseScale;
    for (int i = 0; i < 320; ++i) {
        const bool fire = i % 40 == 20, draw = i % 40 == 30;
        src.heat = fire ? 25.f : 0.f;
        src.pressure = fire ? 5e5f : 101325.f;
        src.exhaust = fire ? -.05f : 0.f;
        src.blowdown = fire ? .02f : 0.f;
        src.induction = draw ? .01f : 0.f;
        src.intake = draw ? .01f : 0.f;
        audio.Push(src, 1.f);
    }
    Samples pcm(rate / 2);
    audio.Render(pcm.data(), pcm.size());
    return pcm;
}

static Samples exactPcm(const Geometry2T& g) {
    EngineAudio audio;
    audio.Configure(rate);
    AudioSource src{};
    src.engineId = 1;
    src.omega = 180;
    src.pressure = 101325;
    src.acousticLength = float(g.AcousticLengthScale());
    src.acousticDiameter = float(g.AcousticDiameterScale());
    src.acousticCase = float(g.AcousticCaseScale());
    src.pipeHeader = float(g.pipeHeaderMm * .001);
    src.pipeDiffuser = float(g.pipeDiffuserMm * .001);
    src.pipeBelly = float(g.pipeBellyMm * .001);
    src.pipeBaffle = float(g.pipeBaffleMm * .001);
    src.pipeStinger = float(g.pipeStingerMm * .001);
    src.pipeInletDiameter = float(g.pipeHeaderDiameterMm * .001);
    src.pipeBellyDiameter = float(g.pipeBellyDiameterMm * .001);
    src.pipeOutletDiameter = float(g.pipeStingerDiameterMm * .001);
    for (int i = 0; i < 320; ++i) {
        const bool fire = i % 40 == 20, draw = i % 40 == 30;
        src.heat = fire ? 25.f : 0.f;
        src.pressure = fire ? 5e5f : 101325.f;
        src.exhaust = fire ? -.05f : 0.f;
        src.blowdown = fire ? .02f : 0.f;
        src.induction = draw ? .01f : 0.f;
        src.intake = draw ? .01f : 0.f;
        audio.Push(src, 1.f);
    }
    Samples pcm(rate / 2);
    audio.Render(pcm.data(), pcm.size());
    return pcm;
}

struct PipeSourceMon final : AudioSink {
    AudioSource last{};
    bool seen = false;
    void Push(const AudioSource& s, float) noexcept override {
        if (s.engineId == 1) {
            last = s;
            seen = true;
        }
    }
};

static void checkPipeFields(const AudioSource& s, const Geometry2T& g) {
    const auto near = [](float a, double b) {
        return std::abs(a - static_cast<float>(b)) < 1e-6f;
    };
    assert(s.pipeHeader > 0 && near(s.pipeHeader, g.pipeHeaderMm * .001));
    assert(near(s.pipeDiffuser, g.pipeDiffuserMm * .001));
    assert(near(s.pipeBelly, g.pipeBellyMm * .001));
    assert(near(s.pipeBaffle, g.pipeBaffleMm * .001));
    assert(near(s.pipeStinger, g.pipeStingerMm * .001));
    assert(near(s.pipeInletDiameter, g.pipeHeaderDiameterMm * .001));
    assert(near(s.pipeBellyDiameter, g.pipeBellyDiameterMm * .001));
    assert(near(s.pipeOutletDiameter, g.pipeStingerDiameterMm * .001));
}

static void geometryScaling() {
    struct ScaleMon final : AudioSink {
        float length = 0, diameter = 0, caseScale = 0;
        bool seen = false, unity = true;
        void Push(const AudioSource& s, float) noexcept override {
            if (s.engineId != 1) return;
            length = s.acousticLength;
            diameter = s.acousticDiameter;
            caseScale = s.acousticCase;
            seen = true;
            unity &= s.acousticLength == 1.f && s.acousticDiameter == 1.f && s.acousticCase == 1.f;
        }
    };
    ScaleMon stockMon, wideMon;
    ColdStart stock(1);
    stock.SetRpm(1200);
    for (int i = 0; i < 400; ++i) stock.Advance(kAudioTickSeconds, &stockMon);
    assert(stockMon.seen && stockMon.unity);
    const EngineConfig wide{58, 56, 112, 9, 86, 100, 3};
    ColdStart wideSim(1, wide);
    wideSim.SetRpm(1200);
    for (int i = 0; i < 400; ++i) wideSim.Advance(kAudioTickSeconds, &wideMon);
    assert(wideMon.seen);
    const auto g = MakeGeometry2T(wide);
    assert(std::abs(wideMon.length - float(g.AcousticLengthScale())) < 1e-6f);
    assert(std::abs(wideMon.diameter - float(g.AcousticDiameterScale())) < 1e-6f);
    assert(std::abs(wideMon.caseScale - float(g.AcousticCaseScale())) < 1e-6f);
    assert(wideMon.length != 1.f || wideMon.diameter != 1.f);
    // A live two-stroke hands the renderer the exact chamber geometry used by
    // the 1D solver and the 3D pipe, not just illustrative scales.
    PipeSourceMon stockPipe, widePipe, longPipe;
    ColdStart stockFieldSim(1);
    stockFieldSim.SetRpm(1200);
    for (int i = 0; i < 400; ++i) stockFieldSim.Advance(kAudioTickSeconds, &stockPipe);
    assert(stockPipe.seen);
    checkPipeFields(stockPipe.last, MakeGeometry2T(EngineConfig{}));
    ColdStart wideFieldSim(1, wide);
    wideFieldSim.SetRpm(1200);
    for (int i = 0; i < 400; ++i) wideFieldSim.Advance(kAudioTickSeconds, &widePipe);
    assert(widePipe.seen);
    checkPipeFields(widePipe.last, g);
    EngineConfig longCfg = wide;
    longCfg.pipeLength = 1400;
    ColdStart longFieldSim(1, longCfg);
    longFieldSim.SetRpm(1200);
    for (int i = 0; i < 400; ++i) longFieldSim.Advance(kAudioTickSeconds, &longPipe);
    assert(longPipe.seen);
    checkPipeFields(longPipe.last, MakeGeometry2T(longCfg));
    assert(longPipe.last.pipeBelly > widePipe.last.pipeBelly);

    // A longer pipe delays the stinger arrival by the added travel time.
    ChamberGeometry base;
    const float lengthScale = float(g.AcousticLengthScale());
    assert(lengthScale > 1.05f);
    for (const int hz : {44100, 48000, 192000}) {
        const int stockArrival = impulseOutlet(base, hz);
        ChamberGeometry longer = base;
        for (float* m : {&longer.header, &longer.diffuser, &longer.belly, &longer.baffle,
                         &longer.stinger}) *m *= lengthScale;
        const int arrival = impulseOutlet(longer, hz);
        const double expected = (base.header + base.diffuser + base.belly + base.baffle +
                                 base.stinger) * (lengthScale - 1) * hz / base.soundSpeed;
        assert(arrival > stockArrival);
        assert(std::abs((arrival - stockArrival) - expected) <= 4.0);
        // Widened ducts keep the same path length and junction timing.
        ChamberGeometry wider = longer;
        const float diameterScale = float(g.AcousticDiameterScale());
        wider.inletDiameter *= diameterScale;
        wider.bellyDiameter *= diameterScale;
        wider.outletDiameter *= diameterScale;
        assert(impulseOutlet(wider, hz) == arrival);
    }

    // Configured pipe, duct and reed-tract scales change the rendered sound
    // deterministically, stay bounded, and every path honours the limits.
    const Samples stockPcm = scaledPcm(1, 1, 1);
    assert(stockPcm == scaledPcm(1, 1, 1));
    assert(rms(stockPcm, 0, static_cast<int>(stockPcm.size())) > .01);
    const Samples pipePcm = scaledPcm(lengthScale, 1, 1);
    const Samples ductPcm = scaledPcm(1, 1.2f, 1);
    const Samples casePcm = scaledPcm(1, 1, 1.12f);
    int pipeDiff = 0, ductDiff = 0, caseDiff = 0;
    for (size_t i = 0; i < stockPcm.size(); ++i) {
        pipeDiff += std::abs(pipePcm[i] - stockPcm[i]) > 1e-4f;
        ductDiff += std::abs(ductPcm[i] - stockPcm[i]) > 1e-4f;
        caseDiff += std::abs(casePcm[i] - stockPcm[i]) > 1e-5f;
    }
    std::printf("scaled audio sample differences: pipe=%d duct=%d case=%d\n",
                pipeDiff, ductDiff, caseDiff);
    assert(pipeDiff > 200 && ductDiff > 200 && caseDiff > 20);
    for (const float invalid : {0.f, -2.f, 1e9f}) {
        const Samples fallback = scaledPcm(invalid, invalid, invalid);
        rms(fallback, 0, static_cast<int>(fallback.size()));
        assert(rms(fallback, 0, static_cast<int>(fallback.size())) > .01);
    }
    // Exact chamber dimensions drive the rendered chamber directly, including
    // the widened bores and an overridden tuned length.
    const Geometry2T stockGeo = MakeGeometry2T(EngineConfig{});
    const Geometry2T longGeo = MakeGeometry2T(longCfg);
    const Samples exactStock = exactPcm(stockGeo);
    assert(exactStock == exactPcm(stockGeo));
    assert(rms(exactStock, 0, static_cast<int>(exactStock.size())) > .01);
    const Samples exactWide = exactPcm(g);
    const Samples exactLong = exactPcm(longGeo);
    int exactWideDiff = 0, exactLongDiff = 0;
    for (size_t i = 0; i < exactStock.size(); ++i) {
        exactWideDiff += std::abs(exactWide[i] - exactStock[i]) > 1e-4f;
        exactLongDiff += std::abs(exactLong[i] - exactStock[i]) > 1e-4f;
    }
    std::printf("exact chamber audio sample differences: wide=%d long=%d\n",
                exactWideDiff, exactLongDiff);
    assert(exactWideDiff > 100 && exactLongDiff > 100);
    assert(exactLong != exactWide);
    std::printf("2T acoustic scales: pipe %.3f, duct %.3f, case %.3f\n",
                lengthScale, float(g.AcousticDiameterScale()), float(g.AcousticCaseScale()));
}

struct Monitor final : AudioSink {
    int ticks = 0, burns = 0, first = 0;
    bool burning = false, out = false, starter = false, seated = false, discharged = false;
    void Push(const AudioSource& s, float scale) noexcept override {
        assert(scale == 1 && s.pressure > 0 && s.heat >= 0);
        assert(s.induction >= 0 && s.blowdown >= 0 && s.peakJet >= s.blowdown);
        assert(s.seatTime >= 0 && s.seatTime < 1 && s.jetTime >= 0 && s.jetTime < 1);
        seated |= s.seating > 0;
        discharged |= s.peakJet > 0;
        ++ticks;
        if (s.heat > 0 && !burning) {
            if (!first) first = ticks;
            ++burns;
        }
        burning = s.heat > 0;
        out |= s.exhaust < -.001f;
        starter |= s.current > 5;
    }
};

static void sources(int id, int fault) {
    Monitor m;
    ColdStart a(id), b(id);
    for (auto sim : {&a, &b}) {
        sim->SetFault(fault);
        sim->SetRpm(1200);
    }
    int settled = 0, previousFires = 0;
    for (int i = 1; i <= 24000; ++i) {
        a.Advance(kAudioTickSeconds, &m);
        b.Advance(kAudioTickSeconds);
        assert(a.Angle() == b.Angle() && a.Omega() == b.Omega());
        const auto t = a.Telemetry();
        assert(t.pressureBar == b.Telemetry().pressureBar);
        // A double-precision first dose below float range can be inaudible
        // for one tick at the ignition-delay boundary, never an extra fire.
        assert(previousFires <= m.burns && m.burns <= t.fires);
        previousFires = t.fires;
        if (i == 20000) settled = m.burns;
    }
    assert(m.starter);
    if (fault) {
        assert(!m.burns && a.State() == RunState::Failed);
    } else {
        const int count = m.burns - settled;
        assert(m.seated && m.discharged && m.out && m.ticks == 24000);
        assert(std::abs(count - (id ? 40 : 20)) <= 1);
        std::printf("%dT: first release of heat at %.4fs; %d burns over 2 s at idle\n",
                    id ? 2 : 4, m.first * kAudioTickSeconds, count);
    }
}

// Simulate a render thread pushing batches ahead of a device with arbitrary
// callback lengths. The same simulation must yield identical PCM at all FPS.
static Samples ride(int id, int fps, int fault = 0) {
    ColdStart sim(id);
    sim.SetIdle(true, .5); // same fixed screw as the app; sources() tests lab cadence
    sim.SetFault(fault);
    sim.SetRpm(1200);
    EngineAudio audio;
    audio.Configure(rate);
    Samples pcm((fault ? 6 : 14) * rate);
    int rising = 0, falling = 0;
    const int block = rate / fps;
    const int lead = rate / 25;
    int position = 0;
    for (int i = 0; i < static_cast<int>(pcm.size()); i += block) {
        if (!fault) {
            if (i == 35 * rate / 10) sim.SetThrottle(.35);
            if (i == 39 * rate / 10) sim.SetThrottle(0);
            if (i == 55 * rate / 10) sim.SetThrottle(.85);
            if (i == 66 * rate / 10) sim.SetThrottle(0);
            if (i == 12 * rate) sim.SetRpm(0);
        }
        sim.Advance(1. / fps, &audio);
        if (!fault && i >= 55 * rate / 10) {
            const double rpm = sim.Telemetry().meanRpm;
            if (!rising && rpm > 2500) rising = i;
            if (!falling && i > 67 * rate / 10 && rpm < 2500) falling = i;
        }
        while (position < i + block - lead) {
            const int n = std::min(i + block - lead - position, 73 + (position % 217));
            audio.Render(pcm.data() + position, n);
            position += n;
        }
    }
    audio.Render(pcm.data() + position, static_cast<int>(pcm.size()) - position);
    assert(rms(pcm, 0, static_cast<int>(pcm.size())) > .005);
    assert(rms(pcm, 0, rate / 2) > .004);
    assert(rms(pcm, 2 * rate, 3 * rate) > .008);
    if (!fault) {
        assert(rising && falling > rising);
        const auto level = [&](int i) { return rms(pcm, i - rate / 10, i + rate / 10); };
        std::printf("%dT ~2500 rpm: opening %.3fs RMS %.4f, closing %.3fs RMS %.4f\n",
                    id ? 2 : 4, rising / double(rate), level(rising), falling / double(rate), level(falling));
        assert(level(rising) > level(falling));
    }
    assert(sim.Omega() == 0);
    assert(rms(pcm, static_cast<int>(pcm.size()) - rate / 5, static_cast<int>(pcm.size())) == 0);
    return pcm;
}

static void timing(int hz, float scale) {
    EngineAudio audio;
    AudioSource src{};
    src.pressure = 101325;
    const int stride = static_cast<int>(1.f / scale + .5f);
    const int ticks = 240 / stride;
    // A heat impulse in otherwise silent input must be heard at its own time,
    // including a non-integral sample count per tick and a slow-motion step.
    for (int i = 0; i < ticks; ++i) {
        src.heat = i == ticks / 2 ? 20 : 0;
        audio.Push(src, scale);
    }
    audio.Configure(hz); // opening late must not erase those ticks
    Samples pcm(hz / 4);
    for (int i = 0; i < hz / 4;) {
        const int frames = std::min(187, hz / 4 - i);
        audio.Render(pcm.data() + i, frames);
        i += frames;
    }
    auto onset = std::find_if(pcm.begin(), pcm.end(), [](float v) { return std::abs(v) > .0001f; });
    assert(std::abs((onset - pcm.begin()) / double(hz) - .06) < .01);
    assert(rms(pcm, hz / 6, hz / 4) == 0); // starvation: no looping
}

// Uneven display intervals deliver ticks between regular hardware requests.
// After priming, even the 20 ms spacing of 0.025x ticks should stay audible.
static void jitter() {
    EngineAudio audio;
    audio.Configure(rate);
    AudioSource src{};
    src.current = 48;
    src.omega = 25;
    src.pressure = 101325;
    constexpr int gaps[] = {8, 16, 10, 34, 18, 12, 22};
    int batch = 0, next = gaps[0];
    double carry = 0;
    Samples callback(192);
    for (int ms = 0; ms < 4000; ms += 4) {
        if (ms >= next) {
            const int dt = gaps[batch % 7];
            next += gaps[++batch % 7];
            const float scale = ms < 800 ? 1.f : ms < 1800 ? .1f : ms < 3200 ? .025f : .25f;
            carry += 2 * dt * scale;
            while (carry >= 1) {
                audio.Push(src, scale);
                carry -= 1;
            }
        }
        audio.Render(callback.data(), callback.size());
        if (ms > 100) assert(rms(callback, 0, callback.size()) > .002);
    }
}

static void discontinuities() {
    EngineAudio audio;
    audio.Configure(rate);
    Samples pcm(rate / 50);
    AudioSource src{};
    src.omega = 28;
    src.current = 50;
    src.pressure = 101325;
    const auto push = [&](int n) { for (int i = 0; i < n; ++i) audio.Push(src, 1); };
    push(40);
    audio.Render(pcm.data(), pcm.size());
    assert(!rms(pcm, 0, pcm.size())); // not primed
    push(160);
    audio.Render(pcm.data(), pcm.size());
    assert(rms(pcm, 0, pcm.size()) > .01);
    audio.Invalidate(); // mute/reset/engine switch with both queued and in-flight ticks
    src = {};
    src.engineId = 1;
    src.pressure = 101325;
    push(100);
    audio.Render(pcm.data(), pcm.size());
    assert(!rms(pcm, rate / 100, pcm.size()));
    push(1200); // lost audio device
    audio.Render(pcm.data(), pcm.size());
    src.current = 45;
    src.omega = 30;
    push(100);
    audio.Render(pcm.data(), pcm.size());
    assert(rms(pcm, 0, pcm.size()) > .01);
}

static void preview(const char* path, const Samples& reed, const Samples& ohv, const Samples& fault) {
    FILE* file = std::fopen(path, "wb");
    assert(file);
    const auto word = [file](uint32_t v, int bytes = 4) {
        for (int k = 0; k < bytes; ++k) std::fputc((v >> (k * 8)) & 255, file);
    };
    const uint32_t size = 2 * (reed.size() + ohv.size() + fault.size());
    std::fputs("RIFF", file); word(36 + size); std::fputs("WAVEfmt ", file);
    word(16); word(1, 2); word(1, 2); word(rate); word(2 * rate); word(2, 2); word(16, 2);
    std::fputs("data", file); word(size);
    for (auto segment : {&reed, &ohv, &fault})
        for (float v : *segment) word(static_cast<int16_t>(std::lround(v * 32767)), 2);
    assert(!std::ferror(file));
    std::fclose(file);
}

int main(int argc, char** argv) {
    for (int id : {0, 1}) for (int fault : {0, 1, 2, 3}) sources(id, fault);
    for (int hz : {44100, 48000}) for (float scale : {1.f, .25f, .1f, .025f}) timing(hz, scale);
    jitter();
    discontinuities();
    for (int hz : {44100, 48000, 192000}) chamber(hz);
    geometryScaling();
    const auto reed = ride(1, 60), ohv = ride(0, 60), fault = ride(1, 60, 2);
    for (int fps : {30, 120}) {
        assert(reed == ride(1, fps));
        assert(ohv == ride(0, fps));
    }
    if (argc > 1) preview(argv[1], reed, ohv, fault);
    std::puts("Engine audio checks passed");
}
