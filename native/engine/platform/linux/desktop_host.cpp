#include "engine/platform/linux/desktop_host.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdarg>
#include <string>
#include <flutter_linux/flutter_linux.h>
#include <glib.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <condition_variable>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "engine/core/diagnostics.h"
#include "engine/core/engine_core.h"
#include "engine/core/scene_renderer.h"

namespace {

using namespace engine;

constexpr const char* kTag = "DesktopHost";

// --- EGL offscreen context -------------------------------------------------

struct OffscreenGl {
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLContext context{EGL_NO_CONTEXT};
    EGLConfig config{nullptr};

    bool Initialize() {
        const auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
            eglGetProcAddress("eglGetPlatformDisplayEXT"));
        if (getPlatformDisplay) {
            display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        }
        if (display == EGL_NO_DISPLAY) {
            display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        }
        if (display == EGL_NO_DISPLAY) {
            std::fprintf(stderr, "E/%s: no EGL display\n", kTag);
            return false;
        }
        EGLint major = 0, minor = 0;
        if (!eglInitialize(display, &major, &minor)) {
            std::fprintf(stderr, "E/%s: eglInitialize failed (0x%x)\n", kTag, eglGetError());
            return false;
        }
        const EGLint configAttribs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 24,
            EGL_NONE,
        };
        EGLint numConfigs = 0;
        if (!eglChooseConfig(display, configAttribs, &config, 1, &numConfigs) || numConfigs <= 0) {
            std::fprintf(stderr, "E/%s: eglChooseConfig failed (0x%x)\n", kTag, eglGetError());
            return false;
        }
        const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
        if (context == EGL_NO_CONTEXT) {
            std::fprintf(stderr, "E/%s: eglCreateContext failed (0x%x)\n", kTag, eglGetError());
            return false;
        }
        return true;
    }

    bool MakeCurrent() {
        if (display == EGL_NO_DISPLAY || context == EGL_NO_CONTEXT) {
            return false;
        }
        if (!eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
            std::fprintf(stderr, "E/%s: eglMakeCurrent failed (0x%x)\n", kTag, eglGetError());
            return false;
        }
        return true;
    }

    void Destroy() {
        if (display != EGL_NO_DISPLAY) {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (context != EGL_NO_CONTEXT) {
                eglDestroyContext(display, context);
                context = EGL_NO_CONTEXT;
            }
            eglTerminate(display);
            display = EGL_NO_DISPLAY;
        }
    }
};

// --- Flutter pixel-buffer texture ------------------------------------------

// State shared with the texture's copy_pixels callback. It lives on the render
// thread, so the host only ever touches it through a mutex.
struct TextureState {
    std::mutex mutex;
    std::vector<uint8_t> pixels;
    uint32_t width{0};
    uint32_t height{0};
    bool hasFrame{false};
};

#define CW_TYPE_PIXEL_TEXTURE (cw_pixel_texture_get_type())
G_DECLARE_FINAL_TYPE(CwPixelTexture, cw_pixel_texture, CW, PIXEL_TEXTURE, FlPixelBufferTexture)

struct _CwPixelTexture {
    FlPixelBufferTexture parent_instance;
    TextureState* state;
};

G_DEFINE_TYPE(CwPixelTexture, cw_pixel_texture, fl_pixel_buffer_texture_get_type())

static gboolean cw_pixel_texture_copy_pixels(FlPixelBufferTexture* texture, const uint8_t** out_buffer,
                                             uint32_t* out_width, uint32_t* out_height, GError** error) {
    auto* self = CW_PIXEL_TEXTURE(texture);
    if (!self->state) {
        return FALSE;
    }
    std::lock_guard<std::mutex> lock(self->state->mutex);
    if (!self->state->hasFrame || self->state->pixels.empty()) {
        return FALSE;
    }
    *out_buffer = self->state->pixels.data();
    *out_width = self->state->width;
    *out_height = self->state->height;
    return TRUE;
}

