#pragma once

#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <android/looper.h>
#include <android/native_window.h>

#include "engine/core/diagnostics.h"
#include "engine/core/engine_audio.h"
#include "engine/core/engine_core.h"
#include "engine/core/scene_renderer.h"
#include "engine/core/simulation_worker.h"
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

    bool LoadStaticAssembly(const void* data, size_t size, int engineId = 0);
    bool SetEngine(int engineId);

    // Interactive controls forwarded to EngineCore.
    void SetRpm(float rpm, bool activeOnly = false);
    void SetThrottle(float demand, int epoch);
    void SetIdle(bool mechanical, double screw);
    void SetAssembled(bool assembled);
    void SetTimeScale(float scale);
    void SetFault(int fault);
    void ResetCold();
    // Two-stroke configuration and health. Configuration resets the live 2T
    // simulation while preserving wear/damage; Rebuild renews rings and bore.
    void SetConfig(double bore, double stroke, double rod, double compression,
                   double exhaustTiming, double transferTiming, double reedLift,
                   int cylinders = 1, double maxMeanPistonSpeed = 21.0,
                   double pipeLength = 0.0);
    void SetFocusCylinder(int slot);
    // Paused geometry preview of one cylinder; does not change physics.
    void SetCylinderAngleDegrees(int slot, float degrees);
    void SetTune(const EngineTune& tune);
    void SetBrake(double nm);
    void SetPull(bool active, double nm);
    void Rebuild();
    void SetHealth(double wear, double fouling, int knocks, double knockDamage,
                   double overRevDamage, double heatDamage);
    void SetCylinderHealth(int slot, double wear, double fouling, int knocks,
                           double knockDamage, double overRevDamage, double heatDamage);
    void SetPaused(bool paused);
    void SetAudioEnabled(bool enabled);
    bool WantsAudio() const;
    void SetAudioFocused(bool focused);
    void SetPartVisible(int part, bool visible);
    void SetAngleDegrees(float degrees);
    void MoveAssembly(float dx, float dy);  // drag on the ground plane
    void ResetAssembly();
    void SetPlaneOffset(float x, float z);
    void SetViewportInsets(float left, float top, float right, float bottom);
    void SetClipZ(float z);
    void HandCrank(float deltaDegrees);
    // Picks a part and immediately echoes the selection into the renderer so
    // the outline appears without waiting for Flutter to re-send setSelection.
    int PickPart(float nx, float ny);
    // part=-1 clears; group is a bitmask of related part ids.
    void SetSelection(int part, int cylinder, unsigned group);
    void BenchFocus(int target, bool animate);
    std::string BenchCommand(const std::string& json);
    std::string WorkshopState() const;
    bool RestoreWorkshopState(const std::string& json);
    void SetAssemblyJson(const std::string& json);
    std::string GetAssemblyJson() const;
    void ServicePart(int action);
    std::string RunShopDiagnosticsJson() const;

    void SetThermal(int status, float headroom);
    struct ControlsSnapshot {
        int deviceThermal;
        double thermalHeadroom, physicsMs, simBacklogMs, simRate, renderScale;
        bool simLimited;
        float rpm, actualRpm, angleDeg, offsetX, offsetZ;
        double timeScale;
        int state, visibleMask, cameraPreset, quality;
        int engineId, engineAvailable, cycleDeg, throttleEpoch;
        int cylinders, focusCylinder;
        float focusedAngleDeg;
        double totalDisplacementCc, brakeLimit;
        std::array<CylinderDisplay, ColdStart::kMaxCylinders> cylinderDisplay;
        std::array<HealthState, ColdStart::kMaxCylinders> cylinderHealth;
        std::array<double, 14> partAnchors;
        unsigned partAnchorMask;
        // Selection echo and ring-gap dimension (alpha.5 bridge contract).
        int selectedPart, selectedCylinder;
        unsigned selectionGroupMask;
        std::array<float, 4> dimEndpoints;
        float dimValueMm;
        bool dimValid;
        bool paused, resolutionScaleLocked, audioEnabled, audioAvailable, assembled;
        StartTelemetry telemetry;
        EngineConfig config;
        EngineTune tune;
        DynoPull pull;
        std::array<double, 73> caseTrace;
    };
    ControlsSnapshot Controls() const;

    void SetResolutionScaleLocked(bool locked);
    void SetResolutionScale(float scale);

private:
    void ClearSurfaceLocked();
    void DestroyTargetLocked();
    bool EnsureTargetLocked(int width, int height);
    bool RenderFrame(int64_t frameTimeNanos, std::unique_lock<std::mutex>& lock);
    void RenderLoop();
    void StopWorker();

    bool AudioActiveLocked() const;
    void SilenceAudioLocked();
    void AudioLoop();

    // Surface transitions and start/stop serialize here. Workers only take
    // mutex_, so the lifecycle owner can join them without holding it.
    std::mutex lifecycleMutex_;
    std::thread renderThread_;
    mutable std::mutex mutex_;
    std::condition_variable fallbackWake_;
    ALooper* looper_{nullptr};
    bool running_{false};
    int preferredFps_{60};
    ANativeWindow* window_{nullptr};
    EglContext egl_{};
    EngineAudio audio_{};
    SceneRenderer scene_{};
    SimulationWorker physics_;
    int deviceThermal_ = -1;
    float thermalHeadroom_ = -1;
    int presentedWidth_ = 0, presentedHeight_ = 0;

    std::thread audioThread_;
    std::condition_variable audioWake_;
    uint64_t audioEpoch_{0};
    bool audioEnabled_{true};
    bool audioAvailable_{true};
    bool audioFocused_{false};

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
