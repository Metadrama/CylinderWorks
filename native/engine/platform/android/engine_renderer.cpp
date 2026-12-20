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
constexpr float kMajorStep = 1.0f;
constexpr float kMinorStep = 0.1f;
constexpr float kPlaneExtent = 200.0f;

void CopyGlString(const GLubyte* source, std::array<char, 128>& destination) {
    if (!source) {
        destination[0] = '\0';
        return;
    }
    std::snprintf(destination.data(), destination.size(), "%s", reinterpret_cast<const char*>(source));
}

const char* kVertexShaderSrc = R"(#version 300 es
layout(location = 0) in vec3 aPosition;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform float uExtent;
out vec3 vWorldPos;
out vec3 vLocalPos;
void main() {
    vec4 world = uModel * vec4(aPosition.x * uExtent, aPosition.y, aPosition.z * uExtent, 1.0);
    vWorldPos = world.xyz;
    vLocalPos = aPosition;
    gl_Position = uViewProj * world;
}
)";

const char* kFragmentShaderSrc = R"(#version 300 es
precision mediump float;
in vec3 vWorldPos;
in vec3 vLocalPos;
uniform vec3 uCameraPos;
uniform float uMajorStep;
uniform float uMinorStep;
out vec4 fragColor;

float gridLine(float coord, float stepSize) {
    float coordScaled = coord / stepSize;
    float derivative = fwidth(coordScaled);
    float line = abs(fract(coordScaled - 0.5) - 0.5) / max(derivative, 0.01);
    return 1.0 - clamp(line, 0.0, 1.0);
}

void main() {
    float minor = max(gridLine(vWorldPos.x, uMinorStep), gridLine(vWorldPos.z, uMinorStep));
    float major = max(gridLine(vWorldPos.x, uMajorStep), gridLine(vWorldPos.z, uMajorStep));

    vec3 baseColor = vec3(0.08, 0.10, 0.14);
    vec3 minorColor = vec3(0.25, 0.30, 0.45);
    vec3 majorColor = vec3(0.60, 0.70, 0.95);

    vec3 color = mix(baseColor, minorColor, minor * 0.8);
    color = mix(color, majorColor, major);

    float fade = clamp(1.2 - length(vLocalPos.xz), 0.0, 1.0);
    color *= (fade * 0.8 + 0.2);

    fragColor = vec4(color, 1.0);
}
)";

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
    camera_.SetViewport(width_, height_);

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
    camera_.SetViewport(width_, height_);
}

void EngineRenderer::Orbit(float deltaYaw, float deltaPitch) {
    std::scoped_lock lock(mutex_);
    camera_.Orbit(deltaYaw, deltaPitch);
}

void EngineRenderer::Pan(float deltaX, float deltaY) {
    std::scoped_lock lock(mutex_);
    camera_.Pan(deltaX, deltaY);
}

void EngineRenderer::Zoom(float scaleDelta) {
    std::scoped_lock lock(mutex_);
    camera_.Zoom(scaleDelta);
}

void EngineRenderer::ResetCamera() {
    std::scoped_lock lock(mutex_);
    camera_.Reset();
    camera_.SetViewport(width_, height_);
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

    shader_.Destroy();
    gridPlane_.Destroy();

    if (!shader_.Compile(kVertexShaderSrc, kFragmentShaderSrc)) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Failed to compile shader program");
        return;
    }

    uViewProj_ = glGetUniformLocation(shader_.Id(), "uViewProj");
    uModel_ = glGetUniformLocation(shader_.Id(), "uModel");
    uCameraPos_ = glGetUniformLocation(shader_.Id(), "uCameraPos");
    uExtent_ = glGetUniformLocation(shader_.Id(), "uExtent");
    uMajorStep_ = glGetUniformLocation(shader_.Id(), "uMajorStep");
    uMinorStep_ = glGetUniformLocation(shader_.Id(), "uMinorStep");

    gridPlane_.Initialize();

    CopyGlString(glGetString(GL_RENDERER), gpuRenderer_);
    CopyGlString(glGetString(GL_VENDOR), gpuVendor_);
    CopyGlString(glGetString(GL_VERSION), gpuVersion_);

    egl_.DetachCurrent();
    eglReleaseThread();
}

