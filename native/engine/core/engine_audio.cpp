#include "engine_audio.h"

#include <algorithm>
#include <cmath>

namespace engine {
namespace {
constexpr float tau = 6.28318530718f;
// Don't spend callback time on subnormal reverb tails during long coasts.
float quiet(float x) noexcept { return std::abs(x) < 1.e-20f ? 0.f : x; }
// Queue thresholds in playback ticks, not simulation ticks: even at 0.025x
// a missed display frame should not cause seconds of delayed combustion.
constexpr uint32_t prime = 80;       // 40 ms
constexpr uint32_t maxLag = 300;     // 150 ms
} // namespace

void EngineAudio::Push(const AudioSource& source, float scale) noexcept {
    const uint32_t w = write_.load(std::memory_order_relaxed);
    if (w - read_.load(std::memory_order_acquire) == kCapacity) {
        // Only the consumer can release slots. Request resync, never wait.
        if (!overflow_) Invalidate();
        overflow_ = true;
        return;
    }
    overflow_ = false;
    const auto duration = static_cast<uint32_t>(1.f / scale + .5f);
    queue_[w % kCapacity] = {source, generation_.load(std::memory_order_relaxed), clock_, duration};
    clock_ += duration;
    write_.store(w + 1, std::memory_order_release);
}

void EngineAudio::Invalidate() noexcept {
    generation_.fetch_add(1, std::memory_order_release);
}

void EngineAudio::Configure(int sampleRate) noexcept {
    rate_ = static_cast<float>(sampleRate);
    smooth_ = 1 - std::exp(-tau * 2800 / rate_);
    dcCut_ = 1 - std::exp(-tau * 120 / rate_);
    last_ = 0;
    Silence();
}

void EngineAudio::Silence() noexcept {
    playing_ = false;
    remaining_ = 0;
    tail_ = last_;
    fade_ = 1;
}

void EngineAudio::Render(float* mono, int frames) noexcept {
    // Snapshot the available interval; producer cannot recycle these slots
    // until the release at the end of this callback. Unsigned cursors wrap.
    uint32_t r = read_.load(std::memory_order_relaxed);
    const uint32_t end = write_.load(std::memory_order_acquire);
    const uint32_t generation = generation_.load(std::memory_order_acquire);
    if (generationSeen_ != generation) {
        Silence();
        generationSeen_ = generation;
    }
    while (r != end && queue_[r % kCapacity].generation != generation) ++r;
    if (r != end) {
        const auto& back = queue_[(end - 1) % kCapacity];
        const auto lag = [&] { return back.start + back.duration - queue_[r % kCapacity].start; };
        if (lag() > maxLag) {
            Silence();
            while (lag() > prime + queue_[r % kCapacity].duration) ++r;
        }
        if (!playing_ && lag() >= prime) Start(queue_[r % kCapacity].source);
    }

    for (int i = 0; i < frames; ++i) {
        if (playing_ && remaining_ <= 1e-8) {
            if (r == end) {
                // Never loop the last ignition when the producer falls behind.
                Silence();
            } else {
                const auto& tick = queue_[r++ % kCapacity];
                from_ = to_;
                to_ = tick.source;
                // A sharp increase in pressure-weighted discharge excites the
                // pipe once at the measured substep, even in slow motion.
                const auto jet = [](float flow) { return flow / (.012f + flow); };
                voice_.attack = std::max(0.f, jet(to_.peakJet) - jet(from_.peakJet));
                voice_.impact = to_.seating;
                const double length = kAudioTickSeconds * rate_ * tick.duration;
                increment_ = static_cast<float>(1 / length);
                fraction_ = static_cast<float>(-remaining_ / length);
                remaining_ += length; // carry partial samples, e.g. 44.1 kHz
            }
        }
        float value = 0;
        if (playing_) {
            value = Sample();
            fraction_ += increment_;
            remaining_ -= 1;
        }
        last_ = value + fade_ * (tail_ - value);
        fade_ = std::max(0.f, fade_ - 250.f / rate_);
        mono[i] = last_;
    }
    read_.store(r, std::memory_order_release);
}

// A damped rotating phasor. The impulse response is a decaying sine,
// not a continuously playing oscillator tied to the target RPM.
void EngineAudio::Mode::Tune(float rate, float hz, float decayMs) noexcept {
    const float radius = std::exp(-1000.f / (rate * decayMs));
    c = radius * std::cos(tau * hz / rate);
    s = radius * std::sin(tau * hz / rate);
}

float EngineAudio::Mode::Ring(float impulse) noexcept {
    const float next = c * x - s * y + impulse;
    y = quiet(s * x + c * y);
    x = quiet(next);
    return y;
}

// One round trip, with a tap at the open end. Inversion and high-frequency
// loss on each return give a decaying family of odd modes, not a sample loop.
void EngineAudio::Duct::Tune(float rate, float metres, float soundSpeed,
                             float feedback, float cutoff) noexcept {
    const int transit = static_cast<int>(rate * metres / soundSpeed + .5f);
    length = 2 * std::clamp(transit, 1, static_cast<int>(line.size() / 2));
    reflection = feedback;
    loss = 1 - std::exp(-tau * cutoff / rate);
}

float EngineAudio::Duct::Radiate(float input) noexcept {
    int tap = cursor + length / 2;
    if (tap >= length) tap -= length;
    const float wave = line[tap];
    filtered = quiet(filtered + loss * (line[cursor] - filtered));
    line[cursor] = input - reflection * filtered;
    if (++cursor == length) cursor = 0;
    return wave;
}

void EngineAudio::Start(const AudioSource& initial) noexcept {
    playing_ = true;
    fade_ = 1;
    tail_ = last_;
    to_ = initial;
    voice_ = {};
    voice_.pressure = initial.pressure;
    const bool reed = initial.engineId == 1;
    const auto bounded = [](float v, float lo, float hi) {
        return std::isfinite(v) && v > 0 ? std::clamp(v, lo, hi) : 1.f;
    };
    // A configured two-stroke scales the pipe lengths, duct diameters and
    // crankcase/reed tract; stock geometry passes exactly 1.
    const float pipeLength = reed ? bounded(initial.acousticLength, .6f, 1.6f) : 1.f;
    const float pipeDiameter = reed ? bounded(initial.acousticDiameter, .6f, 1.6f) : 1.f;
    const float caseScale = reed ? bounded(initial.acousticCase, .8f, 1.25f) : 1.f;
    voice_.pipeDiameter = pipeDiameter;
    voice_.intake.Tune(rate_, reed ? .19f * caseScale : .32f, 343, .35f, 2600);
    if (reed) {
        ChamberGeometry pipe;
        const auto positive = [](float v, float lo, float hi) {
            return std::isfinite(v) && v > 0 ? std::clamp(v, lo, hi) : 0.f;
        };
        const float header = positive(initial.pipeHeader, .02f, 3.f);
        const float diffuser = positive(initial.pipeDiffuser, .02f, 3.f);
        const float belly = positive(initial.pipeBelly, .02f, 3.f);
        const float baffle = positive(initial.pipeBaffle, .02f, 3.f);
        const float stinger = positive(initial.pipeStinger, .02f, 3.f);
        const float inlet = positive(initial.pipeInletDiameter, .005f, .5f);
        const float bellyD = positive(initial.pipeBellyDiameter, .005f, .5f);
        const float outlet = positive(initial.pipeOutletDiameter, .005f, .5f);
        if (header > 0 && diffuser > 0 && belly > 0 && baffle > 0 && stinger > 0 &&
            inlet > 0 && bellyD > 0 && outlet > 0) {
            pipe.header = header;
            pipe.diffuser = diffuser;
            pipe.belly = belly;
            pipe.baffle = baffle;
            pipe.stinger = stinger;
            pipe.inletDiameter = inlet;
            pipe.bellyDiameter = bellyD;
            pipe.outletDiameter = outlet;
            voice_.pipeDiameter = std::clamp(bellyD / .105f, .6f, 1.6f);
        } else {
            pipe.header *= pipeLength;
            pipe.diffuser *= pipeLength;
            pipe.belly *= pipeLength;
            pipe.baffle *= pipeLength;
            pipe.stinger *= pipeLength;
            pipe.inletDiameter *= pipeDiameter;
            pipe.bellyDiameter *= pipeDiameter;
            pipe.outletDiameter *= pipeDiameter;
        }
        chamber_.Tune(rate_, pipe);
    }
    else voice_.exhaust.Tune(rate_, .86f, 475, .26f, 3300);
    radiation_ = 1 - std::exp(-tau * (reed ? 450 : 350) / rate_);

    // Short structural responses only. The pipe supplies its own echoes;
    // neither a resonant bass note nor a separate rasp is layered over it.
    voice_.seat.Tune(rate_, reed ? 2950 : 2120, reed ? .56f : .92f);
    voice_.edge.Tune(rate_, reed ? 1350 : 940, reed ? .19f : .28f);
    voice_.body.Tune(rate_, reed ? 325 : 230, reed ? 1.15f : 1.65f);
    voice_.head.Tune(rate_, reed ? 1490 : 990, reed ? .55f : .65f);
    voice_.air.Tune(rate_, reed ? 780 : 420, 1.2f);
}

float EngineAudio::Sample() noexcept {
    auto& v = voice_;
    const auto mix = [this](float a, float b) { return a + fraction_ * (b - a); };
    const float speed = std::abs(mix(from_.omega, to_.omega)); // mechanical noise follows travel, not direction
    const float amps = mix(from_.current, to_.current);
    const float p = mix(from_.pressure, to_.pressure);
    const float intake = mix(from_.intake, to_.intake);
    const float transfer = mix(from_.transfer, to_.transfer);
    const float exhaust = mix(from_.exhaust, to_.exhaust);
    const float heat = mix(from_.heat, to_.heat); // J per solver tick; zero on misfire
    v.seed ^= v.seed << 13;
    v.seed ^= v.seed >> 17;
    v.seed ^= v.seed << 5;
    const float white = static_cast<float>(v.seed >> 8) / 8388608.f - 1.f;
    v.noise += smooth_ * (white - v.noise);
    const float noise = v.noise;
    const float sampleWeight = 48000.f / rate_;

    // Outward flow alone excites the exhaust. Reversion and intake make a
    // softer induction sound. A pressure change drives the casing even while
    // motoring, but only actual released energy drives the combustion pulse.
    const float flow = std::max(0.f, -exhaust);
    const float out = flow / (.014f + .18f * flow);
    const float blowdown = mix(from_.blowdown, to_.blowdown);
    const bool reed = to_.engineId == 1;
    const float discharge = blowdown / (.009f + blowdown);
    const float admitted = mix(from_.induction, to_.induction);
    const float suction = admitted / (.006f + .25f * admitted);
    const float draw = suction - v.suction;
    v.suction = suction;
    float attack = 0, impact = 0;
    if (fraction_ + increment_ >= to_.jetTime) { attack = v.attack; v.attack = 0; }
    if (fraction_ + increment_ >= to_.seatTime) { impact = v.impact; v.impact = 0; }
    const float pressureRise = (p - v.pressure) * 1.e-6f;
    const float load = heat / (heat + 18.f);
    const float fire = load - v.load;
    v.load = load;
    v.pressure = p;
    const float air = suction + std::abs(intake) * 32 + std::abs(transfer) * 20 + std::max(0.f, exhaust) * 12;
    const float rotation = std::min(1.f, speed * .006f);
    const float hiss = noise * sampleWeight;
    const float body = v.body.Ring(.28f * pressureRise + 1.5f * fire);
    const float metal = v.head.Ring((.0025f * rotation + .14f * load) * hiss + .65f * fire);
    const float seat = v.seat.Ring(.21f * impact);
    const float breath = v.air.Ring(.24f * draw + .022f * air * hiss);
    const float inlet = v.intake.Radiate(breath + .08f * suction + .035f * air * noise);
    const float rush = noise * (.009f * air + .021f * out + .08f * load);

    // Preserve the measured jet front above the 2 kHz solver tick rate. The
    // rounded pressure pulse and its turbulence travel down the same pipe.
    const float edge = v.edge.Ring(attack);
    const float pulse = .34f * out + 1.55f * discharge + 2.6f * edge
                        + (.12f * out + .62f * discharge) * noise;
    float tailpipe;
    if (reed) {
        const auto waves = chamber_.Step(pulse);
        // A little header-wall pickup exposes the returning rarefaction
        // before the main pulse emerges from the silenced stinger. Waves are
        // normalized by sqrt(area), so wider ducts radiate proportionally.
        tailpipe = v.pipeDiameter * (4.1f * waves.outlet + .69f * waves.returning);
    } else {
        v.silencer = quiet(v.silencer + smooth_ * (v.exhaust.Radiate(pulse) - v.silencer));
        tailpipe = v.silencer;
    }

    // The 20:1 starter gear follows actual shaft deceleration under compression.
    // Smooth its load for clutch release. No electric whine at idle or coast.
    v.motor += .006f * sampleWeight * (std::min(1.f, amps / 48.f) - v.motor);
    float starter = 0;
    if (v.motor > .0001f) {
        v.motorPhase += speed * 20.f / rate_;
        if (v.motorPhase >= tau) v.motorPhase -= tau;
        starter = v.motor * (.13f * std::sin(2 * v.motorPhase) + .085f * std::sin(5 * v.motorPhase)
                            + .036f * std::sin(11 * v.motorPhase) + .12f * noise);
    } else v.motor = 0;

    // A small open end radiates slow changes in volume flow inefficiently.
    // Roll off the lowest duct mode without losing the casing's low thump.
    v.exhaustLow = quiet(v.exhaustLow + radiation_ * (tailpipe - v.exhaustLow));
    const float radiated = tailpipe - .95f * v.exhaustLow;
    const float mechanical = radiated + .88f * inlet + seat + .46f * body + metal + rush;
    const float raw = (reed ? 1.55f : 1.8f) * mechanical + starter;
    v.dc = quiet(v.dc + dcCut_ * (raw - v.dc));
    const float ac = raw - v.dc;
    return .85f * ac / std::sqrt(1.f + ac * ac);
}

} // namespace engine
