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

bool EngineRenderer::LoadStaticAssembly(const void* data, size_t size, int engineId) {
    std::scoped_lock lock(mutex_);
    if (running_ || !egl_.IsValid() || !egl_.MakeCurrent()) return false;
    const bool loaded = scene_.Core().LoadStaticAssembly(data, size, engineId);
    if (loaded) scene_.FrameModel();
    egl_.DetachCurrent();
    eglReleaseThread();
    return loaded;
}

bool EngineRenderer::SetEngine(int engineId) {
    // CPU-side selection only; no GL calls from live control callbacks.
    std::scoped_lock lock(mutex_);
    const int previous = scene_.Core().EngineId();
    if (!scene_.SetEngine(engineId)) return false;
    if (previous != engineId) {
        physics_.Sync(scene_.Core());
        SilenceAudioLocked();
    }
    return true;
}

void EngineRenderer::Resize(int width, int height) {
    std::scoped_lock lock(mutex_);
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    physics_.SetVisible(scene_.Core(), width_ > 0 && height_ > 0);
    if (width_ > 0 && height_ > 0) {
        scene_.SetViewSize(width_, height_);
    } else {
        scene_.Core().CancelThrottle();
        SilenceAudioLocked();
    }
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

void EngineRenderer::SetThermal(int status, float headroom) {
    std::scoped_lock lock(mutex_);
    deviceThermal_ = status >= 0 && status <= 6 ? status : -1;
    thermalHeadroom_ = std::isfinite(headroom) && headroom >= 0 ? headroom : -1;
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
    physics_.SetVisible(scene_.Core(), width_ > 0 && height_ > 0);
    physics_.Start(scene_.Core(), mutex_);
    renderThread_ = std::thread(&EngineRenderer::RenderLoop, this);
    audioThread_ = std::thread(&EngineRenderer::AudioLoop, this);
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
        physics_.Stop();
        scene_.Core().CancelThrottle();
        SilenceAudioLocked();
        if (looper_) ALooper_wake(looper_);
        fallbackWake_.notify_one();
    }
    physics_.Join();
    audioThread_.join();
    renderThread_.join();
}

void EngineRenderer::RenderLoop() {
    using namespace std::chrono;
    std::unique_lock lock(mutex_);
    if (!running_ || !egl_.MakeCurrent()) {
        running_ = false;
        physics_.Stop();
        scene_.Core().CancelThrottle();
        SilenceAudioLocked();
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

        if (RenderFrame(frameTimeNanos, lock)) {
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

bool EngineRenderer::RenderFrame(int64_t frameTimeNanos, std::unique_lock<std::mutex>& lock) {
    if (width_ <= 0 || height_ <= 0) {
        lastFrameTime_ = 0;
        return false;
    }
    // Vsync gaps must not invalidate the independent audio producer.
    if (frameTimeNanos <= lastFrameTime_) return false;
    const float deltaSeconds = lastFrameTime_ == 0 ? 0.0f :
        static_cast<float>(frameTimeNanos - lastFrameTime_) * 1.0e-9f;
    lastFrameTime_ = frameTimeNanos;
    frameTimeMs_ = deltaSeconds * 1000.0f;
    fps_ = deltaSeconds > 0.0f ? 1.0f / deltaSeconds : 0.0f;

    scene_.PrepareFrame(deltaSeconds, deviceThermal_, thermalHeadroom_, physics_.Limited());
    const auto frame = scene_.Capture();
    const int width = width_, height = height_;
    // The GL worker owns all targets until joined. Neither GPU stalls nor
    // procedural mesh uploads may hold off the solver or input cancellation.
    lock.unlock();
    if (!EnsureTargetLocked(frame.width, frame.height)) {
        lock.lock();
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo_);
    scene_.Render(frame);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, targetFbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, targetWidth_, targetHeight_, 0, 0, width, height,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    lock.lock();
    presentedWidth_ = frame.width;
    presentedHeight_ = frame.height;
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
    if (rpm > 0 && audioFocused_ && !AudioActiveLocked()) audio_.Invalidate();
    core.SetRpm(rpm);
    physics_.Sync(core);
}

void EngineRenderer::SetIdle(bool mechanical, double screw) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetIdle(mechanical, screw);
}

void EngineRenderer::SetAssembled(bool assembled) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetAssembled(assembled);
}

void EngineRenderer::SetThrottle(float demand, int epoch) {
    std::scoped_lock lock(mutex_);
    if (epoch < 0) scene_.Core().CancelThrottle();
    else if (running_ && width_ > 0 && height_ > 0) scene_.Core().SetThrottle(demand, epoch);
}

void EngineRenderer::SetTimeScale(float scale) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetTimeScale(scale);
    physics_.Sync(scene_.Core());
}

