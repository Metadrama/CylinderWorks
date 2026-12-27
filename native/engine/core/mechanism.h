#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "engine/core/cold_start.h"
#include "engine/core/geometry_2t.h"
#include "engine/core/math_types.h"

namespace engine {

// scripts/study/mobile.py (engine 0) and scripts/study/reed.py (engine 1) bind
// each rigid batch at TDC. The GLB stores metres; transforms are in app units
// (100 mm). Each preset validates its own joint names and shader gas category.
enum Joint {
    Crank, Rod, Piston, Housing, Spindle, Driver, Driven, Cam,
    InFollower, InRocker, InValve, InSpring,
    ExFollower, ExRocker, ExValve, ExSpring,
    Charge, Spark, Kernel, Flame, Inlet, Outlet, JointCount
};
enum Joint2T {
    Crank2, Rod2, Piston2, Housing2, Reed2, Ports2,
    CutHousing2, ClosedHousing2, CutPorts2, ClosedPorts2,
    // Outer shaft ends are shared by the whole inline engine; the runtime
    // inline chassis (base rails and intermediate bearing pedestals) is only
    // present for multi-cylinder builds and has no GLB batch.
    CrankEndLeft2, CrankEndRight2, InlineHousing2,
    Charge2, Spark2, Kernel2, Flame2, CaseGas2, ReedGas2, TransferGas2, ExhaustGas2,
    Joint2TCount
};
// Only the stationaries touched by the section have alternative batches.
inline constexpr unsigned kSection = 1, kClosed = 2;
struct Binding { const char* name; int control; int gas; unsigned modes = kSection | kClosed; };
// gas: 0 solid, 1 charge, 2 spark, 3/4 heat, 5 intake, 6 exhaust,
// 7 crankcase mixture, 8 transfer stream (two-stroke).
inline constexpr Binding kBinding[] = {
    {"crank",0,0}, {"rod",1,0}, {"piston",2,0}, {"housing",3,0}, {"spindle",4,0},
    {"driver",5,0}, {"driven",5,0}, {"cam",4,0},
    {"intake_follower",4,0}, {"intake_rocker",4,0}, {"intake_valve",4,0}, {"intake_spring",4,0},
    {"exhaust_follower",4,0}, {"exhaust_rocker",4,0}, {"exhaust_valve",4,0}, {"exhaust_spring",4,0},
    {"gas_charge",6,1}, {"gas_spark",6,2}, {"gas_kernel",6,3}, {"gas_flame",6,4},
    {"gas_inlet",6,5}, {"gas_outlet",6,6}
};
static_assert(sizeof(kBinding)/sizeof(Binding) == JointCount);
inline constexpr Binding kBinding2T[] = {
    {"crank",0,0}, {"rod",1,0}, {"piston",2,0}, {"housing",3,0},
    {"reed",4,0}, {"ports",5,0},
    {"cut_housing",3,0,kSection}, {"closed_housing",3,0,kClosed},
    {"cut_ports",5,0,kSection}, {"closed_ports",5,0,kClosed},
    {"crank_end_left",0,0}, {"crank_end_right",0,0}, {"inline_housing",3,0},
    {"gas_charge",6,1}, {"gas_spark",6,2}, {"gas_kernel",6,3}, {"gas_flame",6,4},
    {"gas_case",6,7}, {"gas_reed",6,5}, {"gas_transfer",6,8}, {"gas_exhaust",6,6}
};
static_assert(sizeof(kBinding2T)/sizeof(Binding) == Joint2TCount);

struct Pose {
    Mat4 model = Mat4::Identity();
    float strength = 1;
};
using Mechanism = std::array<Pose, JointCount>;
using Mechanism2T = std::array<Pose, Joint2TCount>;

inline Mat4 About(Vec3 pivot, Mat4 rotation) {
    return Multiply(Mat4::Translate(pivot), Multiply(rotation, Mat4::Translate(pivot * -1)));
}

inline Mechanism PositionMechanism(float a, const StartTelemetry& t, bool showGas, int quality) {
    Mechanism pose{};
    constexpr float r = ColdStart::kRadius * 10, length = ColdStart::kRod * 10;
    const float x = -r * std::sin(a), y = r * std::cos(a);
    const float rise = std::sqrt(length*length - x*x);
    const float wrist = y + rise;
    pose[Crank].model = pose[Driver].model = Mat4::RotateZ(a);
    pose[Rod].model = Multiply(Mat4::Translate({x,y,0}), Multiply(
        Mat4::RotateZ(std::atan2(x, rise)), Mat4::Translate({0,-r,0})));
    pose[Piston].model = Mat4::Translate({0,wrist-length-r,0});
    pose[Cam].model = pose[Driven].model = About({.65f,.72f,0}, Mat4::RotateZ(-.5f*a));

    for (const int base : {InFollower, ExFollower}) {
        const float mm = ColdStart::LiftMm(a, base == InFollower);
        // The support profile matches model.py:rise. Cubic inverse fit to the CAD
        // rocker pad over 0..5 mm; maximum predicted height error under 0.006 mm.
        const float follower = mm * (.642f - .0064f * mm);
        const float tilt = mm * (.0252439365f + mm * (.0001941949f - .00002078864f*mm));
        pose[base].model = Mat4::Translate({0,follower*.01f,0});
        pose[base+1].model = About({.4f,3,0}, Mat4::RotateZ(tilt));
        pose[base+2].model = Mat4::Translate({0,-mm*.01f,0});
        pose[base+3].model = About({0,2.48f,0}, Mat4::Scale({1,1-mm/34.88267f,1}));
    }

    for (int i=Charge; i<JointCount; ++i) pose[i].strength = 0;
    if (!showGas) return pose;
    const float crown = wrist + .38f;
    const float height = 2.046f - crown;
    const float heat = std::clamp(float(t.burn), 0.f, 1.f);
    pose[Spark].strength = t.spark;
    if (quality < 2) {
        pose[Charge] = {Multiply(Mat4::Translate({0,crown,0}),Mat4::Scale({1,height,1})),
                        std::clamp(.10f+.045f*float(t.pressureBar),.1f,.38f)};
        // Preserve sign for reversing flow. The solver supplies kg/s, not phase guesses.
        pose[Inlet].strength = std::clamp(float(t.intakeFlow)*160.f,-1.f,1.f);
        pose[Outlet].strength = std::clamp(float(t.exhaustFlow)*160.f,-1.f,1.f);
    }
    if (heat > 0) {
        // Illustrate released fraction as projected flame area; the envelope
        // may fade but a spent flame front must never contract to the plug.
        const float progress = std::sqrt(std::clamp(float(t.burnProgress),0.f,1.f));
        const float radius = 4 + 24*progress;
        const Vec3 center{-.178f*(1-progress), crown+height*.53f, 0};
        pose[Flame] = {Multiply(Mat4::Translate(center),Mat4::Scale({radius,height*45,radius})),heat};
        if (quality < 2) {
            const float kernel = 1.f-progress*progress;
            pose[Kernel] = {Multiply(Mat4::Translate({-.178f,2.081f,0}),Mat4::Scale({6,8,6})),
                            std::sqrt(heat)*kernel};
        }
    }
    return pose;
}

struct View2T {
    float reedMm = 0, pressureBar = 1.01325f, caseBar = 1.01325f;
    float reedFlow = 0, transferFlow = 0, exhaustFlow = 0;
    float burn = 0, burnProgress = 0, spark = 0;
};

inline Mechanism2T PositionMechanism2TView(float a, const Geometry2T& g, bool showGas, int quality,
                                           const View2T& t) {
    Mechanism2T pose{};
    const float r = float(g.radius * .01);  // mm -> 100 mm native units
    const float length = float(g.rod * .01);
    const float x = -r * std::sin(a), y = r * std::cos(a);
    const float rise = std::sqrt(length*length - x*x);
    const float wrist = y + rise;
    const float crown = wrist + float(g.crownY - g.pinY) * .01f;
    pose[Crank2].model = Mat4::RotateZ(a);
    pose[Rod2].model = Multiply(Mat4::Translate({x,y,0}), Multiply(
        Mat4::RotateZ(std::atan2(x, rise)), Mat4::Translate({0,-r,0})));
    pose[Piston2].model = Mat4::Translate({0, wrist - length - r, 0});
    const float lift = std::clamp(t.reedMm, 0.f, float(g.reedLift));
    const float reedAngle = std::asin(lift / float(g.reedLength));
    const Vec3 hinge{float(g.reedHingeX) * .01f, 0, float(g.reedHingeZ) * .01f};
    pose[Reed2].model = About(hinge, Mat4::RotateY(reedAngle));
    pose[CrankEndLeft2].model = pose[CrankEndRight2].model = pose[Crank2].model;

    for (int i=Charge2; i<Joint2TCount; ++i) pose[i].strength = 0;
    if (!showGas) return pose;
    const float roof = float(g.chamberRoofY) * .01f;
    const float height = roof - crown;
    const float radial = float((g.bore * 0.5 - 0.35) / 26.65); // gas charge clears bore
    const float heat = std::clamp(t.burn, 0.f, 1.f);
    // Spark proxy geometry is centred on its origin; place it at the electrode gap.
    const float sparkY = g.IsStock() ? 1.615f : std::max(1.6f, roof - .0352f);
    pose[Spark2] = {Mat4::Translate({0, sparkY, 0}), t.spark};
    if (quality < 2) {
        pose[Charge2] = {Multiply(Mat4::Translate({0,crown,0}),
                                  Mat4::Scale({radial,height,radial})),
                         std::clamp(.10f+.045f*t.pressureBar,.1f,.38f)};
        pose[CaseGas2].strength = std::clamp(.20f+.18f*t.caseBar,.20f,.60f);
        // Signed solver flows, g/s scaled to a bounded visual intensity.
        pose[ReedGas2].strength = std::clamp(t.reedFlow*60.f,-1.f,1.f);
        pose[TransferGas2].strength = std::clamp(t.transferFlow*40.f,-1.f,1.f);
        pose[ExhaustGas2].strength = std::clamp(t.exhaustFlow*40.f,-1.f,1.f);
        if (!g.IsStock()) {
            // Keep the stock GLB gas proxies inside the resized passages.
            const float caseScale = float(g.crankcaseRadius / 56.0);
            pose[CaseGas2].model = Mat4::Scale({caseScale, caseScale, 1.f});
            pose[ReedGas2].model = Mat4::Scale({caseScale, caseScale, caseScale});
            const float radialScale = float(g.bore / reed::bore);
            const float stockTransferH = float(reed::transferRoofY - reed::portBottomY);
            const float transferScaleY = float(
                (g.transferRoofY - g.portBottomY) / stockTransferH);
            const float transferShift = float(
                (g.portBottomY - transferScaleY * reed::portBottomY) * .01);
            pose[TransferGas2].model = Multiply(
                Mat4::Translate({0, transferShift, 0}),
                Mat4::Scale({radialScale, transferScaleY, radialScale}));
            const float stockExhaustCenter = float(
                (reed::portBottomY + reed::exhaustRoofY) * .005);
            const float exhaustCenter = float((g.portBottomY + g.exhaustRoofY) * .005);
            float exhaustScaleX = 1.f, exhaustShiftX = 0.f;
            if (g.fullShell) {
                const float x0 = float(g.barrelOuterRadius - 18.0);
                const float x1 = float(g.barrelOuterRadius + 38.0);
                exhaustScaleX = (x1 - x0) / 80.f;
                exhaustShiftX = (x0 - exhaustScaleX * 26.f) * .01f;
            }
            const float exhaustShiftY = exhaustCenter - radialScale * stockExhaustCenter;
            pose[ExhaustGas2].model = Multiply(
                Mat4::Translate({exhaustShiftX, exhaustShiftY, 0}),
                Mat4::Scale({exhaustScaleX, radialScale, radialScale}));
        }
    }
    if (heat > 0) {
        const float progress = std::sqrt(std::clamp(t.burnProgress,0.f,1.f));
        const float radius = (4 + 22*progress) * float(g.bore / reed::bore);
        const Vec3 center{0, crown+height*.52f, 0};
        pose[Flame2] = {Multiply(Mat4::Translate(center),Mat4::Scale({radius,height*45,radius})),heat};
        if (quality < 2) {
            // No contained kernel once the piston uncovers the exhaust.
            const float kernel = crown >= float(g.exhaustRoofY)*.01f ? 1.f-progress*progress : 0.f;
            const float halfHeight = std::min(height * 44.f, 6.f);
            const float kernelTop = g.IsStock() ? 1.65f : roof;
            pose[Kernel2] = {Multiply(Mat4::Translate({0,kernelTop-halfHeight*.01f,0}),
                                      Mat4::Scale({5,halfHeight,5})),
                             std::sqrt(heat)*kernel};
        }
    }
    return pose;
}

inline Mechanism2T PositionMechanism2T(float a, const StartTelemetry& t, bool showGas, int quality,
                                       const Geometry2T& g = StockGeometry2T()) {
    View2T v;
    v.reedMm = float(t.reedMm);
    v.pressureBar = float(t.pressureBar);
    v.caseBar = float(t.caseBar);
    v.reedFlow = float(t.reedFlow);
    v.transferFlow = float(t.transferFlow);
    v.exhaustFlow = float(t.exhaustFlow);
    v.burn = float(t.burn);
    v.burnProgress = float(t.burnProgress);
    v.spark = float(t.spark);
    return PositionMechanism2TView(a, g, showGas, quality, v);
}

// Shift an already-posed module along the shared crankshaft axis.
inline void OffsetMechanism2T(Mechanism2T& pose, float z) {
    const Mat4 shift = Mat4::Translate({0, 0, z});
    for (auto& p : pose) p.model = Multiply(shift, p.model);
}
} // namespace engine