void EngineRenderer::DestroyGlResourcesLocked() {
    if (!egl_.IsValid()) {
        shader_.Destroy();
        gridPlane_.Destroy();
        return;
    }

    if (!egl_.MakeCurrent()) {
        shader_.Destroy();
        gridPlane_.Destroy();
        return;
    }

    shader_.Destroy();
    gridPlane_.Destroy();

    egl_.DetachCurrent();
    eglReleaseThread();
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

    glViewport(0, 0, width_, height_);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.08f, 0.10f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(shader_.Id());

    const Mat4 model = Mat4::Identity();
    const Mat4 view = camera_.ViewMatrix();
    const Mat4 proj = camera_.ProjectionMatrix();
    const Mat4 viewProj = Multiply(proj, view);

    glUniformMatrix4fv(uViewProj_, 1, GL_FALSE, viewProj.Ptr());
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.Ptr());

    const Vec3 eye = camera_.EyePosition();
    glUniform3f(uCameraPos_, eye.x, eye.y, eye.z);

    glUniform1f(uExtent_, kPlaneExtent);
    glUniform1f(uMajorStep_, kMajorStep);
    glUniform1f(uMinorStep_, kMinorStep);

    gridPlane_.Draw();

    engineCore_.Update(deltaSeconds);
    engineCore_.Render(viewProj, eye);

    egl_.SwapBuffers();
}

bool EngineRenderer::LoadCrankshaft(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = engineCore_.LoadCrankshaft(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadPiston(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = engineCore_.LoadPiston(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

bool EngineRenderer::LoadConnectingRod(const void* data, size_t size) {
    std::scoped_lock lock(mutex_);
    if (!egl_.IsValid() || !egl_.MakeCurrent()) {
        return false;
    }
    bool result = engineCore_.LoadConnectingRod(data, size);
    egl_.DetachCurrent();
    eglReleaseThread();
    return result;
}

void EngineRenderer::SetRpm(float rpm) {
    std::scoped_lock lock(mutex_);
    engineCore_.SetRpm(rpm);
}

void EngineRenderer::SetPaused(bool paused) {
    std::scoped_lock lock(mutex_);
    engineCore_.SetPaused(paused);
}

void EngineRenderer::SetPartVisible(int part, bool visible) {
    std::scoped_lock lock(mutex_);
    engineCore_.SetPartVisible(part, visible);
}

void EngineRenderer::SetAngleDegrees(float degrees) {
    std::scoped_lock lock(mutex_);
    engineCore_.SetAngleDegrees(degrees);
}

void EngineRenderer::FillControls(float* rpm, bool* paused, int* visibleMask, float* angleDeg) const {
    std::scoped_lock lock(mutex_);
    if (rpm) *rpm = engineCore_.Rpm();
    if (paused) *paused = engineCore_.Paused();
    if (visibleMask) {
        int mask = 0;
        for (int i = 0; i < 3; ++i) {
            if (engineCore_.PartVisible(i)) mask |= (1 << i);
        }
        *visibleMask = mask;
    }
    if (angleDeg) *angleDeg = engineCore_.AngleDegrees();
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
    std::snprintf(outSnapshot->gpuRenderer, sizeof(outSnapshot->gpuRenderer), "%s", gpuRenderer_.data());
    std::snprintf(outSnapshot->gpuVendor, sizeof(outSnapshot->gpuVendor), "%s", gpuVendor_.data());
    std::snprintf(outSnapshot->gpuVersion, sizeof(outSnapshot->gpuVersion), "%s", gpuVersion_.data());
}

}  // namespace engine
