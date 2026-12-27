#include "engine/platform/android/engine_renderer.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <atomic>
#include <chrono>

namespace engine {
namespace {

static_assert(std::atomic<bool>::is_always_lock_free);

// Only AudioLoop owns stream handles. Neither callback needs the renderer,
// its mutex, a JVM attachment, or any access to the visual scene.
AAudioStream* OpenOutput(EngineAudio& audio, std::atomic<bool>& failed) {
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return nullptr;
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_SONIFICATION);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 1);
    AAudioStreamBuilder_setDataCallback(builder,
        [](AAudioStream*, void* data, void* output, int32_t frames) noexcept
                -> aaudio_data_callback_result_t {
            static_cast<EngineAudio*>(data)->Render(static_cast<float*>(output), frames);
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }, &audio);
    AAudioStreamBuilder_setErrorCallback(builder,
        [](AAudioStream*, void* data, aaudio_result_t) noexcept {
            static_cast<std::atomic<bool>*>(data)->store(true, std::memory_order_relaxed);
        }, &failed);

    AAudioStream* stream = nullptr;
    const auto result = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK) return nullptr;
    const int rate = AAudioStream_getSampleRate(stream);
    if (rate <= 0 || AAudioStream_getChannelCount(stream) != 1 ||
        AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_FLOAT) {
        AAudioStream_close(stream);
        return nullptr;
    }
    audio.Configure(rate);
    return stream;
}

}  // namespace

bool EngineRenderer::AudioActiveLocked() const {
    const auto& core = scene_.Core();
    return running_ && width_ > 0 && height_ > 0 && audioEnabled_ && !core.Paused() &&
           core.State() != RunState::Stopped &&
           (core.State() != RunState::Failed || core.Omega() > 0);
}

bool EngineRenderer::WantsAudio() const {
    std::scoped_lock lock(mutex_);
    // A failed output relinquishes focus, but a later play request can retry.
    return AudioActiveLocked() && (!audioFocused_ || audioAvailable_);
}

void EngineRenderer::SilenceAudioLocked() {
    scene_.Core().SetAudioSink(nullptr);
    audio_.Invalidate();
    audioFocused_ = false;
    ++audioEpoch_;
    audioWake_.notify_one();
}

void EngineRenderer::SetAudioEnabled(bool enabled) {
    std::scoped_lock lock(mutex_);
    if (audioEnabled_ == enabled) return;
    audioEnabled_ = enabled;
    if (!enabled) SilenceAudioLocked();
}

void EngineRenderer::SetAudioFocused(bool focused) {
    std::scoped_lock lock(mutex_);
    if (focused == audioFocused_) return;
    if (!focused) {
        SilenceAudioLocked();
    } else if (AudioActiveLocked()) {
        audioFocused_ = true;
        audioAvailable_ = true;
        audioWake_.notify_one();
    }
}

void EngineRenderer::AudioLoop() {
    using namespace std::chrono;
    std::unique_lock lock(mutex_);
    while (running_) {
        audioWake_.wait(lock, [this] { return !running_ || (audioFocused_ && audioAvailable_); });
        if (!running_) break;
        const auto epoch = audioEpoch_;
        const auto cancelled = [&] { return !running_ || epoch != audioEpoch_; };
        int failures = 0;
        while (!cancelled()) {
            // Preserve the first cranking ticks during open. Configure only touches
            // consumer state, and the previous stream has already been closed.
            scene_.Core().SetAudioSink(&audio_);
            std::atomic<bool> failed{false};
            lock.unlock();
            auto* stream = OpenOutput(audio_, failed);
            lock.lock();
            if (stream && !cancelled()) {
                lock.unlock();
                const bool started = AAudioStream_requestStart(stream) == AAUDIO_OK;
                const auto start = steady_clock::now();
                lock.lock();
                // Poll only the lock-free error flag here. The callback never
                // signals a condition variable or attempts a route change.
                while (started && !cancelled() && !failed.load(std::memory_order_relaxed)) {
                    audioWake_.wait_for(lock, 50ms, cancelled);
                }
                if (steady_clock::now() - start > 2s) failures = 0;
            }
            if (!cancelled()) {
                scene_.Core().SetAudioSink(nullptr);
                audio_.Invalidate();
            }
            if (stream) {
                lock.unlock();
                AAudioStream_requestStop(stream);
                // Stop is asynchronous. Close finishes callback teardown before
                // the flag expires, a new Configure, or the renderer's destruction.
                AAudioStream_close(stream);
                lock.lock();
            }
            if (cancelled()) break;
            if (++failures == 3) {
                audioAvailable_ = false;
                __android_log_print(ANDROID_LOG_WARN, "EngineRenderer", "AAudio output unavailable");
                break;
            }
            // Output routes can take time to settle after a disconnection.
            audioWake_.wait_for(lock, 200ms * failures, cancelled);
        }
    }
}

}  // namespace engine
