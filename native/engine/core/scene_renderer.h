#pragma once

#include <atomic>
#include <cstdint>

#include "engine/core/adaptive_resolution.h"
#include "engine/core/camera.h"
#include "engine/core/engine_core.h"
#include "engine/core/grid_plane.h"
#include "engine/core/math_types.h"
#include "engine/core/shader_program.h"

namespace engine {

// Platform-neutral scene pass: the ground grid plus the engine mechanism, drawn
// into whatever framebuffer the current GL context is bound to.
//
// Both the Android (EGL window surface) and the desktop (offscreen FBO texture)
// renderers own one of these, so the look and the camera behaviour cannot drift
// between platforms. Sizes are *view* pixels; the scene picks its own raster
// resolution from AdaptiveResolution and reports it back for diagnostics.
class SceneRenderer {
public:
    SceneRenderer();

    // Call with the GL context current and a framebuffer already bound.
    void Initialize();

    // Call with the GL context current before the context goes away.
    void Destroy();

    // The size of the surface the scene is presented into.
    void SetViewSize(int width, int height);
    int ViewWidth() const { return viewWidth_; }
    int ViewHeight() const { return viewHeight_; }

    // The size the scene is actually rasterised at (<= view size).
    int RenderWidth() const { return renderWidth_; }
    int RenderHeight() const { return renderHeight_; }
    float RenderScale() const { return renderScale_; }

    // Adaptive-resolution control. Locked scale pins it; unlocked follows the
    // pixel budget and the frame-time governor.
    void SetResolutionScaleLocked(bool locked);
    bool ResolutionScaleLocked() const { return scaleLocked_; }
    void SetResolutionScale(float scale);

    // Advances simulation by `deltaSeconds` and draws one frame.
    void Render(float deltaSeconds);

    void Orbit(float deltaYaw, float deltaPitch);
    void Pan(float deltaX, float deltaY);
    void Zoom(float deltaScale);
    void ResetCamera();

    // Pull the camera back to fit whatever parts are loaded (call after the
    // asset loaders finish). Keeps the current orbit angles.
    void FrameModel();

    // Drag the whole assembly across the ground plane (X/Z). The screen-space
    // delta is mapped through the camera's yaw so the assembly follows the
    // cursor whatever way the view has been orbited.
    void MoveAssemblyByScreenDelta(float dx, float dy);

    EngineCore& Core() { return engineCore_; }
    const EngineCore& Core() const { return engineCore_; }
    OrbitCamera& Camera() { return camera_; }

private:
    void ApplyRenderSize();

    ShaderProgram gridShader_{};
    GridPlane gridPlane_{};
    EngineCore engineCore_{};
    OrbitCamera camera_{};

    GLint uViewProj_{-1};
    GLint uModel_{-1};
    GLint uCameraPos_{-1};
    GLint uExtent_{-1};
    GLint uMajorStep_{-1};
    GLint uMinorStep_{-1};
    bool gridShaderReady_{false};

    int viewWidth_{1};
    int viewHeight_{1};
    int renderWidth_{1};
    int renderHeight_{1};
    float renderScale_{1.0f};
    bool scaleLocked_{false};
    int framesSinceAdjust_{0};
};

}  // namespace engine
