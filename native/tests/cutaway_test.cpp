// From project root (Linux with Mesa EGL):
// g++ -std=c++17 -O3 -Inative native/tests/cutaway_test.cpp native/engine/core/*.cpp -lEGL -lGLESv2 -o /tmp/cutaway-test
// EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 /tmp/cutaway-test [optional-existing-output-directory]
#include <EGL/egl.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "engine/core/geometry_2t.h"
#include "engine/core/scene_renderer.h"
#include "engine/core/simulation_worker.h"

using namespace engine;
namespace {
constexpr int w=720, h=840;
Vec3 point3(const Mat4& m, float x, float y, float z=0) {
    return {x*m.data[0]+y*m.data[4]+z*m.data[8]+m.data[12],
            x*m.data[1]+y*m.data[5]+z*m.data[9]+m.data[13],
            x*m.data[2]+y*m.data[6]+z*m.data[10]+m.data[14]};
}
Vec3 point(const Mat4& m, float x, float y) { return point3(m,x,y,0); }
bool near(const Vec3& a, const Vec3& b, float epsilon=1e-5f) {
    return Length(a-b) < epsilon;
}
std::vector<char> readAsset(const char* name) {
    std::ifstream f(name,std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(f)),{});
    assert(!data.empty());
    return data;
}
void checkMechanism() {
    for (int i=0; i<=720; ++i) {
        const float a=Radians(i);
        const auto p=PositionMechanism(a,{},false,0);
        assert(Length(point(p[Crank].model,0,.4f)-point(p[Rod].model,0,.4f))<1e-5f);
        assert(Length(point(p[Piston].model,0,1.604f)-point(p[Rod].model,0,1.604f))<1e-5f);
        assert(Length(point(p[Cam].model,.65f,.72f)-Vec3(.65f,.72f,0))<1e-5f);
        assert(std::abs(p[Cam].model.data[1]+std::sin(.5f*a))<1e-5f);
        for (int j:{InValve,ExValve}) {
            const float lift=ColdStart::LiftMm(a,j==InValve)*.01f;
            assert(std::abs(p[j].model.data[13]+lift)<1e-5f);
            assert(std::abs(point(p[j+1].model,0,2.48f).y-2.48f)<1e-5f);
            assert(std::abs(point(p[j+1].model,0,2.8288267f).y+lift-2.8288267f)<1e-5f);
        }
        for (int j=Charge;j<JointCount;++j) assert(!p[j].strength);
    }
    EngineCore ref;
    ref.SetRpm(1200);
    for (int i=0;i<120;++i) ref.Update(1.f/60);
    for (const float scale:{.25f,.1f,.025f}) {
        EngineCore test;
        test.SetRpm(1200);
        test.SetTimeScale(scale);
        for (int i=0;i<std::lround(120/scale); ++i) test.Update(1.f/60);
        assert(std::abs(test.ActualRpm()-ref.ActualRpm())<.01f);
        const float a=test.AngleDegrees();
        test.SetPaused(true);
        test.SetAngleDegrees(180);
        test.Update(.1f);
        assert(std::abs(test.Telemetry().volumeCc-256.354)<.001);
        test.SetPaused(false);
        assert(a==test.AngleDegrees());
    }
    const int epoch = ref.ThrottleEpoch();
    ref.SetThrottle(1, epoch);
    ref.Update(.04f);
    assert(ref.Telemetry().throttleOpening > 0);
    ref.SetPaused(true);
    ref.SetPaused(false);
    ref.SetThrottle(1, epoch);
    assert(!ref.Telemetry().throttleOpening && !ref.Telemetry().throttleDemand);
    ref.SetTimeScale(.025f);
    ref.SetThrottle(1, ref.ThrottleEpoch());
    assert(ref.Telemetry().throttleDemand == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(375));
    ref.Update(.02f);
    assert(!ref.Telemetry().throttleDemand && !ref.Telemetry().throttleOpening);
    for (int fault=0;fault<=3;++fault) {
        EngineCore engine;
        engine.SetFault(fault);
        engine.SetRpm(1200);
        bool discharge=false, burn=false, inflow=false, outflow=false;
        for (int i=0;i<10500;++i) {
            engine.Update(.0005f);
            auto t=engine.Telemetry();
            const auto p=PositionMechanism(Radians(engine.AngleDegrees()),t,true,0);
            discharge |= p[Spark].strength>0;
            burn |= p[Flame].strength>0;
            inflow |= p[Inlet].strength>0;
            outflow |= p[Outlet].strength<0;
            if (p[Flame].strength) assert(t.fires>0);
        }
        assert(discharge==(fault==0 || fault==3));
        assert(burn==(fault==0));
        assert(inflow && outflow);
    }
}

void checkMechanism2T() {
    const float r = float(reed::radius) * .01f;
    const float rod = float(reed::rod) * .01f;
    const float pin = float(reed::pinY) * .01f;
    const float crown = float(reed::crownY) * .01f;
    const float hingeX = float(reed::reedHingeX) * .01f;
    const float hingeZ = float(reed::reedHingeZ) * .01f;
    const float reedHalf = float(reed::reedLength) * .01f * .5f;
    const float maxLift = float(reed::reedMaxLift) * .01f;
    float crownMin = 1e9f, crownMax = -1e9f;
    const float liftAngle = std::asin(float(reed::reedMaxLift) / float(reed::reedLength));

    for (int i=0; i<=360; ++i) {
        StartTelemetry t{};
        t.reedMm = 4.0 * (i / 360.0);
        const float a = Radians(i);
        const auto p = PositionMechanism2T(a,t,false,0);
        const Vec3 crankPin = point3(p[Crank2].model,0,r);
        assert(near(point3(p[Rod2].model,0,r),crankPin,2e-5f));
        const Vec3 smallEnd = point3(p[Rod2].model,0,pin);
        assert(near(point3(p[Piston2].model,0,pin),smallEnd,2e-5f));
        assert(std::abs(Length(smallEnd-crankPin)-rod)<2e-5f);
        const float y = point3(p[Piston2].model,0,crown).y;
        crownMin = std::min(crownMin,y);
        crownMax = std::max(crownMax,y);
        assert(y <= float(reed::chamberRoofY)*.01f + 1e-5f);
        if (i == 0) assert(std::abs(y-crown)<2e-5f);
        if (i == 180) assert(std::abs(y-(crown-float(reed::stroke)*.01f))<2e-5f);
        assert(std::abs(p[Reed2].model.data[13])<1e-6f);
        for (int j=Charge2; j<Joint2TCount; ++j) assert(!p[j].strength);
    }
    assert(std::abs((crownMax-crownMin)-float(reed::stroke)*.01f)<3e-5f);

    // Loop closure and reed travel limits, including over-travel clamping.
    StartTelemetry closed{}, full{}, over{};
    full.reedMm = float(reed::reedMaxLift);
    over.reedMm = float(reed::reedMaxLift)+20.f;
    const auto p0 = PositionMechanism2T(0,closed,false,0);
    const auto p360 = PositionMechanism2T(Radians(360),closed,false,0);
    for (int i=0;i<16;++i) assert(std::abs(p0[Crank2].model.data[i]-p360[Crank2].model.data[i])<2e-5f);
    for (const auto* probe : {&closed,&full,&over}) {
        const auto p = PositionMechanism2T(Radians(30),*probe,false,0);
        const Vec3 hinge = point3(p[Reed2].model,hingeX,0,hingeZ);
        const Vec3 tip = point3(p[Reed2].model,hingeX,0,hingeZ+2*reedHalf);
        assert(near(hinge,Vec3(hingeX,0,hingeZ),2e-5f));
        assert(std::abs(tip.y)<1e-5f);
        if (probe == &closed) assert(std::abs(tip.x-hinge.x)<1e-6f);
        else {
            assert(std::abs((tip.x-hinge.x)-maxLift)<2e-5f);
            assert(std::abs((tip.x-hinge.x)-(2*reedHalf*std::sin(liftAngle)))<2e-5f);
        }
        assert(tip.z <= hinge.z + 0.31f);
    }
    StartTelemetry negative{};
    negative.reedMm = -3.0;
    const auto blocked = PositionMechanism2T(0,negative,false,0);
    assert(near(point3(blocked[Reed2].model,hingeX,0,hingeZ+2*reedHalf),
                Vec3(hingeX,0,hingeZ+2*reedHalf),2e-5f));

    // Spark and flame pose bindings; a misfire has spark but never invents a flame.
    StartTelemetry misfire{};
    misfire.spark = 1.f;
    misfire.burn = 0.f;
    const auto sparkPose = PositionMechanism2T(Radians(344),misfire,true,0);
    assert(sparkPose[Spark2].strength==1.f);
    assert(near(point3(sparkPose[Spark2].model,0,0),Vec3(0,1.615f,0),2e-5f));
    assert(sparkPose[Flame2].strength==0.f && sparkPose[Kernel2].strength==0.f);
    StartTelemetry burn{};
    burn.spark = 1.f;
    burn.burn = .5f;
    burn.reedFlow = .003;
    burn.transferFlow = -.002;
    burn.exhaustFlow = .001;
    burn.caseBar = 1.4;
    const auto burning = PositionMechanism2T(Radians(20),burn,true,0);
    assert(burning[Flame2].strength==.5f && burning[Kernel2].strength>0.f);
    assert(burning[ReedGas2].strength>0.f);
    assert(burning[TransferGas2].strength<0.f);
    assert(burning[ExhaustGas2].strength>0.f);
    assert(burning[CaseGas2].strength>.2f);
    const auto late = PositionMechanism2T(Radians(200),burn,true,0);
    assert(late[Flame2].strength>0.f && late[Kernel2].strength==0.f);
    const auto hidden = PositionMechanism2T(Radians(20),burn,false,0);
    for (int j=Charge2;j<Joint2TCount;++j) assert(hidden[j].strength==0.f);

    // Configured geometry drives the same slider-crank closure and bounds.
    for (const auto& cfg : {
             EngineConfig{58,50,104,10,96,120,4}, EngineConfig{48,48,96,13,90,110,3.5},
             EngineConfig{58,56,112,15,108,130,5}, EngineConfig{48,56,100,9,86,100,3},
             EngineConfig{59,54,110,9.5,95,118,4.5}, EngineConfig{66.4,72,130,9,90,120,5},
             EngineConfig{90,90,160,6,112,140,7}, EngineConfig{40,90,160,16,80,112,7}}) {
        const auto g = MakeGeometry2T(cfg);
        assert(!g.IsStock());
        const float r = float(g.radius)*.01f, rod = float(g.rod)*.01f;
        const float pin = float(g.pinY)*.01f, crownLocal = float(g.crownY)*.01f;
        const float hingeXg = float(g.reedHingeX)*.01f, hingeZg = float(g.reedHingeZ)*.01f;
        const float reedHalfG = float(g.reedLength)*.01f*.5f;
        float lo = 1e9f, hi = -1e9f;
        for (int i=0; i<=360; ++i) {
            StartTelemetry tt{};
            tt.burn = .4f; tt.spark = 1.f; tt.pressureBar = 4; tt.caseBar = 1.3;
            tt.reedFlow = .002; tt.transferFlow = -.001; tt.exhaustFlow = .001;
            tt.reedMm = 99.0; // clamped to configured lift stop
            const auto p = PositionMechanism2T(Radians(i),tt,true,0,g);
            const Vec3 cp = point3(p[Crank2].model,0,r);
            assert(near(point3(p[Rod2].model,0,r),cp,3e-5f));
            assert(near(point3(p[Rod2].model,0,pin),point3(p[Piston2].model,0,pin),3e-5f));
            assert(std::abs(Length(cp-point3(p[Rod2].model,0,pin))-rod)<3e-5f);
            const float y = point3(p[Piston2].model,0,crownLocal).y;
            lo = std::min(lo,y); hi = std::max(hi,y);
            assert(y <= float(g.chamberRoofY)*.01f + 1e-5f);
            assert(y >= crownLocal - float(g.stroke)*.01f - 3e-5f);
            const float lift = std::asin(std::min(1.f,float(cfg.reedLift)/float(g.reedLength)));
            const float tipX = point3(p[Reed2].model,hingeXg,0,hingeZg+2*reedHalfG).x;
            assert(std::abs(tipX-hingeXg-float(cfg.reedLift)*.01f)<3e-5f);
            assert(lift>0);
            if (i==0) assert(std::abs(y-crownLocal)<3e-5f);
            if (i==180) assert(std::abs(y-(crownLocal-float(g.stroke)*.01f))<3e-5f);
        }
        assert(std::abs((hi-lo)-float(g.stroke)*.01f)<5e-5f);
        const float roof = float(g.chamberRoofY)*.01f;
        const auto sp = PositionMechanism2T(Radians(344),burn,true,0,g);
        assert(std::abs(point3(sp[Spark2].model,0,0).y-(roof-.0352f))<1e-4f);
    }
}

