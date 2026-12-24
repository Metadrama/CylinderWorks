#include "engine/core/scene_renderer.h"

namespace engine {
namespace {
struct Inspection {
    Vec3 target;
    float width, height, yaw, pitch;
};
const Inspection views[] = {
    {{.10f,1.10f,0}, 2.96f,4.65f,-24,7},      // cut face toward the camera
    {{-.02f,1.92f,0}, 1.08f,1.13f,-32,2},     // plug gap, seats and piston
    {{.04f,.19f,0}, 2.56f,2.45f,-37,10},
    {{.29f,2.65f,0}, 1.44f,1.32f,-40,12},
    {{.46f,.51f,-1.08f}, 2.10f,2.10f,171,7},  // gears on the rear of the case
};
} // namespace

void SceneRenderer::Initialize() {
    frameMs_ = 16.67f;
    slowFrames_ = fastFrames_ = 0;
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void SceneRenderer::Destroy() {
    engineCore_.ReleaseGraphics();
}

void SceneRenderer::SetViewSize(int width, int height) {
    viewWidth_ = std::max(width,1);
    viewHeight_ = std::max(height,1);
    const float budget = AdaptiveResolution::BudgetScale(viewWidth_,viewHeight_);
    SetResolutionScale(scaleLocked_ ? renderScale_ : budget - quality_*AdaptiveResolution::kScaleStep);
    FrameModel();
}

void SceneRenderer::SetResolutionScaleLocked(bool locked) {
    scaleLocked_ = locked;
    slowFrames_ = fastFrames_ = 0;
}

void SceneRenderer::SetResolutionScale(float scale) {
    const float budget = AdaptiveResolution::BudgetScale(viewWidth_, viewHeight_);
    renderScale_ = std::clamp(scale, AdaptiveResolution::kMinScale, budget);
    AdaptiveResolution::TargetSize(viewWidth_, viewHeight_, renderScale_, &renderWidth_, &renderHeight_);
    camera_.SetViewport(renderWidth_, renderHeight_);
}

void SceneRenderer::PrepareFrame(float deltaSeconds) {
    // Frame pacing is a presentation signal, independent of simulated time.
    // Ignore suspend gaps. It takes six times longer to restore detail than shed it.
    if (scaleLocked_ || deltaSeconds <= 0 || deltaSeconds > .25f) return;
    using AR = AdaptiveResolution;
    frameMs_ += .08f*(std::min(deltaSeconds*1000.f,66.f)-frameMs_);
    slowFrames_ = frameMs_ > AR::kHighFrameMs ? slowFrames_+1 : 0;
    fastFrames_ = frameMs_ < AR::kLowFrameMs ? fastFrames_+1 : 0;
    if (slowFrames_ >= AR::kFramesBetweenAdjust) {
        quality_ = std::min(quality_+1,2);
    } else if (fastFrames_ >= 6*AR::kFramesBetweenAdjust) {
        const float budget = AR::BudgetScale(viewWidth_,viewHeight_);
        if (renderScale_ >= budget - quality_*AR::kScaleStep - .001f)
            quality_ = std::max(quality_-1,0);
    } else return;
    slowFrames_ = fastFrames_ = 0;
    SetResolutionScale(AR::GovernScale(renderScale_,frameMs_));
}

void SceneRenderer::Orbit(float dx, float dy) {
    preset_ = -1;
    camera_.Orbit(dx,dy);
}
void SceneRenderer::Pan(float dx, float dy) {
    preset_ = -1;
    camera_.Pan(dx,dy);
}
void SceneRenderer::Zoom(float delta) {
    preset_ = -1;
    camera_.Zoom(delta);
}
void SceneRenderer::SetCameraPreset(int preset) {
    if (preset < 0 || preset >= static_cast<int>(std::size(views))) return;
    preset_ = preset;
    FrameModel();
}
void SceneRenderer::FrameModel() {
    if (preset_ < 0) return;
    const auto& v = views[preset_];
    const Vec3 offset{engineCore_.PlaneOffsetX(),0,engineCore_.PlaneOffsetZ()};
    camera_.Frame(v.target+offset,v.width,v.height,Radians(v.yaw),Radians(v.pitch));
}
void SceneRenderer::MoveAssemblyByScreenDelta(float dx, float dy) {
    preset_ = -1;
    const float s = std::sin(camera_.Yaw()), c = std::cos(camera_.Yaw());
    const float stride = .004f * camera_.Distance();
    engineCore_.SetPlaneOffset(engineCore_.PlaneOffsetX()+(dx*c-dy*s)*stride,
                               engineCore_.PlaneOffsetZ()-(dx*s+dy*c)*stride);
}

void SceneRenderer::Render(float deltaSeconds) {
    glViewport(0,0,renderWidth_,renderHeight_);
    glClearColor(.031f,.051f,.075f,1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const Mat4 vp = Multiply(camera_.ProjectionMatrix(),camera_.ViewMatrix());
    engineCore_.Update(deltaSeconds);
    engineCore_.Render(vp,camera_.EyePosition(),quality_);
}
} // namespace engine