static void cw_pixel_texture_class_init(CwPixelTextureClass* klass) {
    FL_PIXEL_BUFFER_TEXTURE_CLASS(klass)->copy_pixels = cw_pixel_texture_copy_pixels;
}

static void cw_pixel_texture_init(CwPixelTexture* /*self*/) {}

// --- Host ------------------------------------------------------------------

struct DesktopHost {
    FlEngine* engine{nullptr};
    FlTextureRegistrar* textures{nullptr};
    FlBinaryMessenger* messenger{nullptr};

    CwPixelTexture* texture{nullptr};
    FlMethodChannel* controlsChannel{nullptr};
    FlMethodChannel* diagnosticsChannel{nullptr};
    TextureState textureState;

    OffscreenGl gl;
    SceneRenderer scene;

    GLuint fbo{0};
    GLuint colorTexture{0};
    GLuint depthRenderbuffer{0};
    int fboWidth{0};
    int fboHeight{0};

    std::string assetsDir;
    bool engineAssetsLoading{false};

    // Timing / diagnostics.
    std::chrono::steady_clock::time_point lastFrame{};
    bool hasLastFrame{false};
    float fps{0.0f};
    float frameTimeMs{0.0f};
    int64_t frameCount{0};
    std::string gpuRenderer{"Unknown GPU"};
    std::string gpuVendor;
    std::string gpuVersion;
    bool glReady{false};

    // View size mirrors Flutter's surface. Defaults to something sane before the
    // widget reports its first size.
    int viewWidth{1280};
    int viewHeight{720};
    bool resolutionLocked{false};

    // Rendering runs on its own thread with the EGL context bound there: the
    // GTK main thread already owns Flutter's GLX context, and binding a second
    // context on it makes GTK fail with GLX BadAccess. Command handlers run on
    // the platform thread, so scene access is guarded by this mutex.
    std::mutex sceneMutex;
    std::mutex renderThreadMutex;
    std::condition_variable renderThreadCv;
    bool running{false};
    std::thread renderThread;
    float targetFps{60.0f};
};

DesktopHost* g_host = nullptr;

void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::fprintf(stderr, "[DesktopHost] ");
    std::vfprintf(stderr, fmt, args);
    std::fprintf(stderr, "\n");
    va_end(args);
}

bool LoadGlb(const std::string& path, bool (*loader)(void*, const void*, size_t), void* ctx) {
    gchar* contents = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &contents, &length, nullptr) || !contents || length == 0) {
        if (contents) g_free(contents);
        Log("could not read asset %s", path.c_str());
        return false;
    }
    const bool ok = loader(ctx, contents, static_cast<size_t>(length));
    g_free(contents);
    return ok;
}

bool LoadEngineAssets(DesktopHost* host) {
    if (host->engineAssetsLoading) {
        return true;
    }
    host->engineAssetsLoading = true;
    const std::string dir = host->assetsDir + "/assets/3d/";
    bool any = false;
    any |= LoadGlb(dir + "crankshaft.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadCrankshaft(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "connecting_rod.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadConnectingRod(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "piston.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadPiston(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "asm_static.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadStaticAssembly(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "asm_wrist_pin.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadWristPin(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "asm_driving_gear.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadDrivingGear(d, s); },
                   &host->scene);
    any |= LoadGlb(dir + "asm_cam_train.glb",
                   [](void* c, const void* d, size_t s) { return static_cast<SceneRenderer*>(c)->Core().LoadCamTrain(d, s); },
                   &host->scene);
    Log("engine assets loaded=%s from %s", any ? "yes" : "no", dir.c_str());
    return any;
}

void DestroyFbo(DesktopHost* host) {
    if (host->fbo) {
        glDeleteFramebuffers(1, &host->fbo);
        host->fbo = 0;
    }
    if (host->colorTexture) {
        glDeleteTextures(1, &host->colorTexture);
        host->colorTexture = 0;
    }
    if (host->depthRenderbuffer) {
        glDeleteRenderbuffers(1, &host->depthRenderbuffer);
        host->depthRenderbuffer = 0;
    }
    host->fboWidth = 0;
    host->fboHeight = 0;
}

bool EnsureFbo(DesktopHost* host, int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (host->fbo && host->fboWidth == width && host->fboHeight == height) {
        return true;
    }
    DestroyFbo(host);
    glGenFramebuffers(1, &host->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, host->fbo);

    glGenTextures(1, &host->colorTexture);
    glBindTexture(GL_TEXTURE_2D, host->colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, host->colorTexture, 0);

    glGenRenderbuffers(1, &host->depthRenderbuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, host->depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, host->depthRenderbuffer);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        Log("FBO incomplete (0x%x) at %dx%d", status, width, height);
        DestroyFbo(host);
        return false;
    }
    host->fboWidth = width;
    host->fboHeight = height;
    return true;
}