using Pixels = std::vector<unsigned char>;
Pixels capture(SceneRenderer& scene, const char* dir, const std::string& label) {
    scene.PrepareFrame(0);
    const int width=scene.RenderWidth(),height=scene.RenderHeight();
    scene.Render(scene.Capture());
    assert(width==scene.RenderWidth() && height==scene.RenderHeight());
    std::vector<unsigned char> pixels(width*height*4);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    GLboolean writes=0;
    glGetBooleanv(GL_DEPTH_WRITEMASK,&writes);
    assert(glGetError()==GL_NO_ERROR && writes && !glIsEnabled(GL_BLEND));
    int lit=0;
    for (size_t i=0;i<pixels.size();i+=4) lit+=pixels[i]>30;
    assert(lit>width*height/100);
    if (dir) {
        std::ofstream out(std::string(dir)+"/"+label+".ppm",std::ios::binary);
        out<<"P6\n"<<width<<' '<<height<<"\n255\n";
        for(int y=height-1;y>=0;--y) for(int x=0;x<width;++x)
            out.write(reinterpret_cast<const char*>(pixels.data()+4*(y*width+x)),3);
        assert(out);
    }
    return pixels;
}

int changed(const Pixels& a, const Pixels& b) {
    assert(a.size()==b.size());
    int count=0;
    for (size_t i=0; i<a.size(); i+=4) {
        if (std::abs(a[i]-b[i])+std::abs(a[i+1]-b[i+1])+std::abs(a[i+2]-b[i+2])>30) ++count;
    }
    return count;
}

void checkViews(SceneRenderer& scene, const char* dir) {
    auto& core = scene.Core();
    assert(!core.Assembled());
    for (int i=0;i<6;++i) {
        scene.SetCameraPreset(i);
        const auto cut=capture(scene,dir,"2t_pose"+std::to_string(i));
        core.SetAssembled(true);
        const auto whole=capture(scene,dir,"2t_assembled"+std::to_string(i));
        if (i < 5) assert(changed(cut,whole)>w*h/100);
        if (i == 5) {
            // The expansion chamber stays on the ports layer in both modes.
            core.SetPartVisible(5,false);
            const auto hidden = capture(scene,dir,"2t_pose5_hideports");
            assert(changed(cut,hidden)>w*h/100);
            core.SetPartVisible(5,true);
        }
        core.SetAssembled(false);
        assert(cut==capture(scene,nullptr,""));
    }
    scene.SetCameraPreset(0);
    for (bool assembled : {false,true}) {
        core.SetAssembled(assembled);
        const std::string prefix = assembled ? "2t_closed_" : "2t_cut_";
        const auto all = capture(scene,dir,assembled ? "2t_assembled" : "2t_rest");
        for (int layer : {0,3,5}) {
            core.SetPartVisible(layer,false);
            const auto hidden=capture(scene,dir,prefix+"hide"+std::to_string(layer));
            assert(changed(all,hidden)>1000);
            core.SetPartVisible(layer,true);
        }
        // With both stationary layers hidden the moving geometry is identical.
        core.SetPartVisible(3,false);
        core.SetPartVisible(5,false);
        const auto movers=capture(scene,dir,prefix+"mechanism");
        core.SetAssembled(!assembled);
        assert(movers==capture(scene,nullptr,""));
        for (int layer : {0,1,2,4}) {
            core.SetPartVisible(layer,false);
            assert(changed(movers,capture(scene,nullptr,""))>100);
            core.SetPartVisible(layer,true);
        }
        core.SetPartVisible(3,true);
        core.SetPartVisible(5,true);
        core.SetAssembled(assembled);
        scene.Orbit(410,-45);
        capture(scene,dir,prefix+"rear");
        scene.SetCameraPreset(0);
    }
    core.SetAssembled(false);
}

void checkPreviewAndSwitching(SceneRenderer& scene) {
    auto& core = scene.Core();
    assert(core.AvailableMask()==3);
    assert(scene.SetEngine(1));
    assert(core.EngineId()==1 && core.CycleDegrees()==360);
    assert(core.State()==RunState::Stopped && !core.Paused() && core.AngleDegrees()==0);
    assert(!core.Telemetry().traceReady && !core.Assembled());
    assert(core.Telemetry().mechanicalIdle && core.Telemetry().idleScrew==.5);
    core.SetIdle(false, .6);
    core.SetFault(2);
    core.ResetCold();
    assert(core.EngineId()==1 && core.Telemetry().fault==2);
    assert(!core.Telemetry().mechanicalIdle && core.Telemetry().idleScrew==.6);
    core.SetFault(0);
    core.ResetCold();

    // Manual crank is geometry only: no invented ignition, reed lift or flow.
    core.SetPaused(true);
    core.SetAngleDegrees(400);
    core.Update(.1f);
    assert(std::abs(core.AngleDegrees()-360.f)<1e-3f);
    core.SetAngleDegrees(0);
    core.Update(.1f);
    auto t = core.Telemetry();
    assert(std::abs(t.volumeCc-reed::clearanceCc)<1e-4);
    assert(t.reedMm==0 && t.reedFlow==0 && t.transferFlow==0 && t.exhaustFlow==0);
    assert(t.spark==0 && t.burn==0 && t.transferAreaMm2==0 && t.exhaustAreaMm2==0);
    // At TDC the crankcase is at its largest volume; minimum is at BDC.
    assert(std::abs(t.caseCc-(reed::caseMinCc+reed::displacementCc))<1e-3);
    core.SetAngleDegrees(95.1);
    core.Update(.1f);
    auto exOnly = core.Telemetry();
    assert(exOnly.exhaustAreaMm2>0 && exOnly.transferAreaMm2==0);
    assert(exOnly.exhaustFlow==0 && exOnly.transferFlow==0);
    core.SetAngleDegrees(118.1);
    core.Update(.1f);
    auto both = core.Telemetry();
    assert(both.exhaustAreaMm2>0 && both.transferAreaMm2>0);
    core.SetAngleDegrees(180.0);
    core.Update(.1f);
    auto bdc = core.Telemetry();
    assert(std::abs(bdc.caseCc-reed::caseMinCc)<1e-3);
    assert(std::abs(bdc.exhaustAreaMm2-reed::exhaustWidth*(reed::exhaustRoofY-(reed::crownY-reed::stroke)))<1e-4);
    core.SetAngleDegrees(242.1);
    core.Update(.1f);
    auto trClosed = core.Telemetry();
    assert(trClosed.transferAreaMm2==0 && trClosed.exhaustAreaMm2>0);
    core.SetAngleDegrees(265.1);
    core.Update(.1f);
    auto closed = core.Telemetry();
    assert(closed.transferAreaMm2==0 && closed.exhaustAreaMm2==0);

    // Visibility is per engine and survives a round trip; switch resets live state.
    core.SetPartVisible(0,false);
    assert(!core.PartVisible(0));
    core.SetAngleDegrees(180);
    core.SetAssembled(true);
    assert(core.Assembled() && core.Paused() && !core.PartVisible(0));
    assert(std::abs(core.AngleDegrees()-180)<1e-3);
    assert(scene.SetEngine(0));
    assert(core.EngineId()==0 && core.CycleDegrees()==720);
    assert(core.Telemetry().mechanicalIdle && core.Telemetry().idleScrew==.5);
    core.SetAssembled(true);
    assert(!core.Assembled());
    assert(!core.Paused() && core.AngleDegrees()==0 && core.State()==RunState::Stopped);
    assert(core.PartVisible(0)); // 4T visibility untouched by 2T change
    core.SetPartVisible(1,false);
    assert(scene.SetEngine(1));
    assert(!core.PartVisible(0) && core.PartVisible(1)); // 2T visibility restored
    core.SetPartVisible(0,true);
    core.SetPartVisible(1,true);
    assert(!scene.SetEngine(2) && !scene.SetEngine(-1));
    assert(core.EngineId()==1);
    assert(scene.CameraPreset()==0);
    for (int i=0;i<6;++i) {
        scene.SetCameraPreset(i);
        assert(scene.CameraPreset()==i);
    }
    scene.SetCameraPreset(6);
    assert(scene.CameraPreset()==5);
    scene.SetCameraPreset(0);
    core.ResetCold();
}

bool mintCheck(float reed, float maxCase, float minCase) {
    return reed>1.f && maxCase>1.2f && minCase>0.5f && maxCase<2.0f;
}

