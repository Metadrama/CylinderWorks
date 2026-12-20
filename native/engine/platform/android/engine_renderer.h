#pragma once

#include <atomic>
#include <array>
#include <mutex>
#include <thread>

#include <android/native_window.h>
#include <android/native_window_jni.h>

#include "engine/core/camera.h"
#include "engine/platform/android/egl_context.h"
#include "engine/core/grid_plane.h"
#include "engine/core/diagnostics.h"
#include "engine/core/engine_core.h"
#include "engine/core/math_types.h"
#include "engine/core/shader_program.h"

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

    // Interactive controls forwarded to EngineCore.
    void SetRpm(float rpm);
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    void FillControls(float* rpm, bool* paused, int* visibleMask, float* angleDeg) const;

private:
    void InitializeGlResourcesLocked();
    void DestroyGlResourcesLocked();
    void ClearSurfaceLocked();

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
    OrbitCamera camera_{};
    ShaderProgram shader_{};
    GridPlane gridPlane_{};
    EngineCore engineCore_{};

    GLint uViewProj_{-1};
    GLint uModel_{-1};
    GLint uCameraPos_{-1};
    GLint uExtent_{-1};
    GLint uMajorStep_{-1};
    GLint uMinorStep_{-1};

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
