// Exercise the same JSON commands as Android and Linux, including a restart.
#include "engine/core/bench_state.h"
#include "engine/core/engine_core.h"
#include <EGL/egl.h>
#include <cassert>
#include <fstream>
#include <iterator>

using namespace engine;

static std::string command(EngineCore& core, const std::string& request, bool success = true) {
    auto result = core.BenchCommand(request);
    if ((result.find("\"ok\":true") != std::string::npos) != success) {
        std::fprintf(stderr, "%s -> %s\n", request.c_str(), result.c_str());
        std::abort();
    }
    return result;
}

static void job(EngineCore& core, bool practice, bool save) {
    const auto before = core.WorkshopState();
    command(core, practice ? R"({"op":"practice"})" : R"({"op":"beginRepair","cylinder":1})");
    const auto initial = command(core, R"({"op":"test"})");
    double start, end;
    assert(bench::Number(initial, "compressionBar", start));
    command(core, R"({"op":"stage","stage":1})");
    core.SetRpm(1200);
    core.SetPull(true, 2);
    assert(core.State() == RunState::Stopped && !core.Pull().Active());
    command(core, R"({"op":"test"})", false);
    command(core, R"({"op":"fit"})", false);
    command(core, R"({"op":"stage","stage":2})");
    command(core, R"({"op":"stage","stage":3})");
    command(core, R"({"op":"fit"})");
    assert(core.WorkshopState() == before);
    command(core, R"({"op":"stage","stage":2})");
    command(core, R"({"op":"stage","stage":1})");
    command(core, R"({"op":"stage","stage":0})");
    command(core, R"({"op":"finish"})", false);
    const auto repaired = command(core, R"({"op":"test"})");
    assert(bench::Number(repaired, "compressionBar", end) && end > start + .5);
    command(core, save ? R"({"op":"finish"})" : R"({"op":"cancel"})");
    if (practice || !save) assert(core.WorkshopState() == before);
    std::printf("%s: %.2f -> %.2f bar gauge (%s)\n", practice ? "practice" : "C2", start, end, save ? "finish" : "cancel");
}

int main() {
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
    EGLConfig cfg;
    EGLint count;
    assert(eglChooseConfig(display, attrs, &cfg, 1, &count) && count);
    const EGLint size[] = {EGL_WIDTH,32,EGL_HEIGHT,32,EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    auto surface = eglCreatePbufferSurface(display, cfg, size);
    auto ctx = eglCreateContext(display, cfg, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(display, surface, surface, ctx));
    std::ifstream input("assets/3d/cutaway_2t.glb", std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(input)),{});
    EngineCore core;
    assert(core.LoadStaticAssembly(data.data(),data.size(),1) && core.SetEngine(1));
    command(core, R"({"op":"enter"})");
    bench::Build build;
    build.config.bore = 54.50;
    build.config.cylinders = 2;
    build.spec.topEnd.ringNominalBoreMm = 54.00;
    build.spec.seals.crankSealMaterial = 1;
    build.tune.pilotPct = 94;
    auto fields = build.Json().substr(1);
    auto old = core.WorkshopState();
    command(core, "{\"op\":\"preview\"," + fields);
    assert(core.Capture().cylinders == 2 && core.CylinderCount() == 1 && core.WorkshopState() == old);
    command(core, R"({"op":"apply","bore":55})", false);
    command(core, "{\"op\":\"apply\"," + fields);
    assert(core.CylinderCount() == 2 && core.Tune().pilotPct == 94);
    core.SetCylinderHealth(1, .08, .36, 2, .03, .1, .05);
    job(core,true,true);
    job(core,false,false);
    job(core,false,true);
    assert(core.HealthAt(0).ringNominalBoreMm == 54.00);
    const auto second = core.HealthAt(1);
    assert(second.ringNominalBoreMm == 54.50 && second.ringWear == 0 && second.boreWear == .08);
    assert(second.fouling == .36 && second.knocks == 2 && second.overRevDamage == .1);
    const auto saved = core.WorkshopState();
    EngineCore restored;
    assert(restored.LoadStaticAssembly(data.data(),data.size(),1) && restored.SetEngine(1));
    assert(!restored.RestoreWorkshopState(saved.substr(0, saved.size()/2)));
    assert(restored.RestoreWorkshopState(saved));
    assert(saved == restored.WorkshopState());
    restored.ReleaseGraphics();
    core.ReleaseGraphics();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display,ctx);
    eglDestroySurface(display,surface);
    eglTerminate(display);
    std::puts("PASS workbench isolation, service, commit, restore");
}