void runTwoStroke(SceneRenderer& scene, const char* dir) {
    auto& core = scene.Core();
    assert(scene.SetEngine(1));
    core.ResetCold();
    scene.FrameModel();
    core.SetRpm(1200);
    int warm = 0;
    bool sawReed=false;
    float maxReed=0, maxCase=0, minCase=1e9f, maxReedFlow=0;
    // The idle governor trims reed travel once running; catch the wider
    // starting pulse while the engine is still catching.
    while (core.State()!=RunState::Running && warm<40000) {
        core.Update(.0005f);
        ++warm;
        const auto start = core.Telemetry();
        maxReed = std::max(maxReed, float(start.reedMm));
        maxReedFlow = std::max(maxReedFlow, float(start.reedFlow));
        maxCase = std::max(maxCase, float(start.caseBar));
        minCase = std::min(minCase, float(start.caseBar));
        if (!sawReed && start.reedMm>0.5f && start.reedFlow>1e-4) {
            scene.SetCameraPreset(3);
            capture(scene,dir,"2t_reed");
            sawReed=true;
        }
    }
    assert(core.State()==RunState::Running);
    bool sawSpark=false, sawBurn=false, sawTransfer=false;
    bool sawReverse=false, sawBlowdown=false, sawReversion=false;
    for (int i=0; i<12000; ++i) {
        core.Update(.0005f);
        const auto t = core.Telemetry();
        assert(t.engineId==1 && t.cycleDeg==360);
        assert(t.reedMm>=0 && t.reedMm<=float(reed::reedMaxLift)+1e-6f);
        assert(std::isfinite(t.pressureBar) && std::isfinite(t.caseBar));
        assert(t.pressureBar>0 && t.caseBar>0);
        maxReed=std::max(maxReed,float(t.reedMm));
        maxReedFlow=std::max(maxReedFlow,float(t.reedFlow));
        maxCase=std::max(maxCase,float(t.caseBar));
        minCase=std::min(minCase,float(t.caseBar));
        if (!sawSpark && t.spark>.6f) {
            scene.SetCameraPreset(1);
            capture(scene,dir,"2t_spark");
            sawSpark=true;
        }
        if (!sawBurn && t.burn>.7f && t.fires>0) {
            scene.SetCameraPreset(1);
            const auto fire=capture(scene,dir,"2t_combustion");
            const auto angle=core.AngleDegrees(), rpm=core.ActualRpm();
            core.SetPartVisible(6,false);
            assert(changed(fire,capture(scene,nullptr,""))>500);
            core.SetAssembled(true);
            const auto off=capture(scene,nullptr,"");
            core.SetPartVisible(6,true);
            assert(off==capture(scene,dir,"2t_closed_combustion"));
            assert(core.Assembled() && scene.CameraPreset()==1);
            assert(core.AngleDegrees()==angle && core.ActualRpm()==rpm);
            assert(core.State()==RunState::Running && core.Telemetry().fires==t.fires);
            core.SetAssembled(false);
            assert(fire==capture(scene,nullptr,""));
            scene.SetCameraPreset(0);
            capture(scene,dir,"2t_running");
            sawBurn=true;
        }
        if (!sawReed && t.reedMm>0.5f && t.reedFlow>1e-4) {
            scene.SetCameraPreset(3);
            capture(scene,dir,"2t_reed");
            sawReed=true;
        }
        if (!sawTransfer && t.transferFlow>1e-3) {
            scene.SetCameraPreset(4);
            capture(scene,dir,"2t_transfer");
            sawTransfer=true;
        }
        sawReverse |= t.transferFlow < -1e-4;
        if (!sawBlowdown && t.exhaustFlow < -1e-3) {
            scene.SetCameraPreset(4);
            capture(scene,dir,"2t_blowdown");
            sawBlowdown=true;
        }
        sawReversion |= t.exhaustFlow > 1e-4;
    }
    const auto t = core.Telemetry();
    std::printf("2T events spark=%d burn=%d reed=%d transfer=%d maxReedFlow=%.5f maxReed=%.2f state=%s rpm=%.0f scale=%.3f case=%.2f..%.2f\n",
                sawSpark,sawBurn,sawReed,sawTransfer,maxReedFlow,maxReed,core.StateName(),core.ActualRpm(),core.TimeScale(),minCase,maxCase);
    assert(sawSpark && sawBurn && sawReed && sawTransfer);
    assert(sawReverse && sawBlowdown && sawReversion);
    assert(mintCheck(maxReed, maxCase, minCase));
    assert(t.traceReady);
    for (int i=0;i<73;++i) {
        assert(std::isfinite(t.pressureTrace[i]) && t.pressureTrace[i]>0);
        assert(std::isfinite(core.CaseTrace()[i]) && core.CaseTrace()[i]>0);
    }
    std::printf("2T live: fires=%d misses=%d reed %.2f mm case %.2f–%.2f bar\n",
                t.fires,t.misses,maxReed,minCase,maxCase);
    // Quality tiers still render the two-stroke gas proxies without errors.
    scene.SetCameraPreset(1);
    for (int i=0;i<40;++i) scene.PrepareFrame(.033f);
    assert(scene.Quality()==1 && scene.RenderScale()<1);
    capture(scene,dir,"2t_conserve");
    for (int i=0;i<120;++i) scene.PrepareFrame(.033f);
    assert(scene.Quality()==2 && scene.RenderScale()==.5f);
    capture(scene,dir,"2t_essential");
    for (int i=0;i<1000;++i) scene.PrepareFrame(1.f/60);
    assert(scene.Quality()==0 && scene.RenderScale()==1);

    // A flooded spark shows discharge but no invented combustion.
    assert(scene.SetEngine(1));
    core.ResetCold();
    core.SetFault(3);
    core.SetRpm(1200);
    bool floodedSpark=false, floodedBurn=false;
    for (int i=0;i<14000;++i) {
        core.Update(.0005f);
        const auto f = core.Telemetry();
        if (f.spark>.6f && !floodedSpark) {
            scene.SetCameraPreset(1);
            capture(scene,dir,"2t_flooded_spark");
            floodedSpark=true;
        }
        floodedBurn |= f.burn>0 || f.fires>0;
    }
    assert(floodedSpark && !floodedBurn);
    assert(core.State()==RunState::Failed && core.Telemetry().reason==3);
    core.SetFault(0);
    core.ResetCold();
}