void EngineRenderer::SetFault(int fault) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetFault(fault);
}

void EngineRenderer::ResetCold() {
    std::scoped_lock lock(mutex_);
    SilenceAudioLocked();
    scene_.Core().ResetCold();
    physics_.Sync(scene_.Core());
}

void EngineRenderer::SetConfig(double bore, double stroke, double rod, double compression,
                               double exhaustTiming, double transferTiming, double reedLift,
                               int cylinders, double maxMeanPistonSpeed, double pipeLength) {
    std::scoped_lock lock(mutex_);
    auto& core = scene_.Core();
    const EngineConfig requested{bore, stroke, rod, compression,
                                 exhaustTiming, transferTiming, reedLift, cylinders,
                                 maxMeanPistonSpeed, pipeLength};
    const bool changed = requested.Clamped() != core.Config();
    core.SetConfig(requested);
    physics_.Sync(core);
    // Only a rebuilt live 2T loses its running state; the 4T keeps running
    // while a new two-stroke configuration is staged for later selection.
    if (changed && core.EngineId() == 1) {
        SilenceAudioLocked();
        scene_.RefreshFraming();
    }
}

void EngineRenderer::SetFocusCylinder(int slot) {
    std::scoped_lock lock(mutex_);
    scene_.SetFocusCylinder(slot);
}

void EngineRenderer::SetCylinderAngleDegrees(int slot, float degrees) {
    std::scoped_lock lock(mutex_);
    auto& core = scene_.Core();
    if (!core.Paused() || core.EngineId() != 1) return;
    const int before = core.FocusCylinder();
    core.SetCylinderAngleDegrees(slot, degrees);
    if (core.FocusCylinder() != before) scene_.SetFocusCylinder(core.FocusCylinder());
}

void EngineRenderer::SetTune(const EngineTune& tune) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetTune(tune);
    physics_.Sync(scene_.Core());
    if (scene_.Core().EngineId() == 1) SilenceAudioLocked();
}

void EngineRenderer::SetBrake(double nm) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetBrake(nm);
}

void EngineRenderer::SetPull(bool active, double nm) {
    std::scoped_lock lock(mutex_);
    // Like throttle input, a queued start must not survive surface loss.
    if (active && (!running_ || width_ <= 0 || height_ <= 0)) return;
    if (active && audioFocused_ && !AudioActiveLocked()) audio_.Invalidate();
    scene_.Core().SetPull(active, nm);
    physics_.Sync(scene_.Core());
}

void EngineRenderer::Rebuild() {
    std::scoped_lock lock(mutex_);
    SilenceAudioLocked();
    scene_.Core().Rebuild();
    physics_.Sync(scene_.Core());
}

void EngineRenderer::SetHealth(double wear, double fouling, int knocks, double knockDamage,
                               double overRevDamage, double heatDamage) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetHealth(wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
}

void EngineRenderer::SetCylinderHealth(int slot, double wear, double fouling, int knocks,
                                       double knockDamage, double overRevDamage,
                                       double heatDamage) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetCylinderHealth(slot, wear, fouling, knocks, knockDamage,
                                    overRevDamage, heatDamage);
}

void EngineRenderer::SetPaused(bool paused) {
    std::scoped_lock lock(mutex_);
    if (paused && !scene_.Core().Paused()) SilenceAudioLocked();
    scene_.Core().SetPaused(paused);
    physics_.Sync(scene_.Core());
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

void EngineRenderer::SetViewportInsets(float left, float top, float right, float bottom) {
    std::scoped_lock lock(mutex_);
    scene_.SetViewportInsets(left, top, right, bottom);
}

void EngineRenderer::SetClipZ(float z) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetClipZ(z);
}

void EngineRenderer::HandCrank(float deltaDegrees) {
    std::scoped_lock lock(mutex_);
    scene_.Core().HandCrank(deltaDegrees);
}

int EngineRenderer::PickPart(float nx, float ny) {
    std::scoped_lock lock(mutex_);
    const int raw = scene_.PickPart(nx, ny);
    // Decode the inline-cylinder encoding ((cylinder+1)*100 + part) the same
    // way the UI does, and set the selection so the outline is immediate.
    // raw=-1 clears the selection.
    int part = raw, cylinder = scene_.Core().FocusCylinder();
    if (raw >= 100) {
        part = raw % 100;
        cylinder = raw / 100 - 1;
    }
    scene_.SetSelection(part, cylinder, 0u);
    return raw;
}

void EngineRenderer::SetSelection(int part, int cylinder, unsigned group) {
    std::scoped_lock lock(mutex_);
    scene_.SetSelection(part, cylinder, group);
}

void EngineRenderer::BenchFocus(int target, bool animate) {
    std::scoped_lock lock(mutex_);
    scene_.BenchFocus(target, animate);
}

