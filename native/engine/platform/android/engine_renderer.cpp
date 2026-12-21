#include "engine/platform/android/engine_renderer.h"

#include <android/choreographer.h>
#include <android/log.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <EGL/egl.h>
#include <GLES3/gl3.h>

namespace engine {

namespace {
constexpr const char* kTag = "EngineRenderer";

void CopyGlString(const GLubyte* source, std::array<char, 128>& destination) {
    if (!source) {
        destination[0] = '\0';
        return;
    }
    std::snprintf(destination.data(), destination.size(), "%s", reinterpret_cast<const char*>(source));
}

}  // namespace

EngineRenderer::EngineRenderer() = default;

EngineRenderer::~EngineRenderer() {
    Stop();
    ClearSurface();
}

bool EngineRenderer::SetSurface(ANativeWindow* window) {
    std::scoped_lock lock(mutex_);
    if (window == window_) {
        return true;
    }

    ClearSurfaceLocked();

    if (!window) {
        return false;
    }

    window_ = window;
    ANativeWindow_acquire(window_);

    if (!egl_.Initialize(window_)) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Failed to initialize EGL context");
        ClearSurfaceLocked();
        return false;
    }

    width_ = egl_.Width();
    height_ = egl_.Height();
    scene_.SetViewSize(width_, height_);

    InitializeGlResourcesLocked();
    return true;
}

void EngineRenderer::ClearSurface() {
    std::scoped_lock lock(mutex_);
    ClearSurfaceLocked();
}

void EngineRenderer::Resize(int width, int height) {
    std::scoped_lock lock(mutex_);
    width_ = width;
    height_ = height;
    scene_.SetViewSize(width_, height_);
}

void EngineRenderer::Orbit(float deltaYaw, float deltaPitch) {
    std::scoped_lock lock(mutex_);
    scene_.Orbit(deltaYaw, deltaPitch);
}

void EngineRenderer::Pan(float deltaX, float deltaY) {
    std::scoped_lock lock(mutex_);
    scene_.Pan(deltaX, deltaY);
}

void EngineRenderer::Zoom(float scaleDelta) {
    std::scoped_lock lock(mutex_);
    scene_.Zoom(scaleDelta);
}

void EngineRenderer::ResetCamera() {
    std::scoped_lock lock(mutex_);
    scene_.ResetCamera();
}

void EngineRenderer::SetPreferredFrameRate(int fps) {
    preferredFps_.store(fps);
}

void EngineRenderer::Start() {
    if (isRunning_) {
        return;
    }
    isRunning_ = true;
    lastFrameTime_.store(0);
    fps_.store(0.0f, std::memory_order_relaxed);
    frameTimeMs_.store(0.0f, std::memory_order_relaxed);
    frameCounter_.store(0, std::memory_order_relaxed);
    ScheduleNextFrame();
}

void EngineRenderer::Stop() {
    if (!isRunning_) {
        return;
    }
    isRunning_ = false;
    StopFallbackLoopLocked();
}

void EngineRenderer::InitializeGlResourcesLocked() {
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        __android_log_print(ANDROID_LOG_WARN, kTag, "Cannot initialize GL resources without current context");
        return;
    }

    scene_.Initialize();
    DestroyTargetLocked();
    EnsureTargetLocked(scene_.RenderWidth(), scene_.RenderHeight());

    CopyGlString(glGetString(GL_RENDERER), gpuRenderer_);
    CopyGlString(glGetString(GL_VENDOR), gpuVendor_);
    CopyGlString(glGetString(GL_VERSION), gpuVersion_);

    egl_.DetachCurrent();
    eglReleaseThread();
}

void EngineRenderer::DestroyGlResourcesLocked() {
    if (!egl_.IsValid()) {
        DestroyTargetLocked();
        scene_.Destroy();
        return;
    }

    if (!egl_.MakeCurrent()) {
        DestroyTargetLocked();
        scene_.Destroy();
        return;
    }

    DestroyTargetLocked();
    scene_.Destroy();

    egl_.DetachCurrent();
    eglReleaseThread();
}

void EngineRenderer::DestroyTargetLocked() {
    if (targetFbo_ != 0) {
        glDeleteFramebuffers(1, &targetFbo_);
        targetFbo_ = 0;
    }
    if (targetTexture_ != 0) {
        glDeleteTextures(1, &targetTexture_);
        targetTexture_ = 0;
    }
    if (targetDepth_ != 0) {
        glDeleteRenderbuffers(1, &targetDepth_);
        targetDepth_ = 0;
    }
    targetWidth_ = 0;
    targetHeight_ = 0;
}

