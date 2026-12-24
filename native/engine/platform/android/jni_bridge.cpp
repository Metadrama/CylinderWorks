#include <jni.h>

#include <android/native_window_jni.h>
#include <android/log.h>
#include <new>
#include <cstdint>

#include "engine/platform/android/engine_renderer.h"

namespace {
constexpr const char* kTag = "EngineRenderer";

inline engine::EngineRenderer* FromHandle(jlong handle) {
    return reinterpret_cast<engine::EngineRenderer*>(handle);
}

inline engine::EngineRenderer* FromPointer(int64_t ptr) {
    return reinterpret_cast<engine::EngineRenderer*>(ptr);
}

template <typename T>
inline int64_t ToPointer(T* ptr) {
    return reinterpret_cast<int64_t>(ptr);
}

}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeCreateRenderer(JNIEnv* env, jclass /*clazz*/) {
    auto* renderer = new (std::nothrow) engine::EngineRenderer();
    if (!renderer) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Failed to allocate EngineRenderer");
        return 0;
    }
    return reinterpret_cast<jlong>(renderer);
}

JNIEXPORT jobject JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeGetDiagnostics(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return nullptr;
    }

    engine::DiagnosticsSnapshot snapshot{};
    renderer->FillDiagnostics(&snapshot);

    jclass hashMapClass = env->FindClass("java/util/HashMap");
    if (!hashMapClass) {
        return nullptr;
    }
    jmethodID hashMapCtor = env->GetMethodID(hashMapClass, "<init>", "()V");
    jmethodID putMethod = env->GetMethodID(hashMapClass, "put", "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
    if (!hashMapCtor || !putMethod) {
        return nullptr;
    }
    jobject map = env->NewObject(hashMapClass, hashMapCtor);
    if (!map) {
        env->DeleteLocalRef(hashMapClass);
        return nullptr;
    }

    jclass doubleClass = env->FindClass("java/lang/Double");
    jclass integerClass = env->FindClass("java/lang/Integer");
    jclass booleanClass = env->FindClass("java/lang/Boolean");
    if (!doubleClass || !integerClass || !booleanClass) {
        if (doubleClass) {
            env->DeleteLocalRef(doubleClass);
        }
        if (integerClass) {
            env->DeleteLocalRef(integerClass);
        }
        if (booleanClass) {
            env->DeleteLocalRef(booleanClass);
        }
        return map;
    }
    jmethodID doubleValueOf = env->GetStaticMethodID(doubleClass, "valueOf", "(D)Ljava/lang/Double;");
    jmethodID integerValueOf = env->GetStaticMethodID(integerClass, "valueOf", "(I)Ljava/lang/Integer;");
    jmethodID booleanValueOf = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");

    auto putString = [&](const char* key, const char* value) {
        jstring jKey = env->NewStringUTF(key);
        jstring jValue = env->NewStringUTF(value ? value : "");
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };

    auto putDouble = [&](const char* key, double value) {
        if (!doubleValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(doubleClass, doubleValueOf, static_cast<jdouble>(value));
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };

    auto putInt = [&](const char* key, jint value) {
        if (!integerValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(integerClass, integerValueOf, value);
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };

    auto putBool = [&](const char* key, jboolean value) {
        if (!booleanValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(booleanClass, booleanValueOf, value);
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };

    putDouble("fps", snapshot.fps);
    putDouble("frameTimeMs", snapshot.frameTimeMs);
    putInt("surfaceWidth", snapshot.surfaceWidth);
    putInt("surfaceHeight", snapshot.surfaceHeight);
    putInt("renderWidth", snapshot.renderWidth);
    putInt("renderHeight", snapshot.renderHeight);
    putDouble("renderScale", snapshot.renderScale);
    putInt("frameCount", snapshot.frameCount);
    putBool("eglReady", snapshot.eglReady ? JNI_TRUE : JNI_FALSE);
    putString("gpuRenderer", snapshot.gpuRenderer);
    putString("gpuVendor", snapshot.gpuVendor);
    putString("gpuVersion", snapshot.gpuVersion);

    env->DeleteLocalRef(hashMapClass);
    if (doubleClass) {
        env->DeleteLocalRef(doubleClass);
    }
    if (integerClass) {
        env->DeleteLocalRef(integerClass);
    }
    if (booleanClass) {
        env->DeleteLocalRef(booleanClass);
    }

    return map;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeDestroyRenderer(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    delete renderer;  // The destructor joins the worker before releasing the surface.
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetSurface(JNIEnv* env, jclass /*clazz*/, jlong handle, jobject surface) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return JNI_FALSE;
    }

    ANativeWindow* window = nullptr;
    if (surface) {
        window = ANativeWindow_fromSurface(env, surface);
    }

    const bool result = renderer->SetSurface(window);
    if (window) {
        ANativeWindow_release(window);
    }

    return result ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeResize(JNIEnv* env, jclass /*clazz*/, jlong handle, jint width, jint height) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Resize(width, height);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeStart(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Start();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeStop(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Stop();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeOrbit(JNIEnv* env, jclass /*clazz*/, jlong handle, jfloat dx, jfloat dy) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Orbit(dx, dy);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativePan(JNIEnv* env, jclass /*clazz*/, jlong handle, jfloat dx, jfloat dy) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Pan(dx, dy);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeZoom(JNIEnv* env, jclass /*clazz*/, jlong handle, jfloat delta) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->Zoom(delta);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeResetCamera(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->ResetCamera();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetPreferredFps(JNIEnv* env, jclass /*clazz*/, jlong handle, jint fps) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPreferredFrameRate(fps);
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeLoadStaticAssembly(JNIEnv* env, jobject, jlong handle, jobject buffer, jint size) {
    auto* renderer = FromHandle(handle);
    if (!renderer || !buffer || size <= 0 || env->GetDirectBufferCapacity(buffer) < size) return JNI_FALSE;
    const void* data = env->GetDirectBufferAddress(buffer);
    return data && renderer->LoadStaticAssembly(data, size) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetTimeScale(JNIEnv*, jobject, jlong handle, jfloat scale) {
    if (auto* renderer = FromHandle(handle)) renderer->SetTimeScale(scale);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetCameraPreset(JNIEnv*, jobject, jlong handle, jint preset) {
    if (auto* renderer = FromHandle(handle)) renderer->SetCameraPreset(preset);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeClearSurface(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->ClearSurface();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetRpm(JNIEnv*, jobject, jlong handle, jfloat rpm, jboolean activeOnly) {
    if (auto* renderer = FromHandle(handle)) renderer->SetRpm(rpm, activeOnly == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetFault(JNIEnv*, jobject, jlong handle, jint fault) {
    if (auto* renderer = FromHandle(handle)) renderer->SetFault(fault);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeResetCold(JNIEnv*, jobject, jlong handle) {
    if (auto* renderer = FromHandle(handle)) renderer->ResetCold();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetResolutionScaleLocked(JNIEnv*, jobject, jlong handle, jboolean locked) {
    if (auto* renderer = FromHandle(handle)) renderer->SetResolutionScaleLocked(locked == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetResolutionScale(JNIEnv*, jobject, jlong handle, jfloat scale) {
    if (auto* renderer = FromHandle(handle)) renderer->SetResolutionScale(scale);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetPaused(JNIEnv* env, jclass /*clazz*/, jlong handle, jboolean paused) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPaused(paused == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetPartVisible(JNIEnv* env, jclass /*clazz*/, jlong handle, jint part, jboolean visible) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPartVisible(part, visible == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetAngleDegrees(JNIEnv* env, jclass /*clazz*/, jlong handle, jfloat degrees) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->SetAngleDegrees(degrees);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeMoveAssembly(JNIEnv* env, jclass /*clazz*/, jlong handle, jfloat dx, jfloat dy) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->MoveAssembly(dx, dy);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeResetAssembly(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return;
    }
    renderer->ResetAssembly();
}

JNIEXPORT jobject JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeGetControls(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) {
        return nullptr;
    }

    const auto controls = renderer->Controls();
    const auto& telemetry = controls.telemetry;

    jclass hashMapClass = env->FindClass("java/util/HashMap");
    if (!hashMapClass) {
        return nullptr;
    }
    jmethodID hashMapCtor = env->GetMethodID(hashMapClass, "<init>", "()V");
    jmethodID putMethod = env->GetMethodID(hashMapClass, "put", "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
    if (!hashMapCtor || !putMethod) {
        env->DeleteLocalRef(hashMapClass);
        return nullptr;
    }
    jobject map = env->NewObject(hashMapClass, hashMapCtor);
    if (!map) {
        env->DeleteLocalRef(hashMapClass);
        return nullptr;
    }

    jclass doubleClass = env->FindClass("java/lang/Double");
    jclass integerClass = env->FindClass("java/lang/Integer");
    jclass booleanClass = env->FindClass("java/lang/Boolean");
    if (!doubleClass || !integerClass || !booleanClass) {
        if (doubleClass) env->DeleteLocalRef(doubleClass);
        if (integerClass) env->DeleteLocalRef(integerClass);
        if (booleanClass) env->DeleteLocalRef(booleanClass);
        env->DeleteLocalRef(hashMapClass);
        return map;
    }
    jmethodID doubleValueOf = env->GetStaticMethodID(doubleClass, "valueOf", "(D)Ljava/lang/Double;");
    jmethodID integerValueOf = env->GetStaticMethodID(integerClass, "valueOf", "(I)Ljava/lang/Integer;");
    jmethodID booleanValueOf = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");

    auto putDouble = [&](const char* key, double value) {
        if (!doubleValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(doubleClass, doubleValueOf, static_cast<jdouble>(value));
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };
    auto putInt = [&](const char* key, jint value) {
        if (!integerValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(integerClass, integerValueOf, value);
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };
    auto putBool = [&](const char* key, jboolean value) {
        if (!booleanValueOf) return;
        jstring jKey = env->NewStringUTF(key);
        jobject jValue = env->CallStaticObjectMethod(booleanClass, booleanValueOf, value);
        env->CallObjectMethod(map, putMethod, jKey, jValue);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(jValue);
    };

    putDouble("timeScale", controls.timeScale);
    putInt("cameraPreset", controls.cameraPreset);
    putInt("quality", controls.quality);
    putDouble("rpm", controls.rpm);
    putBool("paused", controls.paused ? JNI_TRUE : JNI_FALSE);
    putBool("resolutionScaleLocked", controls.resolutionScaleLocked ? JNI_TRUE : JNI_FALSE);
    putInt("visibleMask", controls.visibleMask);
    putDouble("angleDeg", controls.angleDeg);
    putDouble("offsetX", controls.offsetX);
    putDouble("offsetZ", controls.offsetZ);
    putDouble("actualRpm", controls.actualRpm);
    putInt("state", controls.state);
    putDouble("busVolts", telemetry.busVolts);
    putDouble("currentAmps", telemetry.currentAmps);
    putDouble("pressureBar", telemetry.pressureBar);
    putDouble("temperatureK", telemetry.temperatureK);
    putDouble("volumeCc", telemetry.volumeCc);
    putDouble("intakeMm", telemetry.intakeMm);
    putDouble("exhaustMm", telemetry.exhaustMm);
    putBool("traceReady", telemetry.traceReady ? JNI_TRUE : JNI_FALSE);
    if (telemetry.traceReady) {
        const auto& trace = telemetry.pressureTrace;
        const auto count = static_cast<jsize>(trace.size());
        jdoubleArray values = env->NewDoubleArray(count);
        if (!values) return nullptr;
        env->SetDoubleArrayRegion(values, 0, count, trace.data());
        if (env->ExceptionCheck()) return nullptr;
        jstring key = env->NewStringUTF("pressureTrace");
        if (!key) return nullptr;
        env->CallObjectMethod(map, putMethod, key, values);
        env->DeleteLocalRef(key);
        env->DeleteLocalRef(values);
        if (env->ExceptionCheck()) return nullptr;
    }
    putDouble("meanRpm", telemetry.meanRpm);
    putDouble("peakBar", telemetry.peakBar);
    putInt("fault", telemetry.fault);
    putInt("fires", telemetry.fires);
    putInt("misses", telemetry.misses);
    putInt("reason", telemetry.reason);

    env->DeleteLocalRef(hashMapClass);
    env->DeleteLocalRef(doubleClass);
    env->DeleteLocalRef(integerClass);
    env->DeleteLocalRef(booleanClass);
    return map;
}

}  // extern "C"

extern "C" {

int64_t engine_renderer_create() {
    auto* renderer = new (std::nothrow) engine::EngineRenderer();
    return ToPointer(renderer);
}

void engine_renderer_destroy(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    delete renderer;  // The destructor joins the worker before releasing the surface.
}

void engine_renderer_resize(int64_t handle, int width, int height) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Resize(width, height);
}

void engine_renderer_orbit(int64_t handle, float dx, float dy) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Orbit(dx, dy);
}

void engine_renderer_pan(int64_t handle, float dx, float dy) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Pan(dx, dy);
}

void engine_renderer_zoom(int64_t handle, float delta) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Zoom(delta);
}

void engine_renderer_reset_camera(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->ResetCamera();
}

void engine_renderer_set_preferred_fps(int64_t handle, int fps) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPreferredFrameRate(fps);
}

void engine_renderer_start(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Start();
}

void engine_renderer_stop(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Stop();
}

void engine_renderer_set_rpm(int64_t handle, float rpm) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetRpm(rpm);
}

void engine_renderer_set_paused(int64_t handle, int paused) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPaused(paused != 0);
}

void engine_renderer_set_part_visible(int64_t handle, int part, int visible) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPartVisible(part, visible != 0);
}

void engine_renderer_set_angle_degrees(int64_t handle, float degrees) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetAngleDegrees(degrees);
}

void engine_renderer_get_controls(int64_t handle, float* rpm, int* paused, int* visibleMask, float* angleDeg) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    const auto controls = renderer->Controls();
    if (rpm) *rpm = controls.rpm;
    if (paused) *paused = controls.paused ? 1 : 0;
    if (visibleMask) *visibleMask = controls.visibleMask;
    if (angleDeg) *angleDeg = controls.angleDeg;
}

// Adaptive resolution, exposed over the C ABI so a non-Android host (the Linux
// desktop texture host) can pin the scale or read the effective one.
void engine_renderer_set_resolution_scale_locked(int64_t handle, int locked) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetResolutionScaleLocked(locked != 0);
}

void engine_renderer_set_resolution_scale(int64_t handle, float scale) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetResolutionScale(scale);
}

// Ground-plane movement of the whole assembly, over the C ABI (Linux host too).
void engine_renderer_move_assembly(int64_t handle, float dx, float dy) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->MoveAssembly(dx, dy);
}

void engine_renderer_reset_assembly(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->ResetAssembly();
}

void engine_renderer_set_plane_offset(int64_t handle, float x, float z) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetPlaneOffset(x, z);
}

}  // extern "C"
