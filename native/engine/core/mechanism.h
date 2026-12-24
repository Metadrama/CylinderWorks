#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "engine/core/cold_start.h"
#include "engine/core/math_types.h"

namespace engine {

// scripts/study/mobile.py binds each rigid batch at TDC with both valves closed.
// The GLB stores metres. All transforms here are in app units (100 mm).
enum Joint {
    Crank, Rod, Piston, Housing, Spindle, Driver, Driven, Cam,
    InFollower, InRocker, InValve, InSpring,
    ExFollower, ExRocker, ExValve, ExSpring,
    Charge, Spark, Kernel, Flame, Inlet, Outlet, JointCount
};
struct Binding { const char* name; int control; };
inline constexpr Binding kBinding[] = {
    {"crank",0}, {"rod",1}, {"piston",2}, {"housing",3}, {"spindle",4},
    {"driver",5}, {"driven",5}, {"cam",4},
    {"intake_follower",4}, {"intake_rocker",4}, {"intake_valve",4}, {"intake_spring",4},
    {"exhaust_follower",4}, {"exhaust_rocker",4}, {"exhaust_valve",4}, {"exhaust_spring",4},
    {"gas_charge",6}, {"gas_spark",6}, {"gas_kernel",6}, {"gas_flame",6},
    {"gas_inlet",6}, {"gas_outlet",6}
};
static_assert(sizeof(kBinding)/sizeof(Binding) == JointCount);

struct Pose {
    Mat4 model = Mat4::Identity();
    float strength = 1;
};
using Mechanism = std::array<Pose, JointCount>;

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
        // A bounded illustration of heat release, not a solved 3D flame surface.
        const float progress = std::max(heat, std::clamp((a-Radians(355))/Radians(45),0.f,1.f));
        const float radius = 4 + 24*progress;
        const Vec3 center{-.178f*(1-progress), crown+height*.53f, 0};
        pose[Flame] = {Multiply(Mat4::Translate(center),Mat4::Scale({radius,height*45,radius})),heat};
        if (quality < 2) {
            const float kernel = std::clamp((Radians(390)-a)/Radians(24),0.f,1.f);
            pose[Kernel] = {Multiply(Mat4::Translate({-.178f,2.081f,0}),Mat4::Scale({6,8,6})),
                            std::sqrt(heat)*kernel};
        }
    }
    return pose;
}
} // namespace engine