bool EngineRenderer::EnsureTargetLocked(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (targetFbo_ != 0 && targetWidth_ == width && targetHeight_ == height) {
        return true;
    }
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    DestroyTargetLocked();

    glGenFramebuffers(1, &targetFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo_);

    glGenTextures(1, &targetTexture_);
    glBindTexture(GL_TEXTURE_2D, targetTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, targetTexture_, 0);

    glGenRenderbuffers(1, &targetDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, targetDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, targetDepth_);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Offscreen framebuffer incomplete (0x%x)", status);
        DestroyTargetLocked();
        return false;
    }

    targetWidth_ = width;
    targetHeight_ = height;
    return true;
}

void EngineRenderer::ClearSurfaceLocked() {
    DestroyGlResourcesLocked();

    if (window_) {
        ANativeWindow_release(window_);
        window_ = nullptr;
    }
    width_ = 0;
    height_ = 0;
    egl_.Destroy();
}

void EngineRenderer::RenderFrame(int64_t frameTimeNanos) {
    if (!isRunning_ || !egl_.IsValid()) {
        return;
    }

    std::scoped_lock lock(mutex_);

    eglBindAPI(EGL_OPENGL_ES_API);
    if (!egl_.MakeCurrent()) {
        return;
    }

    float deltaSeconds = 0.0f;
    const int64_t previousTime = lastFrameTime_.exchange(frameTimeNanos, std::memory_order_relaxed);
    if (previousTime > 0) {
        const float deltaMs = static_cast<float>(frameTimeNanos - previousTime) / 1'000'000.0f;
        frameTimeMs_.store(deltaMs, std::memory_order_relaxed);
        deltaSeconds = deltaMs / 1000.0f;
        if (deltaMs > 0.0f) {
            fps_.store(1000.0f / deltaMs, std::memory_order_relaxed);
        }
    }
    frameCounter_.fetch_add(1, std::memory_order_relaxed);

    // The scene may shrink or grow its render target on this frame, so ask for
    // the size it wants and (re)create the FBO before binding it.
    if (scene_.ViewWidth() != width_ || scene_.ViewHeight() != height_) {
        scene_.SetViewSize(width_, height_);
    }
    EnsureTargetLocked(scene_.RenderWidth(), scene_.RenderHeight());

    if (targetFbo_ != 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, targetFbo_);
        scene_.Render(deltaSeconds);

        // Scale the adaptive-resolution target up to the window surface.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, targetFbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        if (width_ > 0 && height_ > 0) {
            glBlitFramebuffer(0, 0, targetWidth_, targetHeight_, 0, 0, width_, height_,
                              GL_COLOR_BUFFER_BIT, GL_LINEAR);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    } else {
        // No offscreen target (should not happen): draw straight to the window.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        scene_.Render(deltaSeconds);
    }

    egl_.SwapBuffers();
}