void checkCustomGeometry(SceneRenderer& scene, const char* dir) {
    auto& core = scene.Core();
    assert(scene.SetEngine(1));
    core.ResetCold();
    scene.ResetCamera();
    scene.FrameModel();
    const auto stock = capture(scene, dir, "2t_stock_ref");
    const int stockTris = core.ProceduralTriangles();
    assert(!core.ProceduralGeometry() && stockTris > 2000);

    const EngineConfig wide{58,50,104,10,96,120,4};
    core.SetConfig(wide);
    assert(core.Config()==wide && core.State()==RunState::Stopped && !core.Paused());
    const auto wideCut = capture(scene, dir, "2t_custom_wide_cut");
    assert(core.ProceduralGeometry() && core.ProceduralTriangles()>15000);
    assert(changed(stock, wideCut) > w*h/100);
    core.SetAssembled(true);
    const auto wideClosed = capture(scene, dir, "2t_custom_wide_closed");
    assert(changed(wideCut, wideClosed) > w*h/100);
    core.SetAssembled(false);
    core.SetPaused(true);
    core.SetAngleDegrees(180);
    const auto gw = MakeGeometry2T(wide);
    auto t = core.Telemetry();
    assert(std::abs(t.volumeCc - 1e6*gw.Volume(Radians(180))) < 1e-3);
    assert(std::abs(t.caseCc - 1e6*gw.CaseVolume(Radians(180))) < 1e-3);
    assert(std::abs(t.boreMm-58)<1e-9 && std::abs(t.strokeMm-50)<1e-9 && std::abs(t.rodMm-104)<1e-9);
    assert(t.configCustom && std::abs(t.exhaustTiming-96)<1e-9 && std::abs(t.transferTiming-120)<1e-9);
    capture(scene, dir, "2t_custom_wide_bdc");
    core.SetPaused(false);

    const EngineConfig small{48,48,96,13,90,110,3.5};
    core.SetConfig(small);
    assert(core.Config()==small);
    const auto smallCut = capture(scene, dir, "2t_custom_small_cut");
    assert(changed(wideCut, smallCut) > w*h/100);
    core.SetAssembled(true);
    capture(scene, dir, "2t_custom_small_closed");
    core.SetAssembled(false);
    scene.SetCameraPreset(1);
    capture(scene, dir, "2t_custom_small_side");
    scene.SetCameraPreset(0);

    // Real-world oversize engines rebuild a full procedural shell (barrel,
    // head, plug, crankcase, intake and exhaust) with geometry-driven framing.
    const int wideTris = core.ProceduralTriangles();
    for (const auto& [name, cfg] : {
             std::pair{"tzm150", EngineConfig{59, 54, 110, 9.5, 95, 118, 4.5}},
             std::pair{"mx250", EngineConfig{66.4, 72, 130, 9, 90, 120, 5}},
             std::pair{"big90", EngineConfig{90, 90, 160, 6, 112, 140, 7}}}) {
        core.SetConfig(cfg);
        assert(core.Config() == cfg);
        const auto g = MakeGeometry2T(cfg);
        assert(g.fullShell);
        core.ResetCold();
        scene.ResetCamera();
        scene.FrameModel();
        const std::string tag = std::string("2t_full_") + name;
        const auto cut = capture(scene, dir, tag + "_cut");
        assert(core.ProceduralGeometry() && core.ProceduralTriangles() > wideTris);
        assert(changed(stock, cut) > w * h / 100);
        const auto anchors = scene.ProjectPartAnchors();
        assert(anchors.mask & (1u << 3));
        core.SetAssembled(true);
        const auto closed = capture(scene, dir, tag + "_closed");
        assert(changed(cut, closed) > w * h / 100);
        const auto closedAnchors = scene.ProjectPartAnchors();
        assert(closedAnchors.mask == (1u << 3));
        core.SetAssembled(false);
        for (int preset = 0; preset < 6; ++preset) {
            scene.SetCameraPreset(preset);
            const auto view = capture(scene, dir, tag + "_camera" + std::to_string(preset));
            assert(view.size() == stock.size());
        }
        scene.SetCameraPreset(0);
        core.SetPaused(true);
        core.SetAngleDegrees(180);
        auto t = core.Telemetry();
        assert(std::abs(t.volumeCc - 1e6 * g.Volume(Radians(180))) < 1e-3);
        assert(std::abs(t.caseCc - 1e6 * g.CaseVolume(Radians(180))) < 1e-3);
        assert(std::abs(t.boreMm - cfg.bore) < 1e-9 && std::abs(t.strokeMm - cfg.stroke) < 1e-9);
        capture(scene, dir, tag + "_bdc");
        core.SetPaused(false);
    }

    // Invalid drafts are clamped; the applied values are what the UI receives.
    const EngineConfig raw{100,20,10,99,107,100,99};
    core.SetConfig(raw);
    assert(core.Config()==raw.Clamped());
    assert(core.Config().bore==90 && core.Config().stroke==40 && core.Config().rod==80);
    assert(core.Config().compression==16 && core.Config().exhaustTiming==107);
    assert(core.Config().transferTiming==119 && core.Config().reedLift==7);
    capture(scene, dir, "2t_custom_clamped");

    // Wear and damage survive a geometry change; a rebuild clears only damage.
    core.SetHealth(.35,.25,3,.12,.06,.18);
    core.SetConfig(wide);
    auto h = core.Telemetry();
    assert(std::abs(h.wear-.35)<1e-9 && std::abs(h.fouling-.25)<1e-9 && h.knocks==3);
    assert(std::abs(h.knockDamage-.12)<1e-9 && std::abs(h.overRevDamage-.06)<1e-9 && std::abs(h.heatDamage-.18)<1e-9);
    core.SetFault(4);
    core.Rebuild();
    h = core.Telemetry();
    assert(h.wear==0 && h.fouling==0 && h.knockDamage==0 && h.overRevDamage==0 && h.heatDamage==0 && h.knocks==0);
    assert(h.fault==0 && core.Config()==wide && !core.Paused());
    core.SetFault(0);
    core.ResetCold();

    // Restoring stock geometry returns to the bundled GLB byte for byte.
    core.SetConfig(EngineConfig{});
    assert(core.Config().IsStock());
    scene.ResetCamera();
    scene.FrameModel();
    const auto restored = capture(scene, dir, "2t_stock_restored");
    assert(!core.ProceduralGeometry() && core.ProceduralTriangles() == stockTris);
    assert(restored == stock);

    // Switching engines keeps each engine's own wear and damage; Rebuild
    // clears only the selected engine.
    core.SetHealth(.4,.2,2,.1,.05,.15);
    assert(scene.SetEngine(0));
    core.Rebuild(); // earlier four-stroke runs may have left wear; start clean
    auto four = core.Telemetry();
    assert(four.engineId==0 && four.wear==0 && four.knocks==0 && four.knockDamage==0);
    core.SetHealth(.25,.1,1,.02,.03,.04);
    assert(scene.SetEngine(1));
    auto two = core.Telemetry();
    assert(two.engineId==1 && std::abs(two.wear-.4)<1e-9 && std::abs(two.fouling-.2)<1e-9);
    assert(two.knocks==2 && std::abs(two.knockDamage-.1)<1e-9);
    assert(std::abs(two.overRevDamage-.05)<1e-9 && std::abs(two.heatDamage-.15)<1e-9);
    assert(scene.SetEngine(0));
    four = core.Telemetry();
    assert(std::abs(four.wear-.25)<1e-9 && four.knocks==1 && std::abs(four.heatDamage-.04)<1e-9);
    core.Rebuild();
    four = core.Telemetry();
    assert(four.wear==0 && four.knocks==0 && four.knockDamage==0);
    assert(scene.SetEngine(1));
    two = core.Telemetry();
    assert(std::abs(two.wear-.4)<1e-9 && two.knocks==2);
    core.Rebuild();
    core.ResetCold();

    EngineTune tune;
    tune.flywheelKg = 1;
    core.SetTune(tune);
    for (int mode = 0; mode < 4; ++mode) {
        core.Rebuild();
        assert(std::abs(core.Inertia() - .01855) < 1e-7);
        core.SetPull(true, 2);
        for (int i = 0; i < 70; ++i) core.Update(.05f);
        assert(core.Pull().status == DynoPull::Collecting);
        core.SetThrottle(0, core.ThrottleEpoch());
        assert(core.Telemetry().throttleDemand == 1);
        if (mode == 0) core.SetPaused(true);
        if (mode == 1) core.CancelThrottle();
        if (mode == 2) core.SetRpm(0);
        if (mode == 3) {
            assert(scene.SetEngine(0));
            assert(std::abs(core.Inertia() - .0232) < 1e-7);
            assert(scene.SetEngine(1));
            assert(std::abs(core.Inertia() - .01855) < 1e-7);
        } else assert(core.Pull().status == DynoPull::Interrupted);
        assert(!core.Telemetry().throttleDemand && !core.Telemetry().brakeNm);
    }
    core.SetTune({});
    core.Rebuild();
    // Leave a custom build active to exercise context recreation.
    core.SetConfig(wide);
    assert(core.Config()==wide);
}
void checkScheduler(SceneRenderer& scene) {
    using namespace std::chrono;
    SimulationClock clock;
    SimulationClock::Time t{};
    clock.Sync(t, 1);
    clock.Sync(t += 2ms, .25f);
    clock.Sync(t += 4ms, .1f);
    clock.Sync(t += 5ms, .025f);
    clock.Sync(t += 20ms, 1);
    assert(clock.TakeBatch() == 8 && !clock.Pending());
    clock.Sync(t += 15s, 1);
    assert(clock.Limited() && clock.BacklogMs() == 1000);

    assert(scene.SetEngine(1));
    auto& core = scene.Core();
    core.SetConfig({});
    core.SetTune({});
    core.SetTimeScale(1);
    scene.SetResolutionScaleLocked(false);
    scene.SetViewSize(w,h);
    auto pull = [&](bool stalls) {
        core.Rebuild();
        core.SetPull(true, 2);
        SimulationClock pacing;
        pacing.Sync(t, 1);
        int count = 0;
        for (int ms = 0; ms < 9000;) {
            const int dt = std::min(9000-ms, stalls ? (ms%2 ? 329 : 17) : 4);
            pacing.Sync(t += milliseconds(dt), 1);
            while (int n = pacing.TakeBatch()) {
                core.AdvanceSimulation(n*kAudioTickSeconds);
                count += n;
            }
            ms += dt;
            scene.PrepareFrame(dt*.001f, stalls ? 3 : -1, -1, pacing.Limited());
            const auto frame = scene.Capture();
            if (stalls) {
                assert(frame.quality == 2 && scene.RenderScale() <= .75f);
                const auto angle = core.AngleDegrees();
                scene.Render(frame);
                assert(angle == core.AngleDegrees());
            }
        }
        assert(count == 18000 && core.Pull().status == DynoPull::Complete);
        return core.Pull();
    };
    const auto a = pull(false);
    const auto frame = scene.Capture();
    const auto b = pull(true);
    std::fprintf(stderr, "Single pull rows=%d elapsed=%.4f\n", b.count, b.elapsed);
    assert(a.samples == b.samples && a.elapsed == b.elapsed && b.count > 0);
    assert(frame.engine.angle == scene.Capture().engine.angle);
    const auto after = core.Telemetry();
    assert(frame.engine.telemetry.pressureBar == after.pressureBar);
    assert(frame.engine.telemetry.headTempK == after.headTempK);
    assert(frame.engine.telemetry.wear == after.wear);
    std::printf("Stalled render: %d identical rows, %.4fs, matching pressure, heat and wear\n", b.count,b.elapsed);
    for (int i=0;i<1500;++i) scene.PrepareFrame(.016f);
    assert(scene.Quality()==0 && scene.RenderScale()==1);
    scene.PrepareFrame(.016f, 0, .85f);
    assert(scene.Quality()==1 && scene.RenderScale()==.875f);

    // Real worker: no Render calls while the shaft advances. Repeated stops
    // must not leave an updater alive or catch up time spent off-surface.
    SimulationWorker worker;
    std::mutex mutex;
    for (int i=0;i<3;++i) {
        std::unique_lock lock(mutex);
        core.Rebuild();
        worker.Start(core, mutex);
        core.SetPull(true,2);
        worker.Sync(core);
        lock.unlock();
        std::this_thread::sleep_for(120ms);
        lock.lock();
        assert(core.Pull().elapsed >= .06);
        worker.SetVisible(core,false);
        const auto elapsed = core.Pull().elapsed;
        lock.unlock();
        std::this_thread::sleep_for(60ms);
        lock.lock();
        assert(core.Pull().elapsed == elapsed);
        worker.SetVisible(core,true);
        assert(worker.BacklogMs()==0);
        core.SetPaused(true);
        worker.Sync(core);
        assert(!core.Pull().Active() && worker.Rate()==0);
        worker.Stop();
        lock.unlock();
        worker.Join();
    }
}

EngineConfig stockCylinders(int n) {
    EngineConfig c{};
    c.cylinders = n;
    return c;
}

