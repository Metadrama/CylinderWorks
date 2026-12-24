#include "engine/platform/android/engine_renderer.h"

#include <android/choreographer.h>
#include <android/log.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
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
    ClearSurface();
}

bool EngineRenderer::SetSurface(ANativeWindow* window) {
    std::scoped_lock lifecycle(lifecycleMutex_);
    if (window && window == window_) return true;

    StopWorker();
    std::scoped_lock lock(mutex_);
    ClearSurfaceLocked();
    if (!window) return false;

    window_ = window;
    ANativeWindow_acquire(window_);
    if (!egl_.Initialize(window_)) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Failed to initialize EGL context");
        ClearSurfaceLocked();
        return false;
    }

    // Initialize leaves EGL current. The first prepared frame allocates the FBO.
    width_ = egl_.Width();
    height_ = egl_.Height();
    scene_.SetViewSize(width_, height_);
    scene_.Initialize();
    CopyGlString(glGetString(GL_RENDERER), gpuRenderer_);
    CopyGlString(glGetString(GL_VENDOR), gpuVendor_);
    CopyGlString(glGetString(GL_VERSION), gpuVersion_);
    egl_.DetachCurrent();
    eglReleaseThread();
    return true;
}

void EngineRenderer::ClearSurface() {
    std::scoped_lock lifecycle(lifecycleMutex_);
    StopWorker();
    std::scoped_lock lock(mutex_);
    ClearSurfaceLocked();
}

void EngineRenderer::ClearSurfaceLocked() {
    if (egl_.IsValid() && egl_.MakeCurrent()) {
        DestroyTargetLocked();
        scene_.Destroy();
        egl_.DetachCurrent();
        eglReleaseThread();
    } else {
        // Never reuse object names belonging to a lost context.
        targetFbo_ = targetTexture_ = targetDepth_ = 0;
        targetWidth_ = targetHeight_ = 0;
    }
    egl_.Destroy();
    if (window_) {
        ANativeWindow_release(window_);
        window_ = nullptr;
    }
    width_ = height_ = 0;
}

bool EngineRenderer::LoadStaticAssembly(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (running_ || !egl_.IsValid() || !egl_.MakeCurrent()) return false;
    const bool loaded = scene_.Core().LoadStaticAssembly(data, size);
    if (loaded) scene_.FrameModel();
    egl_.DetachCurrent();
    eglReleaseThread();
    return loaded;
}

void EngineRenderer::Resize(int width, int height) {
    std::scoped_lock lock(mutex_);
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    if (width_ > 0 && height_ > 0) scene_.SetViewSize(width_, height_);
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

void EngineRenderer::SetCameraPreset(int preset) {
    std::scoped_lock lock(mutex_);
    scene_.SetCameraPreset(preset);
}

void EngineRenderer::SetPreferredFrameRate(int fps) {
    std::scoped_lock lock(mutex_);
    preferredFps_ = std::max(1, fps);
}

void EngineRenderer::Start() {
    std::scoped_lock lifecycle(lifecycleMutex_);
    std::scoped_lock lock(mutex_);
    if (renderThread_.joinable() || !egl_.IsValid()) return;
    running_ = true;
    lastFrameTime_ = 0;
    fps_ = frameTimeMs_ = 0.0f;
    frameCounter_ = 0;
    renderThread_ = std::thread(&EngineRenderer::RenderLoop, this);
}

void EngineRenderer::Stop() {
    std::scoped_lock lifecycle(lifecycleMutex_);
    StopWorker();
}

void EngineRenderer::StopWorker() {
    if (!renderThread_.joinable()) return;
    {
        std::scoped_lock lock(mutex_);
        running_ = false;
        if (looper_) ALooper_wake(looper_);
        fallbackWake_.notify_one();
    }
    renderThread_.join();
}

void EngineRenderer::RenderLoop() {
    using namespace std::chrono;
    std::unique_lock lock(mutex_);
    if (!running_ || !egl_.MakeCurrent()) {
        running_ = false;
        return;
    }

    // Only this thread dispatches these callbacks. No renderer pointer is left
    // queued on the UI looper after a surface is stopped or disposed.
    looper_ = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    auto* choreographer = looper_ ? AChoreographer_getInstance() : nullptr;
    int64_t frameTimeNanos = 0;
    while (running_) {
        const auto start = steady_clock::now();
        if (choreographer) {
            frameTimeNanos = 0;
            AChoreographer_postFrameCallback64(choreographer, [](int64_t nanos, void* data) {
                *static_cast<int64_t*>(data) = nanos;
            }, &frameTimeNanos);
            while (running_ && frameTimeNanos == 0) {
                lock.unlock();
                const int result = ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
                lock.lock();
                if (result == ALOOPER_POLL_ERROR) {
                    choreographer = nullptr;
                    lastFrameTime_ = 0;
                    break;
                }
            }
            if (!running_ || !choreographer) continue;
        } else {
            frameTimeNanos = duration_cast<nanoseconds>(start.time_since_epoch()).count();
        }

        if (RenderFrameLocked(frameTimeNanos)) {
            // The window lives until StopWorker joins. Don't block channel calls
            // on the driver's presentation wait.
            lock.unlock();
            egl_.SwapBuffers();
            lock.lock();
        }
        if (!choreographer) {
            const auto interval = nanoseconds(1'000'000'000 / preferredFps_);
            fallbackWake_.wait_until(lock, start + interval, [this] { return !running_; });
        }
    }
    looper_ = nullptr;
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
    if (width <= 0 || height <= 0) return false;
    if (targetFbo_ != 0 && targetWidth_ == width && targetHeight_ == height) return true;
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

bool EngineRenderer::RenderFrameLocked(int64_t frameTimeNanos) {
    if (width_ <= 0 || height_ <= 0) {
        lastFrameTime_ = 0;
        return false;
    }
    if (frameTimeNanos <= lastFrameTime_) return false;
    // Subtract in nanoseconds before converting. Only EngineCore applies the
    // simulation time scale; the governor and diagnostics use wall time.
    const float deltaSeconds = lastFrameTime_ == 0 ? 0.0f :
        static_cast<float>(frameTimeNanos - lastFrameTime_) * 1.0e-9f;
    lastFrameTime_ = frameTimeNanos;
    frameTimeMs_ = deltaSeconds * 1000.0f;
    fps_ = deltaSeconds > 0.0f ? 1.0f / deltaSeconds : 0.0f;

    scene_.PrepareFrame(deltaSeconds);
    if (!EnsureTargetLocked(scene_.RenderWidth(), scene_.RenderHeight())) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo_);
    scene_.Render(deltaSeconds);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, targetFbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, targetWidth_, targetHeight_, 0, 0, width_, height_,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ++frameCounter_;
    return true;
}

void EngineRenderer::SetRpm(float rpm, bool activeOnly) {
    std::scoped_lock lock(mutex_);
    auto& core = scene_.Core();
    // A slider release racing a failed start must not crank the engine again.
    const auto state = core.State();
    if (activeOnly && state != RunState::Cranking && state != RunState::Running &&
        state != RunState::Catching) return;
    core.SetRpm(rpm);
}

void EngineRenderer::SetTimeScale(float scale) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetTimeScale(scale);
}

void EngineRenderer::SetFault(int fault) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetFault(fault);
}

