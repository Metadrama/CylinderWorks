// Linux: g++ -std=c++17 -O3 -Inative native/tests/teardown_test.cpp native/engine/core/{gltf_model,parametric_2t,shader_program}.cpp -lEGL -lGLESv2 -o /tmp/teardown-test
// EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 /tmp/teardown-test
#include <EGL/egl.h>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include "engine/core/gltf_model.h"

using namespace engine;
namespace {
constexpr int pixels = 321;
constexpr unsigned solids = 0x3f, piston = 1u << 2, housing = 1u << 3;
const Vec3 offset{.11f,0,-.23f};

// Measure actual vertices, not the spec in the mesh cache. The filed ends are
// parallel planes normal to the tangent; the mating half of the ring is ignored.
void checkDimensions(const Geometry2T& g, const EngineAssemblySpec& spec) {
    const auto meshes = BuildWorkbench2T(g,spec);
    std::array<bool,BaseGasket2+1> present{};
    for (const auto& b : meshes) {
        if (b.part < Head2) continue;
        present.at(b.part) = true;
        double lo = 1e3, hi = -1e3, radius = 0, halfGap = 1e3;
        const double a = TopEndLayout2T::GapAngle(b.part);
        for (const auto& v : b.vertices) {
            const double x = v.position[0]*1000., y = v.position[1]*1000., z = v.position[2]*1000.;
            assert(std::isfinite(x+y+z));
            radius = std::max(radius,std::hypot(x,z));
            lo = std::min(lo,y);
            hi = std::max(hi,y);
            if (x*std::cos(a)+z*std::sin(a)>0)
                halfGap = std::min(halfGap,std::abs(z*std::cos(a)-x*std::sin(a)));
        }
        if (b.part == TopRing2 || b.part == SecondRing2) {
            assert(std::abs(2*radius-g.bore)<1e-5);
            assert(std::abs(halfGap*2-spec.topEnd.EffectiveColdEndGapMm(g.bore))<1e-5);
            const double h = spec.topEnd.ringProfile == 1 ? .8 : spec.topEnd.ringProfile == 2 ? 1.2 : 1.;
            assert(std::abs(hi-lo-h)<3e-5);
        }
        if (b.part == PistonBody2) assert(std::abs(radius*2-g.bore+spec.topEnd.coldClearanceMm)<1e-5);
        if (b.part == HeadGasket2) assert(std::abs(hi-lo-spec.gaskets.headGasketMm)<3e-5);
        if (b.part == BaseGasket2) assert(std::abs(hi-lo-spec.gaskets.baseGasketMm)<3e-5);
        if (b.part == Liner2) assert(std::abs(hi-g.crownY-spec.gaskets.BaseDeltaMm())<3e-5);
    }
    for (int id=Head2; id<=BaseGasket2; ++id)
        assert(present[id] == !((id == SecondRing2 && spec.topEnd.ringCount == 1) ||
                                (id == HeadGasket2 && spec.gaskets.headGasketMm == 0)));
}

Vec3 center(const GltfModel::Bounds& b) { return (b.min+b.max)*.5f; }

void checkStages(GltfModel& model, EngineConfig cfg, EngineAssemblySpec spec) {
    const auto g = MakeGeometry2T(cfg,spec.gaskets.BaseDeltaMm(),spec.gaskets.HeadDeltaMm());
    checkDimensions(g,spec);
    model.SetCustomGeometry(&g,!g.IsStock());
    const int before = model.ProceduralTriangles();
    const auto poses = PositionMechanism2T(0,{},false,0,g);
    const auto front = [&](float x,float y,unsigned mask=solids,bool closed=false,float clip=2.f) {
        return model.Pick(offset+Vec3{x,y,1},{0,0,-1},offset,poses.data(),Joint2TCount,mask,closed,clip);
    };
    const float deck = float((g.crownY+spec.gaskets.BaseDeltaMm())*.01);
    const float crown = float(g.crownY*.01);
    const float base = float((g.crankcaseRadius+1)*.01);
    const float pin = float(g.pinY*.01);
    const float r = float(g.bore*.005);
    assert(front(0,crown-.035f,piston)==2);
    model.SetWorkbench(g,spec,0,0,0);
    const int uploaded = model.ProceduralTriangles();
    assert(uploaded>before);
    assert(front(0,crown-.035f)==118);
    assert(front(0,crown-.075f)==119);
    assert(front(0,crown-.035f,solids,true)==114);
    // Cut away the front liner and piston. The back groove root sits
    // inside the back ring, so it is the first remaining face here.
    assert(front(0,crown-.035f,solids,true,-.01f)==116);
    assert(front(0,crown-.035f,solids,false,-.8f)==-1);
    assert(front(0,crown-.01f)==116);
    assert(front(.075f,pin)==117);
    assert(front(0,deck+.48f)==111);
    assert(front(.2f,deck+.15f,housing,true)==110);
    assert(front(0,deck+.0025f,housing,true)==113);
    assert(front(0,base+.0025f,housing,true)==120);
    assert(front(r+.01f,deck-.01f,housing)==115);
    assert(front(0,crown-.035f,housing)==115);
    assert(front(0,crown-.035f,0)==-1);
    const float stud = (r+.1f)/std::sqrt(2.f);
    assert(front(stud,deck+.30f,housing,true)==112);
    for (int stage : {1,2,3,4,2,1,0}) {
        model.SetWorkbench(g,spec,stage,0,.5);
        assert(model.ProceduralTriangles()==uploaded);
        const auto bounds = [&](int id) { return GltfModel::WorkbenchBounds(g,spec,stage,0,id,poses.data()); };
        const auto head = bounds(Head2), barrel = bounds(Barrel2), gasket = bounds(HeadGasket2);
        const auto stack = bounds(-1);
        assert(stack.max.y>=bounds(Plug2).max.y && stack.min.y<=bounds(PistonBody2).min.y);
        assert(front(0,center(gasket).y,housing,true)==113);
        assert(front(.2f,center(head).y,housing,true)==110);
        assert(front(r*.7f,center(barrel).y,housing,true)==114);
        if (stage>0) {
            assert(gasket.min.y>barrel.max.y && head.min.y>gasket.max.y);
            assert(front(0,deck+.15f,housing,true)==-1);
        }
        if (stage>=2) {
            assert(bounds(Liner2).min.y>crown);
            assert(front(0,crown-.035f,solids,true)==(stage>=3 ? 116 : 118));
            assert(front(0,crown-.035f,housing,true)==-1);
        }
        // Gap dimension endpoints exist only once the rings are squared up in
        // the removed liner; a single-ring pack dimensions the top ring.
        Vec3 ea{}, eb{};
        if (stage >= 3) {
            model.SetSelection(TopRing2,0,0);
            assert(model.RingGapEndpoints(0,ea,eb));
            assert(std::isfinite(ea.x+ea.y+ea.z+eb.x+eb.y+eb.z));
            model.SetSelection(SecondRing2,0,0);
            Vec3 ec{}, ed{};
            assert(model.RingGapEndpoints(0,ec,ed));
            if (spec.topEnd.ringCount == 1)
                assert(Length(ea-ec)<1e-6f && Length(eb-ed)<1e-6f);
            else
                assert(Length(ea-ec)>1e-4f);
            model.SetSelection(-1,0,0);
        } else {
            assert(!model.RingGapEndpoints(0,ea,eb));
        }
    }
    model.SetWorkbench(g,spec,-1,0,0);
    assert(model.ProceduralTriangles()==before && front(0,crown-.035f,piston)==2);
}

void checkGap(GltfModel& model, int count) {
    EngineConfig cfg;
    cfg.cylinders = count;
    cfg.bore = 54.5;
    EngineAssemblySpec spec;
    spec.topEnd.ringNominalBoreMm = 54.;
    spec.gaskets.baseGasketMm = .83;
    const auto g = MakeGeometry2T(cfg,spec.gaskets.BaseDeltaMm());
    checkDimensions(g,spec);
    model.SetCustomGeometry(&g,true,count);
    const int slot = count/2;
    std::array<Pose,5*Joint2TCount> poses;
    GltfModel::InlineDrawInfo info[5];
    for (int i=0; i<count; ++i) {
        auto module = PositionMechanism2T(Radians(117.f+i*34),{},false,0,g);
        info[i].z = float((i-(count-1)*.5)*g.inlinePitchMm*.01);
        OffsetMechanism2T(module,info[i].z);
        std::copy(module.begin(),module.end(),poses.begin()+i*Joint2TCount);
    }
    const auto pick = [&](Vec3 p, Vec3 dir, unsigned mask, bool closed, float clip=2.f) {
        return count == 1 ? model.Pick(p+offset,dir,offset,poses.data(),Joint2TCount,mask,closed,clip) :
            model.PickInline(p+offset,dir,offset,poses.data(),count,mask,closed,clip);
    };
    for (int id : {TopRing2,SecondRing2}) {
        spec.topEnd.ringNominalBoreMm = 54.;
        for (int stage : {3,4}) {
            if (stage==4) spec.topEnd.ringNominalBoreMm = cfg.bore;
            model.SetWorkbench(g,spec,stage,slot,0);
            const auto b = GltfModel::WorkbenchBounds(g,spec,stage,slot,id,poses.data()+slot*Joint2TCount);
            const Vec3 target = center(b);
            const float yaw = Radians(b.yaw), pitch = Radians(b.pitch);
            const Vec3 out{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
            const Vec3 right{std::cos(yaw),0,-std::sin(yaw)};
            const Vec3 eye = target+out*.12f;
            const int module = (slot+1)*100;
            assert(std::abs(target.z-info[slot].z)<g.bore*.005);
            for (bool closed : {false,true}) {
                assert(pick(eye,out*-1,solids,closed)==module+Liner2);
                assert(pick(eye,out*-1,piston,closed)==-1);
                for (float sign : {-1.f,1.f}) {
                    const Vec3 dir = Normalize(target+right*(sign*.014f)-eye);
                    assert(pick(eye,dir,solids,closed)==module+id);
                    assert(pick(eye,dir,piston,closed,target.z-.04f)==-1);
                    const Vec3 test = Normalize(target+right*(sign*.005f)-eye);
                    assert(pick(eye,test,piston,closed)==(stage==3 ? -1 : module+id));
                }
            }
            // Render just the moving group. At this magnification one pixel is
            // ~0.025 mm. Compare a point 0.5 mm off centre with the same pick ray.
            const auto pixel = [&](float clip,int x) {
                glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                const auto vp = Multiply(Perspective(Radians(36),1,.001f,20),LookAt(eye+offset,target+offset,{0,1,0}));
                if (count==1) model.Draw(vp,offset,eye+offset,poses.data(),Joint2TCount,piston,2,0,293,true,clip);
                else model.DrawInline(vp,offset,eye+offset,poses.data(),count,info,piston,2,0,true,clip);
                unsigned char rgba[4]{};
                glReadPixels(pixels/2+x,pixels/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
                assert(glGetError()==GL_NO_ERROR);
                return rgba[0]+rgba[1]+rgba[2];
            };
            assert(pixel(2,0)==0);
            assert((pixel(2,20)>0)==(stage==4));
            const int clean = pixel(2,55);
            assert(clean>0 && pixel(target.z-.04f,55)==0);
            model.SetWorkbench(g,spec,stage,slot,1);
            assert(pixel(2,55)<clean);

            // Selection highlight: the exact ring lights up, clearing restores
            // the frame byte for byte, group siblings glow fainter, and the
            // wrong cylinder leaves every module unlit.
            const auto render = [&]() {
                glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                const auto vp = Multiply(Perspective(Radians(36),1,.001f,20),
                                         LookAt(eye+offset,target+offset,{0,1,0}));
                if (count==1) model.Draw(vp,offset,eye+offset,poses.data(),Joint2TCount,piston,2,0,293,true,2.f);
                else model.DrawInline(vp,offset,eye+offset,poses.data(),count,info,piston,2,0,true,2.f);
                std::vector<unsigned char> px(pixels*pixels*4);
                glReadPixels(0,0,pixels,pixels,GL_RGBA,GL_UNSIGNED_BYTE,px.data());
                assert(glGetError()==GL_NO_ERROR);
                return px;
            };
            const auto diff = [](const std::vector<unsigned char>& a, const std::vector<unsigned char>& b,
                                 int threshold=30) {
                int n = 0;
                for (size_t i=0; i<a.size(); i+=4)
                    if (std::abs(a[i]-b[i])+std::abs(a[i+1]-b[i+1])+std::abs(a[i+2]-b[i+2])>threshold) ++n;
                return n;
            };
            model.SetWorkbench(g,spec,stage,slot,0);
            model.SetSelection(-1,0,0);
            const auto base = render();
            model.SetSelection(id,slot,0);
            assert(diff(base,render())>0);
            model.SetSelection(-1,0,0);
            assert(render()==base);
            model.SetSelection(-1,0,1u<<id);
            const int groupLit = diff(base,render(),10);
            assert(groupLit>0);
            model.SetSelection(id,count,0); // no such module in this bank
            assert(render()==base);
            model.SetSelection(-1,0,0);

            // Gap endpoints: finite, one gap apart, on the selected ring at
            // mid depth, lifted with the removed liner, along the gap angle.
            model.SetSelection(id,slot,0);
            Vec3 ea{}, eb{};
            assert(model.RingGapEndpoints(slot,ea,eb));
            assert(std::isfinite(ea.x+ea.y+ea.z+eb.x+eb.y+eb.z));
            const double gapMm = TopEndLayout2T(g,spec).gap;
            assert(std::abs(Length(ea-eb)*100.-gapMm)<1e-3);
            assert(std::abs(ea.y-eb.y)<1e-6f);
            const double midR = (g.bore*.5-TopEndLayout2T::ringDepth*.5)*.01;
            assert(std::abs(std::hypot(ea.x,ea.z)-midR)<1e-5);
            const double angle = TopEndLayout2T::GapAngle(id);
            const Vec3 midp = (ea+eb)*.5f;
            assert(std::abs(midp.x*std::cos(angle)+midp.z*std::sin(angle)
                            -std::hypot(midp.x,midp.z))<1e-5f);
            const float ringY = float((g.crownY-TopEndLayout2T::RingOffset(id)
                                       +g.crownY-43.+16.+spec.gaskets.BaseDeltaMm())*.01);
            assert(std::abs(ea.y-ringY)<1e-5f);
            assert(!model.RingGapEndpoints(count,ea,eb)); // no such module
            model.SetSelection(-1,0,0);
        }
    }
    if (count>1) {
        // Other cylinders stay assembled and keep their own local crank angle.
        for (int i=0; i<count; ++i) {
            const auto ring = GltfModel::WorkbenchBounds(g,spec,0,i,TopRing2,poses.data()+i*Joint2TCount);
            // Off the transfer windows and outside the cooling fins.
            const Vec3 p = center(ring)+Vec3{.18f,0,.50f};
            assert(pick(p,{0,0,-1},piston,false)==(i+1)*100+(i==slot ? PistonBody2 : TopRing2));
            assert(pick(p,{0,0,-1},solids,true)==(i+1)*100+(i==slot ? PistonBody2 : Barrel2));
        }
    }
}

// The dimension callout is gated on the repair macro: hidden rings (stage<3),
// the wrong cylinder and a cleared selection never expose endpoints.
void checkGapEndpoints(GltfModel& model) {
    EngineConfig cfg;
    cfg.bore = 54.5;
    EngineAssemblySpec spec;
    spec.topEnd.ringNominalBoreMm = 54.;
    spec.gaskets.baseGasketMm = .83;
    const auto g = MakeGeometry2T(cfg,spec.gaskets.BaseDeltaMm());
    model.SetCustomGeometry(&g,true);
    Vec3 a{}, b{};
    for (int stage : {-1,0,1,2}) {
        model.SetWorkbench(g,spec,stage,0,0);
        assert(!model.RingGapEndpoints(0,a,b));
    }
    model.SetWorkbench(g,spec,3,0,0);
    assert(!model.RingGapEndpoints(1,a,b));
    for (int id : {TopRing2,SecondRing2}) {
        model.SetSelection(id,0,0);
        assert(model.RingGapEndpoints(0,a,b));
        assert(std::isfinite(a.x+a.y+a.z+b.x+b.y+b.z));
        assert(std::abs(Length(a-b)*100.-TopEndLayout2T(g,spec).gap)<1e-3);
    }
    // A single-ring pack dimensions the top ring for either ring selection.
    spec.topEnd.ringCount = 1;
    model.SetWorkbench(g,spec,3,0,0);
    model.SetSelection(TopRing2,0,0);
    assert(model.RingGapEndpoints(0,a,b));
    model.SetSelection(SecondRing2,0,0);
    Vec3 c{}, d{};
    assert(model.RingGapEndpoints(0,c,d));
    assert(Length(a-c)<1e-6f && Length(b-d)<1e-6f);
    // A zero inspection gap collapses the two end faces onto each other.
    spec.topEnd.ringNominalBoreMm = cfg.bore;
    spec.topEnd.coldEndGapMm = 0;
    model.SetWorkbench(g,spec,3,0,0);
    model.SetSelection(TopRing2,0,0);
    assert(model.RingGapEndpoints(0,a,b));
    assert(std::isfinite(a.x+a.y+a.z+b.x+b.y+b.z) && Length(a-b)<1e-6f);
    model.SetSelection(-1,0,0);
    model.SetWorkbench(g,spec,-1,0,0);
    assert(!model.RingGapEndpoints(0,a,b));
}
} // namespace

int main() {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(d,nullptr,nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                             EGL_DEPTH_SIZE,24,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
    EGLConfig config;
    EGLint n = 0;
    assert(eglChooseConfig(d,attrs,&config,1,&n) && n);
    const EGLint size[] = {EGL_WIDTH,pixels,EGL_HEIGHT,pixels,EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    const EGLSurface surface = eglCreatePbufferSurface(d,config,size);
    const EGLContext context = eglCreateContext(d,config,EGL_NO_CONTEXT,version);
    assert(eglMakeCurrent(d,surface,surface,context));
    glViewport(0,0,pixels,pixels);
    glEnable(GL_DEPTH_TEST);
    std::ifstream f("assets/3d/cutaway_2t.glb",std::ios::binary);
    std::vector<char> asset((std::istreambuf_iterator<char>(f)),{});
    GltfModel model;
    assert(model.Load(asset.data(),asset.size(),1));
    checkStages(model,{},{});
    EngineConfig big;
    big.bore = 76;
    big.stroke = 78;
    big.rod = 124;
    EngineAssemblySpec spec;
    spec.gaskets.headGasketMm = 1.37;
    spec.gaskets.baseGasketMm = 1.12;
    spec.topEnd.ringProfile = 2;
    spec.topEnd.coldClearanceMm = .13;
    checkStages(model,big,spec);
    spec.topEnd.ringProfile = 1;
    spec.topEnd.ringCount = 1;
    spec.gaskets.headGasketMm = 0;
    const auto singleRing = MakeGeometry2T(big,spec.gaskets.BaseDeltaMm(),spec.gaskets.HeadDeltaMm());
    // Effective gaps supplied by the running assembly aren't filed-gap inputs.
    for (double gap : {0.,.08,3.7}) {
        spec.topEnd.coldEndGapMm = gap;
        checkDimensions(singleRing,spec);
    }
    checkGap(model,1);
    checkGap(model,4);
    checkGapEndpoints(model);
    model.Destroy();
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(d,context);
    eglDestroySurface(d,surface);
    eglTerminate(d);
    std::puts("Teardown: dimensions, disassembly, macro gap, picking, clipping, wear, selection and gap endpoints passed");
}