void checkBenchCamera(SceneRenderer& scene, const char* dir) {
    assert(scene.SetEngine(1));
    auto& core = scene.Core();
    auto& camera = scene.Camera();
    const auto original = core.Config();
    core.SetConfig({});
    core.ResetCold();
    core.SetPlaneOffset(.36f, -.47f);
    scene.SetResolutionScaleLocked(true);
    scene.SetViewSize(w,h);
    scene.SetCameraPreset(2);
    const auto command = [&](const char* json) {
        const auto result = core.BenchCommand(json);
        if (result.find(R"("ok":true)") == std::string::npos) {
            std::fprintf(stderr, "Bench request %s failed: %s\n",json,result.c_str());
            assert(false);
        }
    };
    const auto sameView = [&](const OrbitCamera::View& v) {
        return near(camera.Target(),v.target) && std::abs(camera.Distance()-v.distance)<1e-5f &&
               std::abs(camera.Pitch()-v.pitch)<1e-5f && std::abs(camera.Yaw()-v.yaw)<1e-5f;
    };
    // In addition to x/y, check both clip planes; a centred macro subject
    // could otherwise be invisible. Coordinates are relative to the full view.
    const auto project = [&](Vec3 p) {
        const Mat4 vp = scene.Capture().vp;
        const auto c = point3(vp,p.x,p.y,p.z);
        const float d = vp.data[3]*p.x + vp.data[7]*p.y + vp.data[11]*p.z + vp.data[15];
        assert(d > 0 && std::abs(c.z) < d);
        return Vec2{.5f+.5f*c.x/d,.5f-.5f*c.y/d};
    };
    const auto saved = camera.CurrentView();
    command(R"({"op":"enter"})");
    const auto fresh = scene.ProjectPartAnchors();
    assert(fresh.selectedPart==-1 && fresh.selectedCylinder==0 && fresh.groupMask==0 && !fresh.dimValid);
    scene.BenchFocus(0,true);
    assert(sameView(saved));
    scene.PrepareFrame(.1f);
    assert(!sameView(saved) && core.State()==RunState::Stopped);
    const auto halfway = camera.CurrentView();
    scene.SetViewportInsets(.02f,.08f,.04f,.68f);
    scene.PrepareFrame(.3f);
    assert(!sameView(halfway));
    const auto portrait = camera.CurrentView();
    const auto center = project(portrait.target);
    assert(std::abs(center.x-.49f)<1e-4f && std::abs(center.y-.20f)<1e-4f);
    const auto offset = scene.Capture().engine.offset;
    assert(project(offset+Vec3{0,2.25f,0}).y > .08f);
    assert(project(offset+Vec3{0,-1.02f,0}).y < .32f);
    scene.SetViewportInsets(0,0,0,0);
    assert(camera.Distance() < portrait.distance);
    scene.BenchFocus(-2,true);
    scene.PrepareFrame(.4f);
    assert(sameView(saved) && scene.CameraPreset()==2);

    scene.BenchFocus(-1,false); // enter without auto
    scene.Orbit(40,0);
    scene.BenchFocus(-2,false);
    assert(sameView(saved) && scene.CameraPreset()==2);
    scene.Orbit(100,-12);
    scene.Pan(20,10);
    const auto manual = camera.CurrentView();
    for (int action=0; action<4; ++action) {
        scene.BenchFocus(0,false);
        scene.BenchFocus(1,true);
        scene.PrepareFrame(.12f);
        if (action==0) scene.Orbit(-20,10);
        if (action==1) scene.Pan(8,-9);
        if (action==2) scene.Zoom(.25f);
        if (action==3) scene.BenchFocus(-1,false);
        const auto interrupted = camera.CurrentView();
        scene.SetViewportInsets(0,.05f,.35f,.1f);
        scene.SetViewSize(650,390);
        scene.RefreshFraming();
        scene.PrepareFrame(.5f);
        assert(sameView(interrupted));
        scene.SetViewSize(w,h);
        scene.SetViewportInsets(0,0,0,0);
        scene.BenchFocus(-2,false);
        assert(sameView(manual) && scene.CameraPreset()==-1);
    }

    for (EngineConfig config : {EngineConfig{}, EngineConfig{90,90,160,6,112,140,7,5}}) {
        config.pipeLength = config.cylinders > 1 ? 1800 : 0;
        core.SetConfig(config);
        core.ResetCold();
        scene.SetFocusCylinder(0);
        scene.SetViewSize(380,820);
        scene.SetViewportInsets(.03f,.06f,.03f,.47f);
        const auto& g = core.Geometry();
        for (int target=0;target<=5;++target) {
            scene.BenchFocus(target,false);
            const auto snapped = camera.CurrentView();
            scene.PrepareFrame(.5f);
            assert(sameView(snapped));
            const auto c = project(snapped.target);
            assert(std::abs(c.x-.5f)<1e-4f && std::abs(c.y-.295f)<1e-4f);
        }
        const auto inPipe = [&](float l, float t, float r, float b) {
            const float start = g.fullShell ? float(g.barrelOuterRadius+38.)*.01f : 1.06f;
            const float len = float(g.pipeTotalMm)*.01f;
            const float y = float(g.portBottomY+g.exhaustRoofY)*.005f;
            for (int i=0;i<config.cylinders;++i) {
                const float k = i - (config.cylinders-1)*.5f;
                const float z = k*float(g.inlinePitchMm)*.01f;
                const float fan = Radians(k*4.5f);
                for (float d : {0.f,len}) {
                    const auto xy = project(offset+Vec3{start+d*std::cos(fan),y,z+d*std::sin(fan)});
                    assert(xy.x>l && xy.x<1-r && xy.y>t && xy.y<1-b);
                }
            }
        };
        inPipe(.03f,.06f,.03f,.47f);
        const auto narrow = camera.Distance();
        scene.SetViewSize(700,360);
        scene.SetViewportInsets(.06f,.03f,.41f,.06f);
        inPipe(.06f,.03f,.41f,.06f);
        assert(camera.Distance()<narrow);
        scene.SetViewSize(w,h);
        scene.SetViewportInsets(.02f,.04f,.34f,.11f);
        scene.BenchFocus(16,false);
        const auto piston = camera.CurrentView();
        command(R"({"op":"practice"})");
        scene.RefreshFraming();
        scene.PrepareFrame(.5f);
        assert(sameView(piston)); // no telemetry/field tracking
        scene.BenchFocus(16,false);
        assert(core.Capture().geometry.bore==54.50 && std::abs(camera.Target().z-offset.z)<1e-4);
        command(R"({"op":"cancel"})");
        scene.BenchFocus(16,false);
        assert(sameView(piston));
        scene.SetFocusCylinder(config.cylinders-1);
        assert(std::abs(camera.Target().z-piston.target.z-(config.cylinders-1)*g.inlinePitchMm*.01)<1e-4);
        // A rebore keeps the old rings: the slots still carry the previous
        // engine's fitted bore, so the custom build's mismatch would widen the
        // effective gap by pi * (90 - 54) mm. Fit a matched set first so the
        // macro gap framing below exercises a realistic end gap.
        core.SetAssemblyJson("{\"ringNominalBoreMm\":" + std::to_string(config.bore) + "}");
        command(R"({"op":"beginRepair"})");
        scene.BenchFocus(4,false);
        const auto ports = camera.Target();
        command(R"({"op":"stage","stage":1})");
        command(R"({"op":"stage","stage":2})");
        scene.BenchFocus(4,false);
        assert(std::abs(camera.Target().y-ports.y-(g.crownY-43.+16.)*.01)<1e-4);
        command(R"({"op":"stage","stage":3})");
        const auto f = core.Capture();
        assert(f.benchStage==3);
        auto poses = PositionMechanism2T(f.cylinders==1 ? f.angle : f.localAngle[f.focusCylinder],
                                         f.telemetry,false,0,f.geometry);
        OffsetMechanism2T(poses,(f.focusCylinder-(f.cylinders-1)*.5f)*float(g.inlinePitchMm*.01));
        for (int part=10;part<=20;++part) {
            scene.BenchFocus(part,false);
            const auto box = GltfModel::WorkbenchBounds(f.geometry,f.benchSpec,f.benchStage,
                                                        f.focusCylinder,part,poses.data());
            for (float x : {box.min.x,box.max.x}) for (float y : {box.min.y,box.max.y})
                for (float z : {box.min.z,box.max.z}) {
                    const auto p = project(offset+Vec3{x,y,z});
                    assert(p.x>.02f && p.x<.66f && p.y>.04f && p.y<.89f);
                }
            if (part==Fasteners2) {
                // Every nut shares the fasteners part id: the whole set lights.
                const auto base = capture(scene,nullptr,"");
                scene.SetSelection(Fasteners2,f.focusCylinder,0);
                assert(changed(base,capture(scene,nullptr,""))>0);
                scene.SetSelection(-1,0,0);
                assert(capture(scene,nullptr,"")==base);
            }
            if (part==18) {
                assert(camera.Distance()<.7f);
                const auto gapBase = capture(scene,dir,"bench_gap_"+std::to_string(f.cylinders));
                bool picked = false;
                for (float x : {.34f,.29f,.39f,.24f,.44f}) for (float y : {.465f,.425f,.505f})
                    picked |= scene.PickPart(x,y)==100*(f.focusCylinder+1)+part;
                assert(picked);
                // The dimension lands between the two filed end faces.
                const unsigned ringGroup = (1u<<TopRing2)|(1u<<SecondRing2);
                scene.SetSelection(TopRing2,f.focusCylinder,ringGroup);
                const auto anchors = scene.ProjectPartAnchors();
                assert(anchors.selectedPart==TopRing2 && anchors.selectedCylinder==f.focusCylinder);
                assert(anchors.groupMask==ringGroup);
                assert(anchors.dimValid);
                const double gapMm = f.benchSpec.topEnd.EffectiveColdEndGapMm(f.geometry.bore);
                assert(std::abs(anchors.dimValueMm-gapMm)<1e-3);
                for (int k=0;k<4;++k) assert(anchors.dim[k]>.02f && anchors.dim[k]<.98f);
                assert(std::hypot(anchors.dim[0]-anchors.dim[2],anchors.dim[1]-anchors.dim[3])>1e-4f);
                Vec3 ea{}, eb{};
                assert(core.RingGapEndpoints(f.focusCylinder,ea,eb));
                const float bankZ = f.cylinders>1
                    ? (f.focusCylinder-(f.cylinders-1)*.5f)*float(f.geometry.inlinePitchMm*.01) : 0.f;
                const Vec3 place{offset.x,0,bankZ+offset.z};
                const auto pa = project(ea+place), pb = project(eb+place);
                assert(std::abs(pa.x-anchors.dim[0])<1e-4f && std::abs(pa.y-anchors.dim[1])<1e-4f);
                assert(std::abs(pb.x-anchors.dim[2])<1e-4f && std::abs(pb.y-anchors.dim[3])<1e-4f);
                // The highlight renders on the ring; clearing restores the frame.
                const auto gapLit = capture(scene,dir,"bench_gap_selected_"+std::to_string(f.cylinders));
                assert(changed(gapBase,gapLit)>0);
                // Both endpoints must be on-screen for a valid dimension.
                scene.MoveAssemblyByScreenDelta(4000.f,0.f);
                assert(!scene.ProjectPartAnchors().dimValid);
                core.SetPlaneOffset(offset.x,offset.z);
                assert(scene.ProjectPartAnchors().dimValid);
                scene.SetSelection(-1,0,0);
                const auto cleared = scene.ProjectPartAnchors();
                assert(cleared.selectedPart==-1 && !cleared.dimValid && cleared.dimValueMm==0);
                assert(capture(scene,nullptr,"")==gapBase);
                // Non-ring selections never emit a dimension.
                scene.SetSelection(PistonBody2,f.focusCylinder,0);
                assert(!scene.ProjectPartAnchors().dimValid);
                scene.SetSelection(-1,0,0);
                scene.Zoom(5.f);
                assert(camera.Distance()<.05f); // inside the old near plane
                project(camera.Target());
            }
        }
        command(R"({"op":"cancel"})");
        // Rings back in the bore: no dimension outside the repair macro.
        scene.SetSelection(TopRing2,f.focusCylinder,0);
        assert(!scene.ProjectPartAnchors().dimValid);
        scene.SetSelection(-1,0,0);
        scene.BenchFocus(-2,false);
        assert(sameView(manual));
    }
    command(R"({"op":"exit"})");
    scene.SetSelection(TopRing2,0,0);
    assert(!scene.ProjectPartAnchors().dimValid);
    scene.SetSelection(-1,0,0);
    scene.SetViewportInsets(0,0,0,0);
    scene.SetResolutionScaleLocked(false);
    core.SetConfig(original);
    core.SetPlaneOffset(0,0);
    core.ResetCold();
    scene.ResetCamera();
}