bool EngineRenderer::LoadCrankshaft(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadCrankshaft(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadPiston(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadPiston(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadConnectingRod(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadConnectingRod(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadStaticAssembly(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadStaticAssembly(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadWristPin(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadWristPin(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadDrivingGear(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadDrivingGear(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadCamTrain(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = scene_.Core().LoadCamTrain(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

void EngineRenderer::SetRpm(float rpm) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetRpm(rpm);
}

void EngineRenderer::SetPaused(bool paused) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPaused(paused);
}

void EngineRenderer::SetPartVisible(int part, bool visible) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPartVisible(part, visible);
}

void EngineRenderer::SetAngleDegrees(float degrees) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetAngleDegrees(degrees);
}

void EngineRenderer::MoveAssembly(float dx, float dy) {
    std::scoped_lock lock(mutex_);
    scene_.MoveAssemblyByScreenDelta(dx, dy);
}

void EngineRenderer::ResetAssembly() {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPlaneOffset(0.0f, 0.0f);
}

void EngineRenderer::SetPlaneOffset(float x, float z) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPlaneOffset(x, z);
}

void EngineRenderer::FillAssembly(float* offsetX, float* offsetZ) const {
    std::scoped_lock lock(mutex_);
    if (offsetX) *offsetX = scene_.Core().PlaneOffsetX();
    if (offsetZ) *offsetZ = scene_.Core().PlaneOffsetZ();
}

void EngineRenderer::FillControls(float* rpm, bool* paused, int* visibleMask, float* angleDeg,
                                  float* actualRpm, int* state) const {
    std::scoped_lock lock(mutex_);
    if (rpm) *rpm = scene_.Core().Rpm();
    if (paused) *paused = scene_.Core().Paused();
    if (actualRpm) *actualRpm = scene_.Core().ActualRpm();
    if (state) *state = static_cast<int>(scene_.Core().State());
    if (visibleMask) {
        int mask = 0;
        for (int i = 0; i < 3; ++i) {
            if (scene_.Core().PartVisible(i)) mask |= (1 << i);
        }
        *visibleMask = mask;
    }
    if (angleDeg) *angleDeg = scene_.Core().AngleDegrees();
}

void EngineRenderer::SetResolutionScaleLocked(bool locked) {
    std::scoped_lock lock(mutex_);
    scene_.SetResolutionScaleLocked(locked);
}

void EngineRenderer::SetResolutionScale(float scale) {
    std::scoped_lock lock(mutex_);
    scene_.SetResolutionScale(scale);
}

void EngineRenderer::FrameCallback(int64_t frameTimeNanos, void* data) {
    auto* renderer = reinterpret_cast<EngineRenderer*>(data);
    if (!renderer) {
        return;
    }
    renderer->RenderFrame(frameTimeNanos);
    renderer->ScheduleNextFrame();
}

void EngineRenderer::ScheduleNextFrame() {
    if (!isRunning_) {
        return;
    }

#if __ANDROID_API__ >= 24
    AChoreographer* choreographer = AChoreographer_getInstance();
    if (choreographer) {
        AChoreographer_postFrameCallback64(choreographer, FrameCallback, this);
        return;
    }
#endif

    StartFallbackLoopLocked();
}

void EngineRenderer::StartFallbackLoopLocked() {
    bool expected = false;
    if (fallbackThreadRunning_.compare_exchange_strong(expected, true)) {
        fallbackThread_ = std::thread([this]() { FallbackLoop(); });
    }
}

void EngineRenderer::StopFallbackLoopLocked() {
    bool expected = true;
    if (fallbackThreadRunning_.compare_exchange_strong(expected, false)) {
        if (fallbackThread_.joinable()) {
            fallbackThread_.join();
        }
    }
}

void EngineRenderer::FallbackLoop() {
    using namespace std::chrono;
    auto interval = nanoseconds(1'000'000'000 / std::max(1, preferredFps_.load()));
    auto nextTick = steady_clock::now() + interval;

    while (fallbackThreadRunning_.load(std::memory_order_relaxed)) {
        if (!isRunning_) {
            std::this_thread::sleep_for(milliseconds(4));
            nextTick = steady_clock::now() + interval;
            continue;
        }

        const auto now = steady_clock::now();
        const auto nanos = duration_cast<nanoseconds>(now.time_since_epoch()).count();
        FrameCallback(static_cast<int64_t>(nanos), this);

        interval = nanoseconds(1'000'000'000 / std::max(1, preferredFps_.load()));
        nextTick += interval;
        const auto sleepDuration = nextTick - steady_clock::now();
        if (sleepDuration > nanoseconds(0)) {
            std::this_thread::sleep_for(sleepDuration);
        } else {
            nextTick = steady_clock::now();
        }
    }
}

void EngineRenderer::FillDiagnostics(DiagnosticsSnapshot* outSnapshot) const {
    if (!outSnapshot) {
        return;
    }

    outSnapshot->fps = fps_.load(std::memory_order_relaxed);
    outSnapshot->frameTimeMs = frameTimeMs_.load(std::memory_order_relaxed);
    outSnapshot->frameCount = frameCounter_.load(std::memory_order_relaxed);
    outSnapshot->eglReady = egl_.IsValid();

    std::scoped_lock lock(mutex_);
    outSnapshot->surfaceWidth = width_;
    outSnapshot->surfaceHeight = height_;
    outSnapshot->renderWidth = scene_.RenderWidth();
    outSnapshot->renderHeight = scene_.RenderHeight();
    outSnapshot->renderScale = scene_.RenderScale();
    std::snprintf(outSnapshot->gpuRenderer, sizeof(outSnapshot->gpuRenderer), "%s", gpuRenderer_.data());
    std::snprintf(outSnapshot->gpuVendor, sizeof(outSnapshot->gpuVendor), "%s", gpuVendor_.data());
    std::snprintf(outSnapshot->gpuVersion, sizeof(outSnapshot->gpuVersion), "%s", gpuVersion_.data());
}

}  // namespace engine
