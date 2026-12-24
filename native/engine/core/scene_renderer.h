#pragma once

#include "engine/core/adaptive_resolution.h"
#include "engine/core/camera.h"
#include "engine/core/engine_core.h"

namespace engine {

// Shared scene for the Android window and desktop texture hosts.
class SceneRenderer {
public:
    void Initialize();
    void Destroy();
    void SetViewSize(int width, int height);
    int ViewWidth() const { return viewWidth_; }
    int ViewHeight() const { return viewHeight_; }
    int RenderWidth() const { return renderWidth_; }
    int RenderHeight() const { return renderHeight_; }
    float RenderScale() const { return renderScale_; }
    void SetResolutionScaleLocked(bool locked);
    bool ResolutionScaleLocked() const { return scaleLocked_; }
    void SetResolutionScale(float scale);
    int Quality() const { return quality_; }

    // Prepare before allocating/binding the target. Render never resizes it.
    void PrepareFrame(float deltaSeconds);
    void Render(float deltaSeconds);
    void Orbit(float dx, float dy);
    void Pan(float dx, float dy);
    void Zoom(float delta);
    void ResetCamera() { SetCameraPreset(0); }
    void FrameModel();
    void SetCameraPreset(int preset);
    int CameraPreset() const { return preset_; }
    void MoveAssemblyByScreenDelta(float dx, float dy);
    EngineCore& Core() { return engineCore_; }
    const EngineCore& Core() const { return engineCore_; }
    OrbitCamera& Camera() { return camera_; }

private:
    EngineCore engineCore_{};
    OrbitCamera camera_{};
    int preset_ = 0;
    int viewWidth_ = 1, viewHeight_ = 1;
    int renderWidth_ = 1, renderHeight_ = 1;
    float renderScale_ = 1;
    bool scaleLocked_ = false;
    int quality_ = 0;
    float frameMs_ = 16.67f;
    int slowFrames_ = 0, fastFrames_ = 0;
};

} // namespace engine
