// From project root (Linux with Mesa EGL):
// g++ -std=c++17 -O3 -Inative native/tests/cutaway_test.cpp native/engine/core/*.cpp -lEGL -lGLESv2 -o /tmp/cutaway-test
// EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 /tmp/cutaway-test [optional-existing-output-directory]
#include <EGL/egl.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/core/scene_renderer.h"

using namespace engine;
namespace {
constexpr int w=720, h=840;
Vec3 point(const Mat4& m, float x, float y) {
    return {x*m.data[0]+y*m.data[4]+m.data[12], x*m.data[1]+y*m.data[5]+m.data[13],0};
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

void capture(SceneRenderer& scene, const char* dir, const std::string& label) {
    scene.PrepareFrame(0);
    const int width=scene.RenderWidth(),height=scene.RenderHeight();
    scene.Render(0);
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
}
} // namespace

int main(int argc,char** argv) {
    checkMechanism();
    const char* dir=argc>1?argv[1]:nullptr;
    std::ifstream f("assets/3d/cutaway.glb",std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(f)),{});
    assert(!data.empty());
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
        assert(core.LoadStaticAssembly(data.data(),data.size()));
        scene.FrameModel();
        core.ResetCold();
        scene.ResetCamera();
        capture(scene,dir,"rest");
        if (!pass) {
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
        }
        scene.Destroy();
        assert(glGetError()==GL_NO_ERROR);
        eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglDestroyContext(d,ctx);
        eglDestroySurface(d,surface);
    }
    eglTerminate(d);
    std::puts("Cutaway checks passed");
}
