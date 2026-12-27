#pragma once

#include "audio_source.h"
#include "expansion_chamber.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace engine {

// Single producer (simulation, including serialized controls) and single
// consumer (device callback). No Android, graphics or UI dependencies.
class EngineAudio final : public AudioSink {
public:
    void Push(const AudioSource& source, float timeScale) noexcept override;
    void Invalidate() noexcept;

    // Configure while the device callback is stopped. The producer can already
    // be collecting the first starter ticks while the device opens.
    void Configure(int sampleRate) noexcept;
    void Render(float* mono, int frames) noexcept;

private:
    struct Tick {
        AudioSource source{};
        uint32_t generation = 0;
        uint32_t start = 0; // playback time in 0.5 ms units, modulo 2^32
        uint32_t duration = 1;
    };
    static constexpr uint32_t kCapacity = 512;
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    std::array<Tick, kCapacity> queue_{};
    std::atomic<uint32_t> write_{0}, read_{0}, generation_{0};
    uint32_t clock_ = 0;
    bool overflow_ = false;

    // Everything below is owned exclusively by the consumer.
    struct Mode {
        float c = 0, s = 0, x = 0, y = 0;
        void Tune(float rate, float hz, float decayMs) noexcept;
        float Ring(float impulse) noexcept;
    };
    struct Duct {
        std::array<float, 1024> line{};
        int cursor = 0, length = 2;
        float loss = 0, reflection = 0, filtered = 0;
        void Tune(float rate, float metres, float soundSpeed, float feedback, float cutoff) noexcept;
        float Radiate(float input) noexcept;
    };
    ExpansionChamber chamber_;
    struct Voice {
        Duct exhaust, intake;
        Mode body, head, air, seat, edge;
        float suction = 0, attack = 0, impact = 0, exhaustLow = 0;
        float motorPhase = 0, pressure = 0, load = 0, silencer = 0;
        float dc = 0, noise = 0, motor = 0, pipeDiameter = 1;
        uint32_t seed = 0xb54cda56;
    } voice_;
    uint32_t generationSeen_ = 0;
    bool playing_ = false;
    float rate_ = 48000, smooth_ = 0, dcCut_ = 0, radiation_ = 0;
    double remaining_ = 0;
    float fraction_ = 0, increment_ = 0;
    AudioSource from_{}, to_{};
    float last_ = 0, tail_ = 0, fade_ = 0;
    void Silence() noexcept;
    void Start(const AudioSource& initial) noexcept;
    float Sample() noexcept;
};

} // namespace engine
