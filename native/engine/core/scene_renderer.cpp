#include "engine/core/scene_renderer.h"

#include <array>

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
const Inspection views2T[] = {
    {{-.10f,.82f,0}, 2.49f,3.24f,-26,9},      // intake bell, mounting eyes and plug terminal
    {{0,1.57f,0}, .80f,.72f,-9,4},            // plug gap, combustion chamber and rings
    {{0,.05f,0}, 1.49f,1.54f,-34,13},         // both webs and the main bearing carrier
    {{-.60f,0,0}, .79f,.76f,-36,10},          // reed hinge and cage
    {{.31f,1.14f,0}, 1.50f,1.06f,-13,-5},     // transfer window, exhaust and flange
    {{6.4f,1.14f,0}, 11.9f,3.0f,-14,10},      // expansion chamber, framed dynamically
};
constexpr int kViewCount = 5;
constexpr int kViewCount2T = 6;
constexpr float kFocusSeconds = .36f;

// Geometry in mm; like PositionMechanism2T, use 100 mm per scene unit.
float units(double mm) { return static_cast<float>(mm * .01); }

GltfModel::Bounds BenchBounds(const EngineCore::Frame& f, int target) {
    if (f.engine != 1) {
        // The fixed four-stroke reference model has no staged components.
        if (target == 0) return {{-.92f,-.98f,-1.22f}, {1.34f,3.15f,.82f}, -24,7};
        const auto& v = views[target < kViewCount ? target : 1];
        const Vec3 half{v.width*.5f, v.height*.5f, 0};
        return {v.target-half, v.target+half, v.yaw, v.pitch};
    }
    const auto& g = f.geometry;
    const int slot = std::clamp(f.focusCylinder, 0, f.cylinders - 1);
    const float halfBank = (f.cylinders - 1) * .5f;
    const float z = (slot - halfBank) * units(g.inlinePitchMm);
    const auto top = [&](int part) {
        auto poses = PositionMechanism2T(f.cylinders == 1 ? f.angle : f.localAngle[slot],
                                         f.telemetry, false, 0, g);
        OffsetMechanism2T(poses, z);
        return GltfModel::WorkbenchBounds(g, f.benchSpec, f.benchStage, slot, part, poses.data());
    };
    if (target >= 10) return top(target);

    const float rc = units(g.crankcaseRadius);
    const float flange = g.fullShell ? units(g.barrelOuterRadius + 38.) : 1.06f;
    const float bankYaw = f.cylinders > 1 && slot < f.cylinders - 1 ? -46.f : 0.f;
    switch (target) {
    case 1: { // chamber and squish band, or the separated top end
        if (f.benchStage > 0) return top(-1);
        const float r = units(g.linerOuterRadius);
        return {{-r,units(g.crownY)-r,z-r}, {r,units(g.chamberRoofY)+r*.6f,z+r},
                bankYaw ? bankYaw : -9.f, 4};
    }
    case 2: { // crankcase and main bearings
        const float depth = g.fullShell ? units(std::clamp(g.barrelOuterRadius + 6., 37., 60.)) : .47f;
        return {{-rc,-rc,z-depth}, {rc,rc,z+depth}, bankYaw ? bankYaw : -34.f, 13};
    }
    case 3: { // reed hinge, cage and lift stop
        const float hinge = units(g.reedHingeX), height = units(g.reedHeight)*.75f;
        const float depth = units(g.reedLength)*.6f;
        return {{hinge-height*1.6f,-height,z-depth}, {hinge+units(g.reedLift)+.04f,height,z+depth},
                bankYaw ? bankYaw : -36.f, 10};
    }
    case 4: { // transfer windows through to the exhaust flange
        const float r = units(g.barrelOuterRadius + 15.);
        // Ducts travel with the barrel; the expansion chamber stays behind.
        const float lift = f.benchStage >= 2 ?
            top(Barrel2).max.y - units(TopEndLayout2T(g,f.benchSpec).deck) : 0.f;
        return {{-units(g.transferWidth),lift+units(g.portBottomY)-.1f,z-r},
                {flange,lift+units(g.exhaustRoofY)+.1f,z+r}, bankYaw ? bankYaw : -13.f, -5};
    }
    }

    // Whole engine includes the stand, shaft ends and any removed components.
    // Treat the very long expansion chamber as a separate overview (target 5).
    const auto head = top(-1);
    const float span = halfBank * units(g.inlinePitchMm);
    const float intake = g.fullShell ? rc * (114.f/56.f) : 1.2f;
    Vec3 lo{std::min(-intake,head.min.x), std::min(units(BenchFloorYMm2T(g)),head.min.y),
            std::min(-span-.8f,head.min.z)};
    Vec3 hi{std::max(flange,head.max.x), std::max(units(g.chamberRoofY+65.),head.max.y),
            std::max(span+.8f,head.max.z)};
    if (target == 0) return {lo, hi, -26.f - 17.f*halfBank, 9.f + 2.f*halfBank};

    // Inline outlets fan about each exhaust flange, as in DrawInline.
    const float length = units(g.pipeTotalMm);
    const float y = units(g.fullShell ? (g.portBottomY + g.exhaustRoofY)*.5
                                     : (reed::portBottomY + reed::exhaustRoofY)*.5);
    const float radius = units(g.pipeBellyDiameterMm*.5 + 6.);
    const float spread = span + length*std::sin(Radians(4.5f*halfBank)) + radius;
    lo.y = std::min(lo.y, y-radius);
    lo.z = std::min(lo.z, -spread);
    hi.x = std::max(hi.x, flange+length);
    hi.y = std::max(hi.y, y+radius);
    hi.z = std::max(hi.z, spread);
    return {lo, hi, -12.f, f.cylinders > 1 ? 22.f : 10.f};
}
} // namespace

