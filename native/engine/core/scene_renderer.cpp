#include "engine/core/scene_renderer.h"

#include <cmath>

#include "engine/core/log.h"

namespace engine {

namespace {
constexpr const char* kTag = "SceneRenderer";
constexpr float kMajorStep = 1.0f;
constexpr float kMinorStep = 0.1f;
constexpr float kPlaneExtent = 200.0f;

const char* kGridVertexShaderSrc = R"(#version 300 es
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

const char* kGridFragmentShaderSrc = R"(#version 300 es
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

    vec3 minorColor = vec3(0.35, 0.40, 0.55);
    vec3 majorColor = vec3(0.70, 0.80, 1.0);

    float alpha = mix(0.0, 0.25, minor);
    alpha = mix(alpha, 0.6, major);

    float fade = clamp(1.5 - length(vLocalPos.xz), 0.0, 1.0);
    alpha *= fade;

    if (alpha < 0.001) discard;
    fragColor = vec4(mix(minorColor, majorColor, major), alpha);
}
)";

}  // namespace

SceneRenderer::SceneRenderer() = default;

void SceneRenderer::Initialize() {
    gridShader_.Destroy();
    gridPlane_.Destroy();
    gridShaderReady_ = false;

    if (!gridShader_.Compile(kGridVertexShaderSrc, kGridFragmentShaderSrc)) {
        ENGINE_LOGE(kTag, "Failed to compile grid shader program");
        return;
    }

    uViewProj_ = glGetUniformLocation(gridShader_.Id(), "uViewProj");
    uModel_ = glGetUniformLocation(gridShader_.Id(), "uModel");
    uCameraPos_ = glGetUniformLocation(gridShader_.Id(), "uCameraPos");
    uExtent_ = glGetUniformLocation(gridShader_.Id(), "uExtent");
    uMajorStep_ = glGetUniformLocation(gridShader_.Id(), "uMajorStep");
    uMinorStep_ = glGetUniformLocation(gridShader_.Id(), "uMinorStep");

    gridPlane_.Initialize();
    gridShaderReady_ = true;
}

void SceneRenderer::Destroy() {
    gridShader_.Destroy();
    gridPlane_.Destroy();
    gridShaderReady_ = false;
}

void SceneRenderer::SetViewSize(int width, int height) {
    viewWidth_ = width > 0 ? width : 1;
    viewHeight_ = height > 0 ? height : 1;
    ApplyRenderSize();
}

void SceneRenderer::ApplyRenderSize() {
    // The budget is expressed in *view* pixels and is recomputed whenever the
    // view changes size, so a resize cannot leave the old scale behind.
    const float budget = AdaptiveResolution::BudgetScale(viewWidth_, viewHeight_);
    if (!scaleLocked_) {
        renderScale_ = budget;
    }
    renderScale_ = std::clamp(renderScale_, AdaptiveResolution::kMinScale,
                              std::min(AdaptiveResolution::kMaxScale, budget));
    AdaptiveResolution::TargetSize(viewWidth_, viewHeight_, renderScale_, &renderWidth_, &renderHeight_);
    camera_.SetViewport(renderWidth_, renderHeight_);
}

void SceneRenderer::SetResolutionScaleLocked(bool locked) {
    scaleLocked_ = locked;
    framesSinceAdjust_ = 0;
    if (!locked) {
        ApplyRenderSize();
    }
}

void SceneRenderer::SetResolutionScale(float scale) {
    const float budget = AdaptiveResolution::BudgetScale(viewWidth_, viewHeight_);
    renderScale_ = std::clamp(scale, AdaptiveResolution::kMinScale,
                              std::min(AdaptiveResolution::kMaxScale, budget));
    AdaptiveResolution::TargetSize(viewWidth_, viewHeight_, renderScale_, &renderWidth_, &renderHeight_);
    camera_.SetViewport(renderWidth_, renderHeight_);
}

void SceneRenderer::Orbit(float deltaYaw, float deltaPitch) {
    camera_.Orbit(deltaYaw, deltaPitch);
}

void SceneRenderer::Pan(float deltaX, float deltaY) {
    camera_.Pan(deltaX, deltaY);
}

void SceneRenderer::Zoom(float deltaScale) {
    camera_.Zoom(deltaScale);
}

void SceneRenderer::ResetCamera() {
    camera_.Reset();
    camera_.SetViewport(renderWidth_, renderHeight_);
    FrameModel();
}

void SceneRenderer::FrameModel() {
    Vec3 mn, mx;
    if (!engineCore_.RestBounds(&mn, &mx)) {
        return;
    }
    const Vec3 center{(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f};
    const float dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
    const float radius = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    camera_.SetViewport(renderWidth_, renderHeight_);
    camera_.Frame(center, radius);
}

void SceneRenderer::MoveAssemblyByScreenDelta(float dx, float dy) {
    // Screen-space drag (pixels, y down) -> a point on the ground plane.
    // The camera's right vector is the X axis of its basis; the ground
    // forward vector is right x up. Scale by the camera distance so the
    // assembly tracks the cursor at roughly one pixel per pixel.
    const float yaw = camera_.Yaw();
    const float sinYaw = std::sin(yaw);
    const float cosYaw = std::cos(yaw);
    // world right = (cos yaw, 0, -sin yaw); world "toward camera" on ground =
    // (sin yaw, 0, cos yaw). Dragging down (dy > 0) pushes the object away.
    const float stride = 0.004f * camera_.Distance();
    const float moveX = (dx * cosYaw - dy * sinYaw) * stride;
    const float moveZ = (-dx * sinYaw - dy * cosYaw) * stride;
    engineCore_.SetPlaneOffset(engineCore_.PlaneOffsetX() + moveX,
                               engineCore_.PlaneOffsetZ() + moveZ);
}

void SceneRenderer::Render(float deltaSeconds) {
    // The governor only runs on the unscaled path: a caller that pinned the
    // scale asked for exact pixels, not for automatic adjustment.
    if (!scaleLocked_ && framesSinceAdjust_ >= AdaptiveResolution::kFramesBetweenAdjust) {
        const float before = renderScale_;
        renderScale_ = AdaptiveResolution::GovernScale(renderScale_, deltaSeconds * 1000.0f);
        if (renderScale_ != before) {
            framesSinceAdjust_ = 0;
            ApplyRenderSize();
        }
    } else {
        framesSinceAdjust_++;
    }

    // Always size the viewport to the render target, even when the surface
    // changed size mid-frame.
    glViewport(0, 0, renderWidth_, renderHeight_);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.08f, 0.10f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Mat4 model = Mat4::Identity();
    const Mat4 view = camera_.ViewMatrix();
    const Mat4 proj = camera_.ProjectionMatrix();
    const Mat4 viewProj = Multiply(proj, view);

    if (gridShaderReady_) {
        glUseProgram(gridShader_.Id());
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);  // Grid doesn't block depth

        glUniformMatrix4fv(uViewProj_, 1, GL_FALSE, viewProj.Ptr());
        glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.Ptr());
        const Vec3 eye = camera_.EyePosition();
        glUniform3f(uCameraPos_, eye.x, eye.y, eye.z);
        glUniform1f(uExtent_, kPlaneExtent);
        glUniform1f(uMajorStep_, kMajorStep);
        glUniform1f(uMinorStep_, kMinorStep);
        gridPlane_.Draw();

        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    engineCore_.Update(deltaSeconds);
    engineCore_.Render(viewProj, camera_.EyePosition());
}

}  // namespace engine
