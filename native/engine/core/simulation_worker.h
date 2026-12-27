#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include "engine/core/engine_core.h"

namespace engine {

// Wall time enters only here. Integer units of 1/40 ns represent all four
// playback speeds exactly, including the remainder across a speed change.
class SimulationClock {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    void Sync(Time now, float scale) {
        if (scale_ && now > last_) {
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last_).count();
            // Beyond one second of solver debt slow playback, never skip a
            // crank event. Keep the warning visible through recovery.
            debt_ = std::min<int64_t>(2000 * tick, debt_ + std::min<int64_t>(ns, 40000000000LL) * scale_);
            if (debt_ >= 100 * tick) limitedUntil_ = now + std::chrono::seconds(2);
        }
        last_ = now;
        scale_ = std::lround(scale * 40);
    }
    int TakeBatch() {
        const int ticks = std::min<int64_t>(8, debt_ / tick);
        debt_ -= ticks * tick;
        return ticks;
    }
    bool Pending() const { return debt_ >= tick; }
    double BacklogMs() const { return double(debt_ / tick) * .5; }
    bool Limited() const { return last_ < limitedUntil_; }
private:
    static constexpr int64_t tick = 500000 * 40;
    static_assert(kAudioTickSeconds == .0005);
    Time last_{}, limitedUntil_{};
    int64_t debt_ = 0;
    int scale_ = 0;
};

// The host serializes commands, snapshots and batches on the same mutex.
// Start/Stop/Sync and readings require that lock. Join must run without it.
class SimulationWorker {
public:
    void Start(EngineCore& core, std::mutex& mutex) {
        running_ = true;
        Sync(core);
        thread_ = std::thread([this, &core, &mutex] { Run(core, mutex); });
    }
    void Stop() {
        running_ = false;
        Reset();
        wake_.notify_one();
    }
    void Join() { if (thread_.joinable()) thread_.join(); }
    void SetVisible(EngineCore& core, bool visible) {
        visible_ = visible;
        Sync(core);
    }
    void Sync(const EngineCore& core) {
        const bool active = running_ && visible_ && !core.Paused() && core.State() != RunState::Stopped &&
                            !(core.State() == RunState::Failed && core.Omega() == 0);
        if (!active) {
            Reset();
        } else {
            const auto now = Clock::now();
            if (!active_) window_ = now;
            clock_.Sync(now, core.TimeScale());
            active_ = true;
        }
        wake_.notify_one();
    }
    double PhysicsMs() const { return physicsMs_; }
    double Rate() const { return rate_; }
    double BacklogMs() const { return clock_.BacklogMs(); }
    bool Limited() const { return clock_.Limited(); }
private:
    using Clock = SimulationClock::Clock;
    void Reset() {
        clock_ = {};
        active_ = false;
        physicsMs_ = rate_ = simulated_ = 0;
    }
    void Run(EngineCore& core, std::mutex& mutex) {
        using namespace std::chrono;
        std::unique_lock lock(mutex);
        while (running_) {
            if (!active_) {
                wake_.wait(lock, [this] { return active_ || !running_; });
                continue;
            }
            const auto start = Clock::now();
            clock_.Sync(start, core.TimeScale());
            const int ticks = clock_.TakeBatch();
            if (ticks) {
                const double seconds = ticks * kAudioTickSeconds;
                core.AdvanceSimulation(seconds);
                physicsMs_ = duration<double, std::milli>(Clock::now() - start).count();
                simulated_ += seconds;
                if (core.State() == RunState::Stopped || (core.State() == RunState::Failed && core.Omega() == 0)) {
                    Reset();
                    continue;
                }
            }
            if (start - window_ >= 250ms) {
                rate_ = simulated_ / duration<double>(start - window_).count();
                window_ = start;
                simulated_ = 0;
            }
            // Release the command lock even under overload. Dormant engines
            // sleep indefinitely; on resume the clock begins at the command.
            if (clock_.Pending()) {
                lock.unlock();
                std::this_thread::yield();
                lock.lock();
            } else {
                wake_.wait_until(lock, start + 4ms);
            }
        }
    }
    std::thread thread_;
    std::condition_variable wake_;
    SimulationClock clock_;
    Clock::time_point window_{};
    bool running_ = false, active_ = false, visible_ = true;
    double physicsMs_ = 0, simulated_ = 0, rate_ = 0;
};
} // namespace engine