void SceneRenderer::Initialize() {
    frameMs_ = 16.67f;
    slowFrames_ = fastFrames_ = 0;
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    floor_.Initialize();
}

void SceneRenderer::Destroy() {
    floor_.Destroy();
    engineCore_.ReleaseGraphics();
}

void SceneRenderer::SetViewSize(int width, int height) {
    viewWidth_ = std::max(width,1);
    viewHeight_ = std::max(height,1);
    const float budget = AdaptiveResolution::BudgetScale(viewWidth_,viewHeight_);
    SetResolutionScale(scaleLocked_ ? renderScale_ : budget - quality_*AdaptiveResolution::kScaleStep);
    if (benchTarget_ >= 0) FitBenchTarget();
    else FrameModel();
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

void SceneRenderer::PrepareFrame(float deltaSeconds, int thermal, float headroom, bool limited) {
    // Camera time is display time, independent of RPM, pause and resolution lock.
    if (progress_ < 1.f && deltaSeconds > 0) {
        progress_ = std::min(1.f, progress_ + deltaSeconds / kFocusSeconds);
        camera_.Interpolate(from_, to_, progress_);
    }
    // Android headroom is a fraction of the severe threshold, not free capacity.
    // Never feed device pressure back into simulated heat, timing or combustion.
    if (scaleLocked_) return;
    using AR = AdaptiveResolution;
    const int floor = thermal >= 3 || headroom >= 1.f || limited ? 2 :
                      thermal >= 2 || headroom >= .8f ? 1 : 0;
    const float ceiling = std::max(AR::kMinScale,
        AR::BudgetScale(viewWidth_, viewHeight_) - floor * AR::kScaleStep);
    if (quality_ < floor || renderScale_ > ceiling) {
        quality_ = std::max(quality_, floor);
        SetResolutionScale(std::min(renderScale_, ceiling));
        slowFrames_ = fastFrames_ = 0;
    }
    // Ignore suspend gaps. It takes six times longer to restore detail than shed it.
    if (deltaSeconds <= 0 || deltaSeconds > .25f) return;
    frameMs_ += .08f*(std::min(deltaSeconds*1000.f,66.f)-frameMs_);
    slowFrames_ = frameMs_ > AR::kHighFrameMs ? slowFrames_+1 : 0;
    fastFrames_ = frameMs_ < AR::kLowFrameMs ? fastFrames_+1 : 0;
    if (slowFrames_ >= AR::kFramesBetweenAdjust) {
        quality_ = std::min(quality_+1,2);
    } else if (fastFrames_ >= 6*AR::kFramesBetweenAdjust) {
        const float budget = AR::BudgetScale(viewWidth_,viewHeight_);
        if (renderScale_ >= budget - quality_*AR::kScaleStep - .001f)
            quality_ = std::max(quality_-1,floor);
    } else return;
    slowFrames_ = fastFrames_ = 0;
    SetResolutionScale(std::min(ceiling, AR::GovernScale(renderScale_,frameMs_)));
}

void SceneRenderer::FitBenchTarget() {
    // Snapshot only on selection or layout changes, never follow a running
    // piston or move on each preview edit. No GL-thread batches are touched.
    const auto f = engineCore_.Capture();
    const auto b = BenchBounds(f, benchTarget_);
    to_ = camera_.FitBounds(b.min + f.offset, b.max + f.offset,
                            Radians(b.yaw), Radians(b.pitch), usable_);
    // Updating the destination as a panel slides must not restart the clock.
    camera_.Interpolate(from_, to_, progress_);
}

void SceneRenderer::BenchFocus(int target, bool animate) {
    if (target == -2) {
        if (!beforeBench_) return;
        benchTarget_ = -1;
        preset_ = beforePreset_;
        from_ = camera_.CurrentView();
        to_ = *beforeBench_;
        beforeBench_.reset();
        progress_ = animate ? 0.f : 1.f;
        camera_.Interpolate(from_, to_, progress_);
        return;
    }
    if (target < -1 || (target > 5 && target < Head2) || target > BaseGasket2) return;
    // Entering with auto disabled still needs an exit bookmark, but cancelling
    // a restore after leaving Build must not start another session.
    if (!beforeBench_ && (target >= 0 || engineCore_.Capture().benchStage >= 0)) {
        beforeBench_ = camera_.CurrentView();
        beforePreset_ = preset_;
    }
    CancelFocus();
    if (target == -1) return;
    benchTarget_ = target;
    animateFocus_ = animate;
    from_ = camera_.CurrentView();
    progress_ = animate ? 0.f : 1.f;
    FitBenchTarget();
}

void SceneRenderer::CancelFocus() {
    // Keep the bookmark for exit, but relinquish both movement and resize fit.
    preset_ = benchTarget_ = -1;
    progress_ = 1.f;
}
void SceneRenderer::Orbit(float dx, float dy) {
    CancelFocus();
    camera_.Orbit(dx,dy);
}
void SceneRenderer::Pan(float dx, float dy) {
    CancelFocus();
    camera_.Pan(dx,dy);
}
void SceneRenderer::Zoom(float delta) {
    CancelFocus();
    camera_.Zoom(delta);
}
bool SceneRenderer::SetEngine(int engineId) {
    if (beforeBench_ && engineId == engineCore_.EngineId()) return true;
    if (!engineCore_.SetEngine(engineId)) return false;
    beforeBench_.reset();
    SetCameraPreset(0);
    return true;
}
void SceneRenderer::SetCameraPreset(int preset) {
    const int count = engineCore_.EngineId() == 1 ? kViewCount2T : kViewCount;
    if (preset < 0 || preset >= count) return;
    CancelFocus();
    preset_ = preset;
    FrameModel();
}
void SceneRenderer::SetFocusCylinder(int slot) {
    const int before = engineCore_.FocusCylinder();
    engineCore_.SetFocusCylinder(slot);
    if (benchTarget_ >= 0 && before != engineCore_.FocusCylinder())
        BenchFocus(benchTarget_, animateFocus_);
    else if (preset_ >= 0) FrameModel();
}
void SceneRenderer::SetViewportInsets(float left, float top, float right, float bottom) {
    // Shift NDC projection origin into the unobstructed safe rectangle.
    const auto inset = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; };
    const float l = inset(left), t = inset(top), r = inset(right), b = inset(bottom);
    camera_.SetProjectionOffset(l - r, b - t);
    const Vec2 usable{std::max(.01f, 1.f-l-r), std::max(.01f, 1.f-t-b)};
    if (usable.x == usable_.x && usable.y == usable_.y) return;
    usable_ = usable;
    if (benchTarget_ >= 0) FitBenchTarget();
}
void SceneRenderer::SetSelection(int part, int cylinder, unsigned groupMask) {
    selectedPart_ = part;
    selectedCylinder_ = cylinder;
    groupMask_ = groupMask;
    engineCore_.SetSelection(part, cylinder, groupMask);
}
int SceneRenderer::PickPart(float nx, float ny) const {
    if (!std::isfinite(nx) || !std::isfinite(ny)) return -1;
    Vec3 origin{}, dir{};
    camera_.ScreenRay(nx, ny, origin, dir);
    return engineCore_.PickPart(origin, dir);
}
void SceneRenderer::FrameModel() {
    if (preset_ < 0 || progress_ < 1.f) return;
    const bool twoStroke = engineCore_.EngineId() == 1;
    const Inspection* viewsFor = twoStroke ? views2T : views;
    const auto& v = viewsFor[preset_];
    Vec3 target = v.target;
    target.x += engineCore_.PlaneOffsetX();
    target.z += engineCore_.PlaneOffsetZ();
    float width = v.width, height = v.height, yaw = v.yaw, pitch = v.pitch;
    const auto& g = engineCore_.Geometry();
    if (twoStroke && !g.IsStock()) {
        // Frame the configured envelope rather than the stock casting.
        const float boreScale = std::max(1.f, static_cast<float>(g.bore / reed::bore));
        const float caseScale = std::max(1.f, static_cast<float>(g.crankcaseRadius / 56.0));
        const float envelope = static_cast<float>(g.crownY + 65.0 + g.crankcaseRadius);
        const float globalScale = std::max(1.f, envelope / 281.f);
        const float horizontalScale = std::max(globalScale, .65f + .35f * boreScale);
        switch (preset_) {
        case 0:
            target.y = static_cast<float>(.82 + (g.crownY - g.crankcaseRadius - 104.0) / 200.0);
            width *= horizontalScale;
            height *= globalScale;
            break;
        case 1:
            target.y = static_cast<float>(
                1.57 + (g.chamberRoofY - 165.0213493705262) / 200.0);
            width *= boreScale;
            height *= std::max(1.f, static_cast<float>(
                (g.chamberRoofY - g.crownY) / 5.0213493705262));
            break;
        case 2:
            width *= caseScale;
            height *= caseScale;
            break;
        case 3:
            target.x = static_cast<float>(g.reedHingeX * .01 - .145);
            width *= caseScale;
            height *= caseScale;
            break;
        case 4:
            target.x = static_cast<float>(g.barrelOuterRadius * .01 - .045);
            target.y = static_cast<float>((g.portBottomY + g.exhaustRoofY) * .005 - .0015);
            width *= boreScale;
            height *= std::max(1.f, static_cast<float>(
                (g.exhaustRoofY - g.portBottomY) /
                (reed::exhaustRoofY - reed::portBottomY)));
            break;
        default: break;
        }
    }
    if (twoStroke && preset_ == 5) {
        const float start = static_cast<float>(
            (g.fullShell ? g.barrelOuterRadius + 38.0 : 106.0) * .01);
        const float yMm = static_cast<float>(g.fullShell
            ? (g.portBottomY + g.exhaustRoofY) * .5
            : (reed::portBottomY + reed::exhaustRoofY) * .5);
        const float length = static_cast<float>(g.pipeTotalMm * .01);
        const float caseScale = std::max(1.f, static_cast<float>(g.crankcaseRadius / 56.0));
        const float left = -1.45f * caseScale;
        const float end = start + length;
        target = {(left + end) * .5f, .82f, 0.f};
        width = end - left + .8f;
        height = std::max({3.4f, static_cast<float>(g.pipeBellyDiameterMm * .01) + 2.4f,
                           static_cast<float>(g.chamberRoofY * .01) + 1.4f});
        yaw = -14.f;
        pitch = 10.f;
        (void)yMm;
    }
    const int n = engineCore_.CylinderCount();
    if (twoStroke && n > 1) {
        const float modulePitch = static_cast<float>(g.inlinePitchMm * .01);
        const float span = (n - 1) * modulePitch;
        if (preset_ == 5) {
            // Fan the chamber outlets across the shaft so every pipe is visible.
            width = std::max(width * .94f + .5f, span * 1.15f + 4.0f);
            height = std::max(height, span * .48f + 2.2f);
            yaw = -24.f;
            pitch = 12.f;
        } else if (preset_ == 0) {
            width += span * 0.90f;
            height += span * 0.26f;
            yaw -= std::min(34.f, (n - 1) * 8.5f);
            pitch += std::min(4.f, (n - 1) * 1.f);
        } else {
            const int focus = engineCore_.FocusCylinder();
            target.z += (focus - (n - 1) * 0.5f) * modulePitch;
            yaw -= std::min(32.f, (n - 1) * 9.f);
        }
    }
    camera_.Frame(target,width,height,Radians(yaw),Radians(pitch));
}
SceneRenderer::PartAnchors SceneRenderer::ProjectPartAnchors() const {
    PartAnchors out;
    const bool twoStroke = engineCore_.EngineId() == 1;
    const auto& g = engineCore_.Geometry();
    const float modulePitch = static_cast<float>(g.inlinePitchMm * .01);
    const float z = twoStroke && engineCore_.CylinderCount() > 1
        ? (engineCore_.FocusCylinder() - (engineCore_.CylinderCount() - 1) * 0.5f) * modulePitch
        : 0.f;
    const Vec3 k4t[7] = {
        {0.f, 0.15f, 0.f}, {0.f, 0.98f, 0.f}, {0.f, 1.65f, 0.f},
        {0.f, 1.15f, 0.38f}, {0.f, 2.55f, 0.f}, {0.45f, 0.55f, -0.95f},
        {0.f, 2.00f, 0.f},
    };
    const Vec3 k2tStock[7] = {
        {0.f, 0.05f, z}, {0.f, 0.62f, z}, {0.f, 1.22f, z},
        {0.f, 0.95f, z + 0.30f}, {-0.55f, 0.02f, z}, {0.30f, 1.10f, z},
        {0.f, 1.48f, z},
    };
    std::array<Vec3, 7> k2tCustom{};
    const Vec3* anchors = twoStroke ? k2tStock : k4t;
    if (twoStroke && !g.IsStock()) {
        const float crown = static_cast<float>(g.crownY * .01);
        k2tCustom = {{
            {0.f, 0.05f, z},
            {0.f, 0.62f * static_cast<float>(g.pinY / reed::pinY), z},
            {0.f, crown - 0.38f, z},
            {0.f, 0.95f * static_cast<float>(g.crownY / reed::crownY), z + 0.30f},
            {static_cast<float>(g.reedHingeX * .01 - .095), 0.02f, z},
            {0.30f * std::max(1.f, static_cast<float>(g.bore / reed::bore)),
             static_cast<float>((g.portBottomY + g.exhaustRoofY) * .005 - .0415), z},
            {0.f, crown - 0.12f, z},
        }};
        anchors = k2tCustom.data();
    }
    const Mat4 vp = Multiply(camera_.ProjectionMatrix(), camera_.ViewMatrix());
    const float* m = vp.data.data();
    for (int i = 0; i < EngineCore::kPartCount; ++i) {
        if (!engineCore_.PartVisible(i)) continue;
        // With the shell closed, internal anchors would sit misleadingly on
        // the housing; only the shell itself is labelled.
        if (engineCore_.Assembled() && i != 3) continue;
        const Vec3 p{anchors[i].x + engineCore_.PlaneOffsetX(),
                     anchors[i].y, anchors[i].z + engineCore_.PlaneOffsetZ()};
        const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        if (!(w > 1e-4f)) continue;
        const float cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
        const float cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
        const double nx = static_cast<double>(cx / w) * 0.5 + 0.5;
        const double ny = 0.5 - static_cast<double>(cy / w) * 0.5;
        if (!(nx > 0.02 && nx < 0.98 && ny > 0.02 && ny < 0.98)) continue;
        out.coords[2 * i] = nx;
        out.coords[2 * i + 1] = ny;
        out.mask |= 1u << i;
    }
    out.selectedPart = selectedPart_;
    out.selectedCylinder = selectedCylinder_;
    out.groupMask = groupMask_;
    // Dimension the exposed ring end gap only in the repair macro (stage >= 3)
    // with a ring selected; the callout must land on visible cut faces.
    if (twoStroke && (selectedPart_ == TopRing2 || selectedPart_ == SecondRing2)) {
        const auto f = engineCore_.Capture();
        Vec3 a{}, b{};
        if (f.benchStage >= 3 && engineCore_.RingGapEndpoints(f.focusCylinder, a, b)) {
            // Same placement as the part anchors: focus-cylinder bank offset
            // plus the assembly plane offset, then the shared vp/w/NDC math.
            const float bankZ = f.cylinders > 1
                ? (f.focusCylinder - (f.cylinders - 1) * 0.5f) *
                  static_cast<float>(f.geometry.inlinePitchMm * .01)
                : 0.f;
            const Vec3 shift{engineCore_.PlaneOffsetX(), 0.f,
                             bankZ + engineCore_.PlaneOffsetZ()};
            a = a + shift;
            b = b + shift;
            const auto project = [&](const Vec3& p, double& nx, double& ny) {
                const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
                if (!(w > 1e-4f)) return false;
                const float cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
                const float cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
                nx = static_cast<double>(cx / w) * 0.5 + 0.5;
                ny = 0.5 - static_cast<double>(cy / w) * 0.5;
                return nx > 0.02 && nx < 0.98 && ny > 0.02 && ny < 0.98;
            };
            double ax = 0, ay = 0, bx = 0, by = 0;
            if (project(a, ax, ay) && project(b, bx, by)) {
                out.dim[0] = static_cast<float>(ax);
                out.dim[1] = static_cast<float>(ay);
                out.dim[2] = static_cast<float>(bx);
                out.dim[3] = static_cast<float>(by);
                out.dimValid = true;
            }
            out.dimValueMm = static_cast<float>(
                f.benchSpec.topEnd.EffectiveColdEndGapMm(f.geometry.bore));
        }
    }
    return out;
}
void SceneRenderer::MoveAssemblyByScreenDelta(float dx, float dy) {
    CancelFocus();
    const float s = std::sin(camera_.Yaw()), c = std::cos(camera_.Yaw());
    const float stride = .004f * camera_.Distance();
    engineCore_.SetPlaneOffset(engineCore_.PlaneOffsetX()+(dx*c-dy*s)*stride,
                               engineCore_.PlaneOffsetZ()-(dx*s+dy*c)*stride);
}

SceneRenderer::Frame SceneRenderer::Capture() {
    return {engineCore_.Capture(), Multiply(camera_.ProjectionMatrix(), camera_.ViewMatrix()),
            camera_.EyePosition(), renderWidth_, renderHeight_, quality_};
}

void SceneRenderer::Render(const Frame& frame) {
    glViewport(0, 0, frame.width, frame.height);
    glClearColor(.055f, .062f, .072f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float floorY = frame.engine.engine == 1
        ? static_cast<float>(BenchFloorYMm2T(frame.engine.geometry) * 0.01)
        : -0.98f;
    const float spanZ = frame.engine.engine == 1 && frame.engine.cylinders > 1
        ? (frame.engine.cylinders - 1) * static_cast<float>(frame.engine.geometry.inlinePitchMm * 0.005) + 0.72f
        : 0.78f;
    const float spanX = frame.engine.engine == 1
        ? std::max(0.85f, static_cast<float>(frame.engine.geometry.crankcaseRadius * 0.015))
        : 0.95f;
    floor_.Draw(frame.vp, frame.engine.offset, floorY, frame.eye, spanX, spanZ, frame.quality);
    engineCore_.Render(frame.engine, frame.vp, frame.eye, frame.quality);
}
} // namespace engine
