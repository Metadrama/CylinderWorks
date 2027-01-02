#pragma once

#include <array>
#include <optional>

#include "engine/core/adaptive_resolution.h"
#include "engine/core/camera.h"
#include "engine/core/engine_core.h"
#include "engine/core/grid_plane.h"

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
    void PrepareFrame(float deltaSeconds, int thermal = -1, float headroom = -1, bool limited = false);
    struct Frame {
        EngineCore::Frame engine;
        Mat4 vp;
        Vec3 eye;
        int width, height, quality;
    };
    Frame Capture();
    void Render(const Frame& frame);
    void Orbit(float dx, float dy);
    void Pan(float dx, float dy);
    void Zoom(float delta);
    void ResetCamera() { SetCameraPreset(0); }
    void FrameModel();
    bool SetEngine(int engineId);
    void SetCameraPreset(int preset);
    // -2 restore pre-Build view, -1 release auto, 0..5 regions, 10..20 parts.
    void BenchFocus(int target, bool animate);
    void SetFocusCylinder(int slot);
    void SetViewportInsets(float left, float top, float right, float bottom);
    int PickPart(float nx, float ny) const;
    void RefreshFraming() { FrameModel(); }
    int CameraPreset() const { return preset_; }
    void MoveAssemblyByScreenDelta(float dx, float dy);
    EngineCore& Core() { return engineCore_; }
    const EngineCore& Core() const { return engineCore_; }
    OrbitCamera& Camera() { return camera_; }
    // Normalised viewport positions (0..1, origin top-left) for the part
    // groups currently visible, so the UI can anchor tappable labels.
    struct PartAnchors {
        std::array<double, 14> coords{};
        unsigned mask = 0;
        int selectedPart=-1;
        int selectedCylinder=0;
        unsigned groupMask=0;
        float dim[4]={0,0,0,0};
        float dimValueMm=0;
        bool dimValid=false;
    };
    PartAnchors ProjectPartAnchors() const;
    // Selection highlight: part id (TopPart2T in Build, -1 clears), cylinder
    // (-1 = all), and a bitmask of related part ids for the group highlight.
    void SetSelection(int part, int cylinder, unsigned groupMask);

private:
    void CancelFocus();
    void FitBenchTarget();
    EngineCore engineCore_{};
    OrbitCamera camera_{};
    Vec2 usable_{1.f, 1.f};
    std::optional<OrbitCamera::View> beforeBench_;
    int beforePreset_ = -1, benchTarget_ = -1;
    OrbitCamera::View from_{}, to_{};
    float progress_ = 1.f;
    bool animateFocus_ = false;
    GridPlane floor_{};
    int preset_ = 0;
    int viewWidth_ = 1, viewHeight_ = 1;
    int renderWidth_ = 1, renderHeight_ = 1;
    float renderScale_ = 1;
    bool scaleLocked_ = false;
    int quality_ = 0;
    float frameMs_ = 16.67f;
    int slowFrames_ = 0, fastFrames_ = 0;
    int selectedPart_ = -1, selectedCylinder_ = 0;
    unsigned groupMask_ = 0;
};

} // namespace engine