void checkMultiCylinder(SceneRenderer& scene, const char* dir) {
    auto& core = scene.Core();
    assert(scene.SetEngine(1));
    core.SetTune({});
    core.SetFault(0);
    {
        EngineConfig clamped = stockCylinders(9);
        core.SetConfig(clamped);
        assert(core.CylinderCount() == 5);
        clamped.cylinders = 0;
        core.SetConfig(clamped);
        assert(core.CylinderCount() == 1);
    }

    // Paired manual crank: one shaft, even 360/N phases, geometry only.
    core.SetConfig(stockCylinders(2));
    assert(core.CylinderCount() == 2 && core.FocusCylinder() == 0);
    assert(!core.Config().IsStock());
    core.ResetCold();
    core.SetIdle(true, .5);
    core.SetRpm(1200);
    int warm = 0;
    while (core.State() != RunState::Running && warm < 40000) {
        core.Update(.0005f);
        ++warm;
    }
    assert(core.State() == RunState::Running);
    for (int i = 0; i < 400; ++i) core.Update(.0005f);
    const float preAngle = core.AngleDegrees();
    const float preOmega = core.Omega();
    const auto pre = core.Telemetry();
    const auto preD0 = core.DisplayAt(0), preD1 = core.DisplayAt(1);
    core.SetCylinderAngleDegrees(1, 78);
    assert(core.FocusCylinder() == 0);
    assert(std::abs(core.AngleDegrees() - preAngle) < 1e-3f);
    assert(std::abs(core.Omega() - preOmega) < 1e-6f);
    core.SetPaused(true);
    core.SetCylinderAngleDegrees(0, 78);
    assert(core.Paused() && core.FocusCylinder() == 0);
    assert(std::abs(core.CylinderAngleDegrees(0) - 78.f) < 1e-3f);
    assert(std::abs(core.CylinderAngleDegrees(1) - 258.f) < 1e-3f);
    const auto frame78 = core.Capture();
    assert(frame78.cylinders == 2 && frame78.focusCylinder == 0 && !frame78.gas);
    assert(std::abs(frame78.angle - Radians(78)) < 1e-4f);
    assert(std::abs(frame78.localAngle[0] - Radians(78)) < 1e-4f);
    assert(std::abs(frame78.localAngle[1] - Radians(258)) < 1e-4f);
    assert(std::abs(frame78.cylinderDisplay[0].angleDeg - 78.0) < 1e-3);
    assert(std::abs(frame78.cylinderDisplay[1].angleDeg - 258.0) < 1e-3);
    for (int i = 0; i < 2; ++i) {
        const auto& d = frame78.cylinderDisplay[i];
        assert(d.reedMm == 0 && d.reedFlow == 0 && d.transferFlow == 0 && d.exhaustFlow == 0);
        assert(d.spark == 0 && d.burn == 0 && d.burnProgress == 0);
        assert(std::abs(d.volumeCc - 1e6 * core.Geometry().Volume(frame78.localAngle[i])) < 1e-3);
    }
    const auto preview = core.Telemetry();
    assert(preview.pressureBar == pre.pressureBar && preview.temperatureK == pre.temperatureK);
    assert(preview.reedMm == 0 && preview.reedFlow == 0 && preview.transferFlow == 0 && preview.exhaustFlow == 0);
    assert(preview.spark == 0 && preview.burn == 0 && preview.burnProgress == 0);
    assert(std::abs(preview.volumeCc - frame78.cylinderDisplay[0].volumeCc) < 1e-6);
    // The selected cylinder at the same shaft angle is C2 at 258 degrees.
    core.SetCylinderAngleDegrees(1, 78);
    assert(core.FocusCylinder() == 1 && core.Paused());
    assert(std::abs(core.AngleDegrees() - 258.f) < 1e-3f);
    assert(std::abs(core.CylinderAngleDegrees(1) - 78.f) < 1e-3f);
    assert(std::abs(core.CylinderAngleDegrees(0) - 258.f) < 1e-3f);
    const auto frameFocus = core.Capture();
    assert(frameFocus.focusCylinder == 1);
    assert(std::abs(frameFocus.localAngle[1] - Radians(78)) < 1e-4f);
    assert(std::abs(frameFocus.localAngle[0] - Radians(258)) < 1e-4f);
    assert(std::abs(core.Telemetry().volumeCc - frameFocus.cylinderDisplay[1].volumeCc) < 1e-6);
    // Resuming restores the real shaft and thermodynamic state.
    core.SetPaused(false);
    assert(!core.Paused());
    core.SetFocusCylinder(0);
    assert(std::abs(core.AngleDegrees() - preAngle) < 1e-3f);
    assert(std::abs(core.Omega() - preOmega) < 1e-6f);
    assert(core.State() == RunState::Running);
    const auto resumed = core.Telemetry();
    assert(resumed.pressureBar == pre.pressureBar && resumed.caseBar == pre.caseBar);
    assert(resumed.volumeCc == pre.volumeCc && resumed.temperatureK == pre.temperatureK);
    assert(resumed.fires == pre.fires && resumed.misses == pre.misses);
    assert(resumed.meanRpm == pre.meanRpm && resumed.torqueNm == pre.torqueNm);
    const auto backD0 = core.DisplayAt(0), backD1 = core.DisplayAt(1);
    const auto sameDisplay = [](const CylinderDisplay& a, const CylinderDisplay& b) {
        return a.angleDeg == b.angleDeg && a.pressureBar == b.pressureBar &&
               a.caseBar == b.caseBar && a.temperatureK == b.temperatureK &&
               a.volumeCc == b.volumeCc && a.caseCc == b.caseCc &&
               a.reedMm == b.reedMm && a.reedFlow == b.reedFlow &&
               a.transferFlow == b.transferFlow && a.exhaustFlow == b.exhaustFlow &&
               a.spark == b.spark && a.burn == b.burn && a.burnProgress == b.burnProgress;
    };
    assert(sameDisplay(backD0, preD0) && sameDisplay(backD1, preD1));
    core.ResetCold();

    // Focus switching is strictly an inspection choice.
    struct FocusSnapshot {
        int state, fires, misses;
        float angle, omega;
        double meanRpm, torque, power, bmep, ve, fuel, egt, lambda;
        std::array<double, 145> trace{};
        std::array<std::array<double, 13>, 5> display{};
        std::array<std::array<double, 5>, 5> health{};
        std::array<int, 5> knocks{};
    };
    const auto runFocus = [&](bool switchFocus) {
        core.SetConfig(stockCylinders(5));
        core.Rebuild();
        core.SetIdle(true, .5);
        core.SetFocusCylinder(0);
        core.SetRpm(1200);
        for (int i = 0; i < 8000; ++i) {
            if (switchFocus && i % 137 == 0) core.SetFocusCylinder((i / 137) % 5);
            core.Update(.0005f);
        }
        core.SetFocusCylinder(0);
        FocusSnapshot s;
        const auto t = core.Telemetry();
        s.state = static_cast<int>(core.State());
        s.fires = t.fires;
        s.misses = t.misses;
        s.angle = core.AngleDegrees();
        s.omega = core.Omega();
        s.meanRpm = t.meanRpm;
        s.torque = t.torqueNm;
        s.power = t.powerKw;
        s.bmep = t.bmepBar;
        s.ve = t.vePct;
        s.fuel = t.fuelGph;
        s.egt = t.egtK;
        s.lambda = t.lambda;
        s.trace = t.pressureTrace;
        for (int i = 0; i < 5; ++i) {
            const auto d = core.DisplayAt(i);
            s.display[i] = {d.angleDeg, d.pressureBar, d.caseBar, d.temperatureK,
                            d.volumeCc, d.caseCc, d.reedMm, d.reedFlow,
                            d.transferFlow, d.exhaustFlow, d.spark, d.burn, d.burnProgress};
            const auto h = core.HealthAt(i);
            s.health[i] = {h.wear, h.fouling, h.knockDamage, h.overRevDamage, h.heatDamage};
            s.knocks[i] = h.knocks;
        }
        return s;
    };
    const auto refFocus = runFocus(false);
    const auto mixedFocus = runFocus(true);
    assert(refFocus.state == static_cast<int>(RunState::Running));
    assert(refFocus.angle == mixedFocus.angle && refFocus.omega == mixedFocus.omega);
    assert(refFocus.state == mixedFocus.state && refFocus.fires == mixedFocus.fires);
    assert(refFocus.misses == mixedFocus.misses && refFocus.meanRpm == mixedFocus.meanRpm);
    assert(refFocus.torque == mixedFocus.torque && refFocus.power == mixedFocus.power);
    assert(refFocus.bmep == mixedFocus.bmep && refFocus.ve == mixedFocus.ve);
    assert(refFocus.fuel == mixedFocus.fuel && refFocus.egt == mixedFocus.egt);
    assert(refFocus.lambda == mixedFocus.lambda && refFocus.trace == mixedFocus.trace);
    assert(refFocus.display == mixedFocus.display && refFocus.health == mixedFocus.health);
    assert(refFocus.knocks == mixedFocus.knocks);
    std::printf("Multi focus: 5 cylinders, 8000 ticks, shaft %.2f deg, fires %d identical\n",
                refFocus.angle, refFocus.fires);

    // Per-cylinder health survives count changes, resets and engine switches;
    // only an explicit Rebuild clears one engine's slots.
    const auto setHealth = [&](int slot) {
        core.SetCylinderHealth(slot, .05 * (slot + 1), .02 * (slot + 1), slot + 1,
                               .011 * (slot + 1), .013 * (slot + 1), .017 * (slot + 1));
    };
    const auto expectHealth = [&](int slots) {
        for (int i = 0; i < slots; ++i) {
            const auto h = core.HealthAt(i);
            assert(std::abs(h.wear - .05 * (i + 1)) < 1e-9);
            assert(std::abs(h.fouling - .02 * (i + 1)) < 1e-9);
            assert(h.knocks == i + 1);
            assert(std::abs(h.knockDamage - .011 * (i + 1)) < 1e-9);
            assert(std::abs(h.overRevDamage - .013 * (i + 1)) < 1e-9);
            assert(std::abs(h.heatDamage - .017 * (i + 1)) < 1e-9);
        }
    };
    const auto expectClean = [&](int slots) {
        for (int i = 0; i < slots; ++i) {
            const auto h = core.HealthAt(i);
            assert(h.wear == 0 && h.fouling == 0 && h.knockDamage == 0 &&
                   h.overRevDamage == 0 && h.heatDamage == 0 && h.knocks == 0);
        }
    };
    core.SetConfig(stockCylinders(5));
    for (int i = 0; i < 5; ++i) setHealth(i);
    core.SetCylinderHealth(-1, .9, .9, 9, .9, .9, .9);
    core.SetCylinderHealth(5, .9, .9, 9, .9, .9, .9);
    expectHealth(5);
    core.SetFocusCylinder(3);
    core.SetConfig(stockCylinders(3));
    assert(core.CylinderCount() == 3 && core.FocusCylinder() == 2);
    expectHealth(3);
    core.SetConfig(stockCylinders(5));
    expectHealth(5);
    assert(core.FocusCylinder() == 2);
    core.SetFocusCylinder(4);
    core.SetFault(2);
    EngineConfig custom{52, 52, 104, 11, 100, 124, 4, 5};
    core.SetConfig(custom);
    assert(core.Config() == custom && core.FocusCylinder() == 4);
    assert(core.Telemetry().fault == 2);
    expectHealth(5);
    // A known real-world twin builds a full shell at the widened module pitch.
    EngineConfig tzmTwin{59, 54, 110, 9.5, 95, 118, 4.5, 2};
    core.SetConfig(tzmTwin);
    assert(core.Config() == tzmTwin && core.CylinderCount() == 2);
    assert(MakeGeometry2T(tzmTwin).fullShell);
    assert(std::abs(core.Geometry().inlinePitchMm - 107.0) < 1e-9);
    core.ResetCold();
    scene.ResetCamera();
    scene.FrameModel();
    capture(scene, dir, "multi_tzm_twin_cut");
    core.SetAssembled(true);
    capture(scene, dir, "multi_tzm_twin_closed");
    core.SetAssembled(false);
    scene.SetCameraPreset(5);
    const auto twinPipe = capture(scene, dir, "multi_tzm_twin_camera5");
    core.SetPartVisible(5, false);
    const auto twinPipeHidden = capture(scene, dir, "multi_tzm_twin_camera5_hideports");
    assert(changed(twinPipe, twinPipeHidden) > w * h / 100);
    core.SetPartVisible(5, true);
    scene.SetCameraPreset(1);
    core.SetPaused(true);
    core.SetCylinderAngleDegrees(1, 90);
    const auto twinFocus1 = capture(scene, dir, "multi_tzm_twin_focus1");
    scene.SetFocusCylinder(0);
    const auto twinFocus0 = capture(scene, dir, "multi_tzm_twin_focus0");
    assert(changed(twinFocus1, twinFocus0) > w * h / 100);
    core.SetPaused(false);
    scene.SetCameraPreset(0);
    core.SetConfig(custom);
    expectHealth(5);
    const auto customTelemetry = core.Telemetry();
    assert(customTelemetry.cylinders == 5 && customTelemetry.configCustom);
    assert(std::abs(customTelemetry.boreMm - 52) < 1e-9);
    assert(std::abs(customTelemetry.strokeMm - 52) < 1e-9);
    assert(std::abs(customTelemetry.rodMm - 104) < 1e-9);
    assert(std::abs(customTelemetry.exhaustTiming - 100) < 1e-9);
    assert(std::abs(customTelemetry.transferTiming - 124) < 1e-9);
    assert(std::abs(core.TotalDisplacementCc() - 5 * core.Geometry().displacementCc) < 1e-9);
    assert(std::abs(core.Geometry().displacementCc - 3.14159265358979323846 * 26 * 26 * 52 / 1000.0) < 1e-9);
    core.SetFault(0);
    core.ResetCold();
    expectHealth(5);
    assert(core.Telemetry().fault == 0);
    core.SetConfig(stockCylinders(5));
    expectHealth(5);

    core.SetConfig(stockCylinders(3));
    core.Rebuild();
    core.SetConfig(stockCylinders(5));
    expectClean(5);

    core.SetConfig(stockCylinders(5));
    for (int i = 0; i < 5; ++i) setHealth(i);
    assert(scene.SetEngine(0));
    assert(!core.Assembled() && core.CylinderCount() == 1);
    core.Rebuild();
    core.SetHealth(.2, .1, 1, .02, .03, .04);
    assert(std::abs(core.HealthAt(0).wear - .2) < 1e-9);
    assert(scene.SetEngine(1));
    assert(core.CylinderCount() == 5 && core.Config() == stockCylinders(5));
    expectHealth(5);
    assert(scene.SetEngine(0));
    assert(std::abs(core.HealthAt(0).wear - .2) < 1e-9);
    assert(std::abs(core.HealthAt(0).heatDamage - .04) < 1e-9);
    core.Rebuild();
    expectClean(1);
    core.SetPaused(true);
    core.SetCylinderAngleDegrees(0, 90);
    assert(core.EngineId() == 0 && std::abs(core.AngleDegrees()) < 1e-6f);
    assert(scene.SetEngine(1));
    expectHealth(5);
    core.Rebuild();
    expectClean(5);
    assert(core.CylinderCount() == 5 && core.Config() == stockCylinders(5));
    // Legacy health applies to every active cylinder.
    core.SetHealth(.07, .03, 4, .02, .01, .02);
    for (int i = 0; i < 5; ++i) {
        const auto h = core.HealthAt(i);
        assert(std::abs(h.wear - .07) < 1e-9 && std::abs(h.fouling - .03) < 1e-9 && h.knocks == 4);
    }
    core.Rebuild();

    // A five-cylinder pull is unaffected by captures, focus, offsets, layer
    // switches and render stalls; only rendering state moves.
    struct PullSnapshot {
        int status, count;
        double elapsed, pressure, head, wear, angle, omega;
        std::vector<double> samples;
        std::array<std::array<double, 13>, 5> display{};
    };
    const auto runPull = [&](bool interleave) {
        core.SetConfig(stockCylinders(5));
        core.Rebuild();
        core.SetFocusCylinder(0);
        core.SetPlaneOffset(0, 0);
        core.SetTimeScale(1);
        scene.SetResolutionScaleLocked(false);
        core.SetPull(true, 2);
        SimulationClock pacing;
        SimulationClock::Time now{};
        pacing.Sync(now, 1);
        int count = 0;
        for (int ms = 0; ms < 9000;) {
            const int dt = std::min(9000 - ms, interleave ? (ms % 2 ? 329 : 17) : 4);
            pacing.Sync(now += std::chrono::milliseconds(dt), 1);
            while (int n = pacing.TakeBatch()) {
                core.AdvanceSimulation(n * kAudioTickSeconds);
                count += n;
            }
            ms += dt;
            if (interleave) {
                scene.PrepareFrame(dt * .001f, ms % 3 == 0 ? 3 : -1, -1, pacing.Limited());
                core.SetPlaneOffset(std::sin(ms * .01f), std::cos(ms * .013f));
                core.SetFocusCylinder((ms / 100) % 5);
                core.SetPartVisible(6, (ms / 100) % 2 == 0);
                const auto frame = scene.Capture();
                assert(frame.engine.cylinders == 5 && frame.engine.cylinderDisplay[0].volumeCc > 0);
                const auto angle = core.AngleDegrees();
                scene.Render(frame);
                assert(angle == core.AngleDegrees());
            }
        }
        core.SetFocusCylinder(0);
        core.SetPlaneOffset(0, 0);
        core.SetPartVisible(6, true);
        assert(glGetError() == GL_NO_ERROR && count == 18000);
        PullSnapshot s;
        const auto p = core.Pull();
        const auto tele = core.Telemetry();
        s.status = p.status;
        s.count = p.count;
        s.elapsed = p.elapsed;
        s.samples = p.samples;
        s.pressure = tele.pressureBar;
        s.head = tele.headTempK;
        s.wear = tele.wear;
        s.angle = core.AngleDegrees();
        s.omega = core.Omega();
        for (int i = 0; i < 5; ++i) {
            const auto d = core.DisplayAt(i);
            s.display[i] = {d.angleDeg, d.pressureBar, d.caseBar, d.temperatureK,
                            d.volumeCc, d.caseCc, d.reedMm, d.reedFlow,
                            d.transferFlow, d.exhaustFlow, d.spark, d.burn, d.burnProgress};
        }
        return s;
    };
    const auto cleanPull = runPull(false);
    const auto stalledPull = runPull(true);
    assert(cleanPull.status == DynoPull::Complete && stalledPull.status == DynoPull::Complete);
    assert(cleanPull.count > 0 && cleanPull.count == stalledPull.count);
    assert(cleanPull.elapsed == stalledPull.elapsed);
    assert(cleanPull.samples == stalledPull.samples);
    assert(cleanPull.pressure == stalledPull.pressure && cleanPull.head == stalledPull.head);
    assert(cleanPull.wear == stalledPull.wear && cleanPull.angle == stalledPull.angle);
    assert(cleanPull.omega == stalledPull.omega && cleanPull.display == stalledPull.display);
    std::printf("Multi pull: 5 cylinders, %d rows, %.4fs, identical across render stalls\n",
                stalledPull.count, stalledPull.elapsed);
    core.Rebuild();
    scene.SetResolutionScaleLocked(false);
    for (int i = 0; i < 1000; ++i) scene.PrepareFrame(1.f / 60);

    // Every count renders as one bank; focus reframes one module only and
    // callouts follow the same camera without changing engine state.
    core.SetConfig(EngineConfig{});
    core.ResetCold();
    scene.ResetCamera();
    scene.FrameModel();
    const auto singleCut = capture(scene, dir, "multi_single_ref");
    core.SetPaused(true);
    for (int n = 2; n <= 5; ++n) {
        core.SetConfig(stockCylinders(n));
        core.ResetCold();
        scene.ResetCamera();
        scene.FrameModel();
        const std::string tag = "multi_" + std::to_string(n);
        const auto cut = capture(scene, dir, tag + "_cut");
        assert(core.CylinderCount() == n && core.ProceduralGeometry());
        assert(changed(singleCut, cut) > w * h / 100);
        core.SetAssembled(true);
        const auto closed = capture(scene, dir, tag + "_assembled");
        assert(changed(cut, closed) > w * h / 100);
        const auto closedAnchors = scene.ProjectPartAnchors();
        assert(closedAnchors.mask == (1u << 3));
        core.SetAssembled(false);
        const auto openAnchors = scene.ProjectPartAnchors();
        assert(openAnchors.mask != 0 && (openAnchors.mask & (1u << 3)));
        for (int i = 0; i < 7; ++i) {
            if (!(openAnchors.mask & (1u << i))) continue;
            assert(openAnchors.coords[2 * i] > 0.02 && openAnchors.coords[2 * i] < 0.98);
            assert(openAnchors.coords[2 * i + 1] > 0.02 && openAnchors.coords[2 * i + 1] < 0.98);
        }
        scene.SetCameraPreset(1);
        scene.SetFocusCylinder(0);
        const auto focus0 = capture(scene, dir, tag + "_focus0");
        const auto anchors0 = scene.ProjectPartAnchors();
        assert(scene.CameraPreset() == 1 && core.FocusCylinder() == 0);
        scene.SetFocusCylinder(n - 1);
        assert(scene.CameraPreset() == 1 && core.FocusCylinder() == n - 1);
        const auto focusEnd = capture(scene, dir, tag + "_focus" + std::to_string(n - 1));
        assert(changed(focus0, focusEnd) > w * h / 100);
        const auto anchorsEnd = scene.ProjectPartAnchors();
        assert(anchors0.mask != 0 && anchorsEnd.mask != 0);
        for (int i = 0; i < 7; ++i) {
            if (anchorsEnd.mask & (1u << i)) {
                assert(anchorsEnd.coords[2 * i] > 0.02 && anchorsEnd.coords[2 * i] < 0.98);
                assert(anchorsEnd.coords[2 * i + 1] > 0.02 && anchorsEnd.coords[2 * i + 1] < 0.98);
            }
        }
        // The expansion-chamber preset frames every inline chamber.
        scene.SetCameraPreset(5);
        assert(scene.CameraPreset() == 5);
        const auto pipeView = capture(scene, dir, tag + "_camera5");
        core.SetPartVisible(5, false);
        const auto pipeHidden = capture(scene, dir, tag + "_camera5_hideports");
        assert(changed(pipeView, pipeHidden) > w * h / 100);
        core.SetPartVisible(5, true);
        // Whole-bank framing is independent of focus, so callouts move with it.
        scene.SetCameraPreset(0);
        scene.SetFocusCylinder(0);
        const auto span0 = scene.ProjectPartAnchors();
        scene.SetFocusCylinder(n - 1);
        const auto spanEnd = scene.ProjectPartAnchors();
        bool moved = false;
        for (int i = 0; i < 7; ++i) {
            if (!(span0.mask & spanEnd.mask & (1u << i))) continue;
            if (std::abs(span0.coords[2 * i] - spanEnd.coords[2 * i]) > 0.01 ||
                std::abs(span0.coords[2 * i + 1] - spanEnd.coords[2 * i + 1]) > 0.01) {
                moved = true;
            }
        }
        assert(moved);
        scene.SetCameraPreset(0);
        scene.SetFocusCylinder(0);
    }

    // Paused twin preview renders each phase without touching the solver.
    core.SetConfig(stockCylinders(2));
    core.ResetCold();
    core.SetPaused(true);
    core.SetCylinderAngleDegrees(1, 78);
    assert(std::abs(core.CylinderAngleDegrees(0) - 258.f) < 1e-3f);
    assert(std::abs(core.CylinderAngleDegrees(1) - 78.f) < 1e-3f);
    scene.ResetCamera();
    scene.FrameModel();
    capture(scene, dir, "multi_twin_78_cut");
    scene.SetCameraPreset(1);
    const auto sideC2 = capture(scene, dir, "multi_twin_78_c2");
    scene.SetFocusCylinder(0);
    assert(core.Paused() && core.FocusCylinder() == 0);
    assert(std::abs(core.CylinderAngleDegrees(0) - 258.f) < 1e-3f);
    const auto sideC1 = capture(scene, dir, "multi_twin_78_c1");
    assert(changed(sideC2, sideC1) > w * h / 100);
    core.SetAssembled(true);
    capture(scene, dir, "multi_twin_78_assembled");
    core.SetAssembled(false);
    core.SetPaused(false);
    core.SetFocusCylinder(0);

    // Measure five-cylinder frame cost on the current GL rasteriser.
    core.SetConfig(stockCylinders(5));
    core.ResetCold();
    scene.ResetCamera();
    scene.FrameModel();
    core.SetPaused(true);
    core.SetCylinderAngleDegrees(2, 144);
    const auto frame = scene.Capture();
    for (int i = 0; i < 3; ++i) {
        scene.Render(frame);
        glFinish();
    }
    using FrameClock = std::chrono::steady_clock;
    constexpr int kFrames = 60;
    const auto started = FrameClock::now();
    for (int i = 0; i < kFrames; ++i) {
        const auto f = scene.Capture();
        scene.Render(f);
        glFinish();
    }
    const double frameMs =
        std::chrono::duration<double, std::milli>(FrameClock::now() - started).count() / kFrames;
    std::printf("5-cylinder frame: %.2f ms/frame at %dx%d (%s)\n", frameMs,
                scene.RenderWidth(), scene.RenderHeight(),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    assert(std::isfinite(frameMs) && frameMs < 5000);
    core.SetPaused(false);
    core.ResetCold();

    // Restore the custom single build expected by the recreation pass.
    core.SetFault(0);
    core.SetTune({});
    core.Rebuild();
    for (int i = 0; i < 7; ++i) core.SetPartVisible(i, true);
    core.SetPlaneOffset(0, 0);
    core.SetFocusCylinder(0);
    scene.SetCameraPreset(0);
    const EngineConfig wide{58, 50, 104, 10, 96, 120, 4};
    core.SetConfig(wide);
    assert(core.Config() == wide);
}
} // namespace