void EngineRenderer::ResetCold() {
    std::scoped_lock lock(mutex_);
    scene_.Core().ResetCold();
}

void EngineRenderer::SetPaused(bool paused) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPaused(paused);
}

void EngineRenderer::SetPartVisible(int part, bool visible) {
    if (part < 0 || part >= EngineCore::kPartCount) return;
    std::scoped_lock lock(mutex_);
    scene_.Core().SetPartVisible(part, visible);
}

void EngineRenderer::SetAngleDegrees(float degrees) {
    std::scoped_lock lock(mutex_);
    auto& core = scene_.Core();
    if (core.Paused()) core.SetAngleDegrees(degrees);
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

EngineRenderer::ControlsSnapshot EngineRenderer::Controls() const {
    std::scoped_lock lock(mutex_);
    const auto& core = scene_.Core();
    ControlsSnapshot snapshot{};
    snapshot.rpm = core.Rpm();
    snapshot.actualRpm = core.ActualRpm();
    snapshot.angleDeg = core.AngleDegrees();
    snapshot.offsetX = core.PlaneOffsetX();
    snapshot.offsetZ = core.PlaneOffsetZ();
    snapshot.timeScale = core.TimeScale();
    snapshot.cameraPreset = scene_.CameraPreset();
    snapshot.quality = scene_.Quality();
    snapshot.state = static_cast<int>(core.State());
    for (int i = 0; i < EngineCore::kPartCount; ++i) {
        if (core.PartVisible(i)) snapshot.visibleMask |= (1 << i);
    }
    snapshot.paused = core.Paused();
    snapshot.resolutionScaleLocked = scene_.ResolutionScaleLocked();
    snapshot.telemetry = core.Telemetry();
    return snapshot;
}

void EngineRenderer::SetResolutionScaleLocked(bool locked) {
    std::scoped_lock lock(mutex_);
    scene_.SetResolutionScaleLocked(locked);
}

void EngineRenderer::SetResolutionScale(float scale) {
    std::scoped_lock lock(mutex_);
    scene_.SetResolutionScale(scale);
}

void EngineRenderer::FillDiagnostics(DiagnosticsSnapshot* outSnapshot) const {
    if (!outSnapshot) return;
    std::scoped_lock lock(mutex_);
    outSnapshot->fps = fps_;
    outSnapshot->frameTimeMs = frameTimeMs_;
    outSnapshot->frameCount = frameCounter_;
    outSnapshot->eglReady = egl_.IsValid();
    outSnapshot->surfaceWidth = width_;
    outSnapshot->surfaceHeight = height_;
    outSnapshot->renderWidth = targetWidth_;
    outSnapshot->renderHeight = targetHeight_;
    outSnapshot->renderScale = scene_.RenderScale();
    std::snprintf(outSnapshot->gpuRenderer, sizeof(outSnapshot->gpuRenderer), "%s", gpuRenderer_.data());
    std::snprintf(outSnapshot->gpuVendor, sizeof(outSnapshot->gpuVendor), "%s", gpuVendor_.data());
    std::snprintf(outSnapshot->gpuVersion, sizeof(outSnapshot->gpuVersion), "%s", gpuVersion_.data());
}

}  // namespace engine
