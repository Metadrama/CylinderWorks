#pragma once

#include <atomic>
#include <array>
#include <mutex>
#include <thread>

#include <android/native_window.h>
#include <android/native_window_jni.h>

#include "engine/core/diagnostics.h"
#include "engine/core/engine_core.h"
#include "engine/core/scene_renderer.h"
#include "engine/platform/android/egl_context.h"

namespace engine {

class EngineRenderer {
public:
    EngineRenderer();
    ~EngineRenderer();

    bool SetSurface(ANativeWindow* window);
    void ClearSurface();

    void Resize(int width, int height);

    void Orbit(float deltaYaw, float deltaPitch);
    void Pan(float deltaX, float deltaY);
    void Zoom(float scaleDelta);
    void ResetCamera();

    void SetPreferredFrameRate(int fps);

    void Start();
    void Stop();

    void FillDiagnostics(DiagnosticsSnapshot* outSnapshot) const;

    bool LoadCrankshaft(const void* data, size_t size);
    bool LoadPiston(const void* data, size_t size);
    bool LoadConnectingRod(const void* data, size_t size);
    bool LoadStaticAssembly(const void* data, size_t size);
    bool LoadWristPin(const void* data, size_t size);
    bool LoadDrivingGear(const void* data, size_t size);
    bool LoadCamTrain(const void* data, size_t size);

    // Interactive controls forwarded to EngineCore.
    void SetRpm(float rpm);
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    void MoveAssembly(float dx, float dy);  // drag on the ground plane
    void ResetAssembly();
    void SetPlaneOffset(float x, float z);
    void FillControls(float* rpm, bool* paused, int* visibleMask, float* angleDeg,
                      float* actualRpm, int* state) const;
    void FillAssembly(float* offsetX, float* offsetZ) const;

    // Adaptive resolution: locked pins the scale; unlocked follows the pixel
    // budget and the frame-time governor.
    void SetResolutionScaleLocked(bool locked);
    void SetResolutionScale(float scale);

private:
    void InitializeGlResourcesLocked();
    void DestroyGlResourcesLocked();
    void ClearSurfaceLocked();
    void DestroyTargetLocked();
    bool EnsureTargetLocked(int width, int height);

    void RenderFrame(int64_t frameTimeNanos);
    static void FrameCallback(int64_t frameTimeNanos, void* data);

    void ScheduleNextFrame();
    void StartFallbackLoopLocked();
    void StopFallbackLoopLocked();
    void FallbackLoop();

    bool isRunning_{false};

    mutable std::mutex mutex_;
    ANativeWindow* window_{nullptr};

    EglContext egl_{};
    SceneRenderer scene_{};

    // Offscreen target the scene rasterises into at the adaptive resolution,
    // then blitted (scaled) onto the window surface.
    GLuint targetFbo_{0};
    GLuint targetTexture_{0};
    GLuint targetDepth_{0};
    int targetWidth_{0};
    int targetHeight_{0};

    int width_{0};
    int height_{0};

    std::atomic<int> preferredFps_{60};

    // Timing
    std::atomic<int64_t> lastFrameTime_{0};
    std::atomic<float> fps_{0.0f};
    std::atomic<float> frameTimeMs_{0.0f};
    std::atomic<int32_t> frameCounter_{0};

    std::array<char, 128> gpuRenderer_{};
    std::array<char, 128> gpuVendor_{};
    std::array<char, 128> gpuVersion_{};

    std::thread fallbackThread_;
    std::atomic_bool fallbackThreadRunning_{false};
};

}  // namespace engine