int main(int argc,char** argv) {
    checkMechanism();
    checkMechanism2T();
    const char* dir=argc>1?argv[1]:nullptr;
    auto data=readAsset("assets/3d/cutaway.glb");
    auto data2=readAsset("assets/3d/cutaway_2t.glb");
    std::printf("Assets: four-stroke %zu bytes, two-stroke %zu bytes\n",data.size(),data2.size());
    auto d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(d,nullptr,nullptr));
    const EGLint config[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_DEPTH_SIZE,24,EGL_NONE};
    EGLConfig cfg;
    EGLint count=0;
    assert(eglChooseConfig(d,config,&cfg,1,&count) && count==1);
    const EGLint size[]={EGL_WIDTH,w,EGL_HEIGHT,h,EGL_NONE};
    const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    SceneRenderer scene;
    for(int pass=0;pass<2;++pass) {
        auto surface=eglCreatePbufferSurface(d,cfg,size);
        auto ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,version);
        assert(eglMakeCurrent(d,surface,surface,ctx));
        std::printf("Renderer: %s\n",glGetString(GL_RENDERER));
        scene.SetViewSize(w,h);
        scene.Initialize();
        auto& core=scene.Core();
        assert(!core.Available(0) && !core.Available(1));
        assert(core.LoadStaticAssembly(data.data(),data.size(),0));
        assert(core.LoadStaticAssembly(data2.data(),data2.size(),1));
        assert(core.Available(0) && core.Available(1) && core.AvailableMask()==3);
        assert(scene.SetEngine(0));
        scene.FrameModel();
        core.ResetCold();
        scene.ResetCamera();
        capture(scene,dir,"rest");
        if (!pass) {
            {
                EngineCore malformed;
                assert(!malformed.LoadStaticAssembly(data2.data(),data2.size(),0));
                assert(!malformed.Available(0) && malformed.AvailableMask()==0);
                assert(!malformed.LoadStaticAssembly(data.data(),data.size(),1));
                assert(!malformed.Available(1));
                assert(!malformed.LoadStaticAssembly(data.data(),data.size(),2));
                assert(!malformed.LoadStaticAssembly(data.data(),12,0));
                assert(!malformed.SetEngine(0) && !malformed.SetEngine(1));
            }
            core.SetRpm(1200);
            for (int i=0;i<4000;++i) core.Update(.0005f);
            for (int i=0;i<300 && core.Telemetry().burn<.8;++i) core.Update(.0005f);
            assert(core.Telemetry().burn>=.8);
            for (int i=0;i<5;++i) {
                scene.SetCameraPreset(i);
                assert(scene.CameraPreset()==i);
                capture(scene,dir,"camera"+std::to_string(i));
            }
            scene.SetCameraPreset(1);
            for (int i=0;i<300;++i) {
                core.Update(.0005f);
                if (core.Telemetry().spark>.6) {capture(scene,dir,"spark");break;}
            }
            for (int i=0;i<300;++i) {
                core.Update(.0005f);
                if (core.Telemetry().intakeMm>4.9) {capture(scene,dir,"intake");break;}
            }
            scene.ResetCamera();
            for (int i=0;i<7;++i) {
                core.SetPartVisible(i,false);
                assert(!core.PartVisible(i));
                capture(scene,dir,"hide"+std::to_string(i));
                core.SetPartVisible(i,true);
            }
            scene.Orbit(12,5);
            assert(scene.CameraPreset()==-1);
            scene.PrepareFrame(.06f);
            assert(scene.Quality()==0 && scene.RenderScale()==1);
            for(int i=0;i<40;++i) scene.PrepareFrame(.033f);
            assert(scene.Quality()==1 && scene.RenderScale()<1);
            capture(scene,dir,"conserve");
            for(int i=0;i<120;++i) scene.PrepareFrame(.033f);
            assert(scene.Quality()==2 && scene.RenderScale()==.5f);
            capture(scene,dir,"essential");
            scene.SetResolutionScaleLocked(true);
            for(int i=0;i<1000;++i) scene.PrepareFrame(1.f/60);
            assert(scene.RenderScale()==.5f);
            scene.SetResolutionScaleLocked(false);
            for(int i=0;i<1000;++i) scene.PrepareFrame(1.f/60);
            assert(scene.Quality()==0 && scene.RenderScale()==1);

            checkPreviewAndSwitching(scene);
            checkViews(scene,dir);
            runTwoStroke(scene,dir);
            checkCustomGeometry(scene,dir);
            checkMultiCylinder(scene,dir);
            checkBenchCamera(scene,dir);
        } else {
            assert(scene.SetEngine(1));
            assert(!core.Config().IsStock());
            core.ResetCold();
            scene.ResetCamera();
            scene.FrameModel();
            const auto customCut=capture(scene,dir,"2t_custom_recreated");
            assert(core.ProceduralGeometry() && core.ProceduralTriangles()>15000);
            core.SetAssembled(true);
            assert(changed(customCut,capture(scene,dir,"2t_custom_recreated_closed"))>w*h/100);
            core.SetAssembled(false);
            core.SetConfig(EngineConfig{});
            core.ResetCold();
            scene.FrameModel();
            const auto cut=capture(scene,dir,"2t_recreated");
            assert(!core.ProceduralGeometry());
            core.SetAssembled(true);
            assert(changed(cut,capture(scene,dir,"2t_closed_recreated"))>w*h/100);
            core.SetAssembled(false);
            {
                // A rebuilt GL context restores a five-cylinder procedural bank.
                const EngineConfig five = stockCylinders(5);
                core.SetConfig(five);
                core.ResetCold();
                scene.ResetCamera();
                scene.FrameModel();
                const auto multiCut = capture(scene,dir,"multi_recreated_cut");
                assert(core.CylinderCount() == 5 && core.ProceduralGeometry());
                core.SetAssembled(true);
                assert(changed(multiCut,capture(scene,dir,"multi_recreated_assembled"))>w*h/100);
                core.SetAssembled(false);
                core.SetConfig(EngineConfig{});
                core.ResetCold();
            }
            assert(scene.SetEngine(0));
            core.ResetCold();
            scene.FrameModel();
            capture(scene,dir,"rest_recreated");
            checkScheduler(scene);
        }
        scene.Destroy();
        assert(!core.Available(0) && !core.Available(1) && core.AvailableMask()==0);
        assert(glGetError()==GL_NO_ERROR);
        eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglDestroyContext(d,ctx);
        eglDestroySurface(d,surface);
    }
    eglTerminate(d);
    std::puts("Cutaway checks passed");
}