void RenderOneFrame(DesktopHost* host) {
    if (!host->glReady) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    float deltaSeconds = 0.0f;
    if (host->hasLastFrame) {
        const float deltaMs =
            std::chrono::duration<float, std::milli>(now - host->lastFrame).count();
        host->frameTimeMs = deltaMs;
        host->fps = deltaMs > 0.01f ? 1000.0f / deltaMs : 0.0f;
        deltaSeconds = deltaMs / 1000.0f;
    }
    host->lastFrame = now;
    host->hasLastFrame = true;
    host->frameCount++;

    if (host->scene.ViewWidth() != host->viewWidth || host->scene.ViewHeight() != host->viewHeight) {
        host->scene.SetViewSize(host->viewWidth, host->viewHeight);
    }
    const int rw = host->scene.RenderWidth();
    const int rh = host->scene.RenderHeight();
    if (!EnsureFbo(host, rw, rh)) {
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, host->fbo);
    host->scene.Render(deltaSeconds);

    // Read back the rendered frame in RGBA. glReadPixels origin is bottom-left;
    // Flutter expects top-left, so rows are flipped while copying.
    std::vector<uint8_t> raw(static_cast<size_t>(rw) * static_cast<size_t>(rh) * 4);
    glReadPixels(0, 0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    {
        std::lock_guard<std::mutex> lock(host->textureState.mutex);
        host->textureState.pixels.resize(raw.size());
        const size_t rowBytes = static_cast<size_t>(rw) * 4;
        for (int y = 0; y < rh; ++y) {
            std::memcpy(host->textureState.pixels.data() + static_cast<size_t>(y) * rowBytes,
                        raw.data() + static_cast<size_t>(rh - 1 - y) * rowBytes, rowBytes);
        }
        host->textureState.width = static_cast<uint32_t>(rw);
        host->textureState.height = static_cast<uint32_t>(rh);
        host->textureState.hasFrame = true;
    }

    if (host->texture && host->textures) {
        fl_texture_registrar_mark_texture_frame_available(host->textures, FL_TEXTURE(host->texture));
    }
}

void RenderLoop(DesktopHost* host) {
    // The GL context is per-thread: bind it once here, and create every GL
    // object on this thread (the platform thread never touches GL).
    if (!host->gl.MakeCurrent()) {
        Log("render thread could not make the GL context current");
        return;
    }
    const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (renderer) host->gpuRenderer = renderer;
    if (vendor) host->gpuVendor = vendor;
    if (version) host->gpuVersion = version;
    Log("GL: %s / %s / %s", host->gpuRenderer.c_str(), host->gpuVendor.c_str(), host->gpuVersion.c_str());

    host->scene.Initialize();
    host->scene.SetViewSize(host->viewWidth, host->viewHeight);
    LoadEngineAssets(host);
    host->scene.FrameModel();
    host->glReady = true;

    while (host->running) {
        {
            std::lock_guard<std::mutex> lock(host->sceneMutex);
            RenderOneFrame(host);
        }
        const auto frameMs = std::chrono::milliseconds(
            static_cast<int>(1000.0f / std::max(1.0f, host->targetFps)));
        std::unique_lock<std::mutex> lock(host->renderThreadMutex);
        host->renderThreadCv.wait_for(lock, frameMs, [host] { return !host->running; });
    }
    DestroyFbo(host);
    host->scene.Destroy();
    eglMakeCurrent(host->gl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

// --- Method channel plumbing -----------------------------------------------

FlValue* BuildControls(const DesktopHost* host) {
    // Mirrors EngineControlsState in lib/ui/engine_controls.dart.
    auto* map = fl_value_new_map();
    auto& scene = const_cast<DesktopHost*>(host)->scene;
    const auto& core = scene.Core();
    fl_value_set_string_take(map, "rpm", fl_value_new_float(core.Rpm()));
    fl_value_set_string_take(map, "paused", fl_value_new_bool(core.Paused()));
    int mask = 0;
    for (int i = 0; i < 3; ++i) {
        if (core.PartVisible(i)) mask |= (1 << i);
    }
    fl_value_set_string_take(map, "visibleMask", fl_value_new_int(mask));
    fl_value_set_string_take(map, "angleDeg", fl_value_new_float(core.AngleDegrees()));
    fl_value_set_string_take(map, "offsetX", fl_value_new_float(core.PlaneOffsetX()));
    fl_value_set_string_take(map, "offsetZ", fl_value_new_float(core.PlaneOffsetZ()));
    fl_value_set_string_take(map, "actualRpm", fl_value_new_float(core.ActualRpm()));
    fl_value_set_string_take(map, "state", fl_value_new_int(static_cast<int>(core.State())));
    return map;
}

FlValue* BuildDiagnostics(const DesktopHost* host) {
    auto* map = fl_value_new_map();
    fl_value_set_string_take(map, "fps", fl_value_new_float(host->fps));
    fl_value_set_string_take(map, "frameTimeMs", fl_value_new_float(host->frameTimeMs));
    fl_value_set_string_take(map, "surfaceWidth", fl_value_new_int(host->viewWidth));
    fl_value_set_string_take(map, "surfaceHeight", fl_value_new_int(host->viewHeight));
    fl_value_set_string_take(map, "renderWidth", fl_value_new_int(host->scene.RenderWidth()));
    fl_value_set_string_take(map, "renderHeight", fl_value_new_int(host->scene.RenderHeight()));
    fl_value_set_string_take(map, "renderScale", fl_value_new_float(host->scene.RenderScale()));
    fl_value_set_string_take(map, "frameCount", fl_value_new_int(host->frameCount));
    fl_value_set_string_take(map, "eglReady", fl_value_new_bool(host->glReady));
    fl_value_set_string_take(map, "gpuRenderer", fl_value_new_string(host->gpuRenderer.c_str()));
    fl_value_set_string_take(map, "gpuVendor", fl_value_new_string(host->gpuVendor.c_str()));
    fl_value_set_string_take(map, "gpuVersion", fl_value_new_string(host->gpuVersion.c_str()));
    fl_value_set_string_take(map, "deviceManufacturer", fl_value_new_string("Desktop"));
    fl_value_set_string_take(map, "deviceModel", fl_value_new_string("Linux"));
    return map;
}

double ArgDouble(FlValue* args, const char* key, double fallback) {
    if (!args || fl_value_get_type(args) != FL_VALUE_TYPE_MAP) {
        return fallback;
    }
    FlValue* v = fl_value_lookup_string(args, key);
    if (!v) return fallback;
    if (fl_value_get_type(v) == FL_VALUE_TYPE_FLOAT) return fl_value_get_float(v);
    if (fl_value_get_type(v) == FL_VALUE_TYPE_INT) return static_cast<double>(fl_value_get_int(v));
    return fallback;
}

bool ArgBool(FlValue* args, const char* key, bool fallback) {
    if (!args || fl_value_get_type(args) != FL_VALUE_TYPE_MAP) {
        return fallback;
    }
    FlValue* v = fl_value_lookup_string(args, key);
    if (!v || fl_value_get_type(v) != FL_VALUE_TYPE_BOOL) return fallback;
    return fl_value_get_bool(v);
}

void Respond(FlMethodCall* call, FlValue* result) {
    g_autoptr(FlMethodResponse) response =
        FL_METHOD_RESPONSE(fl_method_success_response_new(result));
    g_autoptr(GError) error = nullptr;
    if (!fl_method_call_respond(call, response, &error)) {
        Log("failed to send response: %s", error ? error->message : "unknown");
    }
}

void ControlsHandler(FlMethodChannel* /*channel*/, FlMethodCall* call, gpointer user_data) {
    auto* host = static_cast<DesktopHost*>(user_data);
    const gchar* method = fl_method_call_get_name(call);
    FlValue* args = fl_method_call_get_args(call);
    auto& scene = host->scene;
    auto& core = scene.Core();

    if (g_strcmp0(method, "getControls") == 0) {
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setRpm") == 0) {
        core.SetRpm(static_cast<float>(ArgDouble(args, "rpm", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setPaused") == 0) {
        core.SetPaused(ArgBool(args, "paused", false));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setPartVisible") == 0) {
        const int part = static_cast<int>(ArgDouble(args, "part", 0.0));
        core.SetPartVisible(part, ArgBool(args, "visible", true));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setAngleDegrees") == 0) {
        core.SetAngleDegrees(static_cast<float>(ArgDouble(args, "degrees", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "orbit") == 0) {
        scene.Orbit(static_cast<float>(ArgDouble(args, "dx", 0.0)),
                    static_cast<float>(ArgDouble(args, "dy", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "pan") == 0) {
        scene.Pan(static_cast<float>(ArgDouble(args, "dx", 0.0)),
                  static_cast<float>(ArgDouble(args, "dy", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "zoom") == 0) {
        scene.Zoom(static_cast<float>(ArgDouble(args, "delta", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "resetCamera") == 0) {
        scene.ResetCamera();
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setResolutionScaleLocked") == 0) {
        host->resolutionLocked = ArgBool(args, "locked", true);
        scene.SetResolutionScaleLocked(host->resolutionLocked);
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setResolutionScale") == 0) {
        scene.SetResolutionScale(static_cast<float>(ArgDouble(args, "scale", 1.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setViewSize") == 0) {
        // Flutter reports the widget size in logical pixels; the host multiplies
        // by the device pixel ratio on the Dart side and passes physical pixels.
        const int w = static_cast<int>(ArgDouble(args, "width", host->viewWidth));
        const int h = static_cast<int>(ArgDouble(args, "height", host->viewHeight));
        if (w > 0 && h > 0) {
            host->viewWidth = w;
            host->viewHeight = h;
            scene.SetViewSize(w, h);
        }
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "moveAssembly") == 0) {
        scene.MoveAssemblyByScreenDelta(static_cast<float>(ArgDouble(args, "dx", 0.0)),
                                        static_cast<float>(ArgDouble(args, "dy", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "resetAssembly") == 0) {
        core.SetPlaneOffset(0.0f, 0.0f);
        Respond(call, BuildControls(host));
        return;
    }
    if (g_strcmp0(method, "setPlaneOffset") == 0) {
        core.SetPlaneOffset(static_cast<float>(ArgDouble(args, "x", 0.0)),
                            static_cast<float>(ArgDouble(args, "z", 0.0)));
        Respond(call, BuildControls(host));
        return;
    }

    g_autoptr(FlMethodResponse) response =
        FL_METHOD_RESPONSE(fl_method_not_implemented_response_new());
    g_autoptr(GError) error = nullptr;
    fl_method_call_respond(call, response, &error);
}

void DiagnosticsHandler(FlMethodChannel* /*channel*/, FlMethodCall* call, gpointer user_data) {
    auto* host = static_cast<DesktopHost*>(user_data);
    const gchar* method = fl_method_call_get_name(call);
    if (g_strcmp0(method, "getSnapshot") == 0) {
        Respond(call, BuildDiagnostics(host));
        return;
    }
    if (g_strcmp0(method, "getTextureId") == 0) {
        Respond(call, fl_value_new_int(host->texture ? fl_texture_get_id(FL_TEXTURE(host->texture)) : 0));
        return;
    }
    g_autoptr(FlMethodResponse) response =
        FL_METHOD_RESPONSE(fl_method_not_implemented_response_new());
    g_autoptr(GError) error = nullptr;
    fl_method_call_respond(call, response, &error);
}

}  // namespace

extern "C" {

int64_t cw_desktop_host_create(FlEngine* engine, const char* assets_dir) {
    if (g_host) {
        return g_host->texture ? fl_texture_get_id(FL_TEXTURE(g_host->texture)) : 0;
    }
    auto* host = new DesktopHost();
    host->engine = engine;
    host->textures = fl_engine_get_texture_registrar(engine);
    host->messenger = fl_engine_get_binary_messenger(engine);
    if (assets_dir) {
        host->assetsDir = assets_dir;
    }

    if (!host->gl.Initialize()) {
        Log("could not create an offscreen GLES3 context; the desktop viewport will not render");
        delete host;
        return 0;
    }

    host->texture = CW_PIXEL_TEXTURE(g_object_new(CW_TYPE_PIXEL_TEXTURE, nullptr));
    host->texture->state = &host->textureState;
    if (!fl_texture_registrar_register_texture(host->textures, FL_TEXTURE(host->texture))) {
        Log("could not register the pixel buffer texture");
    }
    const int64_t textureId = fl_texture_get_id(FL_TEXTURE(host->texture));

    g_autoptr(FlStandardMethodCodec) codec = fl_standard_method_codec_new();
    host->controlsChannel =
        fl_method_channel_new(host->messenger, "engine/controls", FL_METHOD_CODEC(codec));
    fl_method_channel_set_method_call_handler(host->controlsChannel, ControlsHandler, host, nullptr);
    host->diagnosticsChannel =
        fl_method_channel_new(host->messenger, "engine/diagnostics", FL_METHOD_CODEC(codec));
    fl_method_channel_set_method_call_handler(host->diagnosticsChannel, DiagnosticsHandler, host, nullptr);

    host->running = true;
    host->renderThread = std::thread(RenderLoop, host);
    g_host = host;
    Log("desktop host ready, texture id %lld", static_cast<long long>(textureId));
    return textureId;
}

void cw_desktop_host_destroy(void) {
    if (!g_host) {
        return;
    }
    DesktopHost* host = g_host;
    g_host = nullptr;

    if (host->running) {
        host->running = false;
        host->renderThreadCv.notify_all();
        if (host->renderThread.joinable()) {
            host->renderThread.join();
        }
    }
    if (host->controlsChannel) {
        g_object_unref(host->controlsChannel);
        host->controlsChannel = nullptr;
    }
    if (host->diagnosticsChannel) {
        g_object_unref(host->diagnosticsChannel);
        host->diagnosticsChannel = nullptr;
    }
    if (host->texture) {
        fl_texture_registrar_unregister_texture(host->textures, FL_TEXTURE(host->texture));
        g_object_unref(host->texture);
        host->texture = nullptr;
    }
    host->gl.Destroy();
    delete host;
}

const uint8_t* cw_desktop_host_copy_pixels(uint32_t* width, uint32_t* height) {
    if (!g_host) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(g_host->textureState.mutex);
    if (!g_host->textureState.hasFrame) {
        return nullptr;
    }
    if (width) *width = g_host->textureState.width;
    if (height) *height = g_host->textureState.height;
    return g_host->textureState.pixels.data();
}

}  // extern "C"
