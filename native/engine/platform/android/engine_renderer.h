#pragma once

#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <android/looper.h>
#include <android/native_window.h>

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
    void SetCameraPreset(int preset);

    void SetPreferredFrameRate(int fps);
    void Start();
    void Stop();
    void FillDiagnostics(DiagnosticsSnapshot* outSnapshot) const;

    bool LoadStaticAssembly(const void* data, size_t size);

    // Interactive controls forwarded to EngineCore.
    void SetRpm(float rpm, bool activeOnly = false);
    void SetTimeScale(float scale);
    void SetFault(int fault);
    void ResetCold();
    void SetPaused(bool paused);
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    void MoveAssembly(float dx, float dy);  // drag on the ground plane
    void ResetAssembly();
    void SetPlaneOffset(float x, float z);

    struct ControlsSnapshot {
        float rpm, actualRpm, angleDeg, offsetX, offsetZ;
        double timeScale;
        int state, visibleMask, cameraPreset, quality;
        bool paused, resolutionScaleLocked;
        StartTelemetry telemetry;
    };
    ControlsSnapshot Controls() const;

    void SetResolutionScaleLocked(bool locked);
    void SetResolutionScale(float scale);

private:
    void ClearSurfaceLocked();
    void DestroyTargetLocked();
    bool EnsureTargetLocked(int width, int height);
    bool RenderFrameLocked(int64_t frameTimeNanos);
    void RenderLoop();
    void StopWorker();

    // Surface transitions and start/stop serialize here. The worker only takes
    // mutex_, so it can detach EGL and exit while the lifecycle owner joins it.
    std::mutex lifecycleMutex_;
    std::thread renderThread_;
    mutable std::mutex mutex_;
    std::condition_variable fallbackWake_;
    ALooper* looper_{nullptr};
    bool running_{false};
    int preferredFps_{60};
    ANativeWindow* window_{nullptr};
    EglContext egl_{};
    SceneRenderer scene_{};

    // Adaptive resolution target, blitted onto the window after rendering.
    GLuint targetFbo_{0};
    GLuint targetTexture_{0};
    GLuint targetDepth_{0};
    int targetWidth_{0};
    int targetHeight_{0};
    int width_{0};
    int height_{0};

    int64_t lastFrameTime_{0};
    float fps_{0.0f};
    float frameTimeMs_{0.0f};
    int32_t frameCounter_{0};
    std::array<char, 128> gpuRenderer_{};
    std::array<char, 128> gpuVendor_{};
    std::array<char, 128> gpuVersion_{};
};

}  // namespace engine