std::string EngineRenderer::BenchCommand(const std::string& json) {
    std::scoped_lock lock(mutex_);
    auto& core = scene_.Core();
    const bool playing = AudioActiveLocked();
    auto reply = core.BenchCommand(json);
    physics_.Sync(core);
    if (playing && !AudioActiveLocked()) SilenceAudioLocked();
    return reply;
}

std::string EngineRenderer::WorkshopState() const {
    std::scoped_lock lock(mutex_);
    return scene_.Core().WorkshopState();
}

bool EngineRenderer::RestoreWorkshopState(const std::string& json) {
    std::scoped_lock lock(mutex_);
    if (running_ || !scene_.Core().RestoreWorkshopState(json)) return false;
    scene_.RefreshFraming();
    return true;
}

void EngineRenderer::SetAssemblyJson(const std::string& json) {
    std::scoped_lock lock(mutex_);
    scene_.Core().SetAssemblyJson(json);
    physics_.Sync(scene_.Core());
}

std::string EngineRenderer::GetAssemblyJson() const {
    std::scoped_lock lock(mutex_);
    return scene_.Core().GetAssemblyJson();
}

void EngineRenderer::ServicePart(int action) {
    std::scoped_lock lock(mutex_);
    if (action == 0) SilenceAudioLocked();
    scene_.Core().ServicePart(action);
    physics_.Sync(scene_.Core());
}

std::string EngineRenderer::RunShopDiagnosticsJson() const {
    std::scoped_lock lock(mutex_);
    return scene_.Core().RunShopDiagnosticsJson();
}

EngineRenderer::ControlsSnapshot EngineRenderer::Controls() const {
    std::scoped_lock lock(mutex_);
    const auto& core = scene_.Core();
    ControlsSnapshot snapshot{};
    snapshot.deviceThermal = deviceThermal_;
    snapshot.thermalHeadroom = thermalHeadroom_;
    snapshot.renderScale = scene_.RenderScale();
    snapshot.physicsMs = physics_.PhysicsMs();
    snapshot.simBacklogMs = physics_.BacklogMs();
    snapshot.simRate = physics_.Rate();
    snapshot.simLimited = physics_.Limited();
    snapshot.throttleEpoch = core.ThrottleEpoch();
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
    snapshot.assembled = core.Assembled();
    snapshot.audioEnabled = audioEnabled_;
    snapshot.audioAvailable = audioAvailable_;
    snapshot.resolutionScaleLocked = scene_.ResolutionScaleLocked();
    snapshot.engineId = core.EngineId();
    snapshot.engineAvailable = core.AvailableMask();
    snapshot.cycleDeg = core.CycleDegrees();
    snapshot.cylinders = core.CylinderCount();
    snapshot.focusCylinder = core.FocusCylinder();
    snapshot.focusedAngleDeg = core.EngineId() == 1
        ? core.CylinderAngleDegrees(snapshot.focusCylinder) : snapshot.angleDeg;
    snapshot.totalDisplacementCc = core.TotalDisplacementCc();
    snapshot.brakeLimit = core.BrakeLimit();
    if (core.EngineId() == 1) {
        for (int i = 0; i < snapshot.cylinders; ++i) {
            snapshot.cylinderDisplay[i] = core.DisplayAt(i);
            snapshot.cylinderHealth[i] = core.HealthAt(i);
        }
    }
    snapshot.telemetry = core.Telemetry();
    snapshot.config = core.Config();
    snapshot.tune = core.Tune();
    snapshot.pull = core.Pull();
    snapshot.caseTrace = core.CaseTrace();
    const auto anchors = scene_.ProjectPartAnchors();
    snapshot.partAnchors = anchors.coords;
    snapshot.partAnchorMask = anchors.mask;
    snapshot.selectedPart = anchors.selectedPart;
    snapshot.selectedCylinder = anchors.selectedCylinder;
    snapshot.selectionGroupMask = anchors.groupMask;
    for (int i = 0; i < 4; ++i) snapshot.dimEndpoints[i] = anchors.dim[i];
    snapshot.dimValueMm = anchors.dimValueMm;
    snapshot.dimValid = anchors.dimValid;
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
    outSnapshot->renderWidth = presentedWidth_;
    outSnapshot->renderHeight = presentedHeight_;
    outSnapshot->renderScale = scene_.RenderScale();
    std::snprintf(outSnapshot->gpuRenderer, sizeof(outSnapshot->gpuRenderer), "%s", gpuRenderer_.data());
    std::snprintf(outSnapshot->gpuVendor, sizeof(outSnapshot->gpuVendor), "%s", gpuVendor_.data());
    std::snprintf(outSnapshot->gpuVersion, sizeof(outSnapshot->gpuVersion), "%s", gpuVersion_.data());
}

}  // namespace engine
