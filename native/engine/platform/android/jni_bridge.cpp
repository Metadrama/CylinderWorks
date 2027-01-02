#include <jni.h>

#include <android/native_window_jni.h>
#include <android/log.h>
#include <algorithm>
#include <new>
#include <cstdint>
#include <utility>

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

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetThermal(
        JNIEnv*, jobject, jlong handle, jint status, jfloat headroom) {
    if (auto* renderer = FromHandle(handle)) renderer->SetThermal(status, headroom);
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeLoadStaticAssembly(JNIEnv* env, jobject, jlong handle, jobject buffer, jint size, jint engineId) {
    auto* renderer = FromHandle(handle);
    if (!renderer || !buffer || size <= 0 || env->GetDirectBufferCapacity(buffer) < size) return JNI_FALSE;
    const void* data = env->GetDirectBufferAddress(buffer);
    return data && renderer->LoadStaticAssembly(data, size, engineId) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetEngine(JNIEnv*, jobject, jlong handle, jint engineId) {
    auto* renderer = FromHandle(handle);
    return renderer && renderer->SetEngine(engineId) ? JNI_TRUE : JNI_FALSE;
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
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetIdle(
        JNIEnv*, jobject, jlong handle, jboolean mechanical, jdouble screw) {
    if (auto* renderer = FromHandle(handle)) renderer->SetIdle(mechanical == JNI_TRUE, screw);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetAssembled(
        JNIEnv*, jobject, jlong handle, jboolean assembled) {
    if (auto* renderer = FromHandle(handle)) renderer->SetAssembled(assembled == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetThrottle(JNIEnv*, jobject, jlong handle, jfloat demand, jint epoch) {
    if (auto* renderer = FromHandle(handle)) renderer->SetThrottle(demand, epoch);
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
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetConfig(
        JNIEnv*, jobject, jlong handle, jdouble bore, jdouble stroke, jdouble rod,
        jdouble compression, jdouble exhaustTiming, jdouble transferTiming, jdouble reedLift,
        jint cylinders, jdouble maxMeanPistonSpeed, jdouble pipeLength) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetConfig(bore, stroke, rod, compression, exhaustTiming, transferTiming,
                            reedLift, static_cast<int>(cylinders), maxMeanPistonSpeed,
                            pipeLength);
    }
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetTune(
        JNIEnv*, jobject, jlong handle, jdouble carbMm, jdouble pilotPct, jdouble mainPct,
        jdouble advanceDeg, jdouble flywheelKg, jdouble reedPct, jdouble coolingPct) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetTune({carbMm, pilotPct, mainPct, advanceDeg, flywheelKg, reedPct, coolingPct});
    }
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetBrake(JNIEnv*, jobject, jlong handle, jdouble nm) {
    if (auto* renderer = FromHandle(handle)) renderer->SetBrake(nm);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetPull(
        JNIEnv*, jobject, jlong handle, jboolean active, jdouble nm) {
    if (auto* renderer = FromHandle(handle)) renderer->SetPull(active == JNI_TRUE, nm);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeRebuild(JNIEnv*, jobject, jlong handle) {
    if (auto* renderer = FromHandle(handle)) renderer->Rebuild();
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetHealth(
        JNIEnv*, jobject, jlong handle, jdouble wear, jdouble fouling, jint knocks,
        jdouble knockDamage, jdouble overRevDamage, jdouble heatDamage) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetHealth(wear, fouling, static_cast<int>(knocks), knockDamage,
                            overRevDamage, heatDamage);
    }
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetCylinderHealth(
        JNIEnv*, jobject, jlong handle, jint slot, jdouble wear, jdouble fouling, jint knocks,
        jdouble knockDamage, jdouble overRevDamage, jdouble heatDamage) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetCylinderHealth(static_cast<int>(slot), wear, fouling, static_cast<int>(knocks),
                                    knockDamage, overRevDamage, heatDamage);
    }
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetFocusCylinder(
        JNIEnv*, jobject, jlong handle, jint slot) {
    if (auto* renderer = FromHandle(handle)) renderer->SetFocusCylinder(static_cast<int>(slot));
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetCylinderAngleDegrees(
        JNIEnv*, jobject, jlong handle, jint slot, jfloat degrees) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetCylinderAngleDegrees(static_cast<int>(slot), degrees);
    }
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
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetAudioEnabled(JNIEnv*, jobject, jlong handle, jboolean enabled) {
    if (auto* renderer = FromHandle(handle)) renderer->SetAudioEnabled(enabled == JNI_TRUE);
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeWantsAudio(JNIEnv*, jobject, jlong handle) {
    auto* renderer = FromHandle(handle);
    return renderer && renderer->WantsAudio() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetAudioFocused(JNIEnv*, jobject, jlong handle, jboolean focused) {
    if (auto* renderer = FromHandle(handle)) renderer->SetAudioFocused(focused == JNI_TRUE);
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

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetViewportInsets(
    JNIEnv*, jclass, jlong handle, jfloat left, jfloat top, jfloat right, jfloat bottom) {
    if (auto* renderer = FromHandle(handle)) renderer->SetViewportInsets(left, top, right, bottom);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetClipZ(JNIEnv*, jclass, jlong handle, jfloat z) {
    if (auto* renderer = FromHandle(handle)) renderer->SetClipZ(z);
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeHandCrank(JNIEnv*, jclass, jlong handle, jfloat deltaDegrees) {
    if (auto* renderer = FromHandle(handle)) renderer->HandCrank(deltaDegrees);
}

JNIEXPORT jint JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativePickPart(JNIEnv*, jclass, jlong handle, jfloat nx, jfloat ny) {
    if (auto* renderer = FromHandle(handle)) return renderer->PickPart(nx, ny);
    return -1;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetSelection(
    JNIEnv*, jclass, jlong handle, jint part, jint cylinder, jint group) {
    if (auto* renderer = FromHandle(handle)) {
        renderer->SetSelection(part, cylinder, static_cast<unsigned>(group));
    }
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeBenchFocus(
        JNIEnv*, jobject, jlong handle, jint target, jboolean animate) {
    if (auto* renderer = FromHandle(handle)) renderer->BenchFocus(target, animate == JNI_TRUE);
}

JNIEXPORT jstring JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeBenchCommand(
        JNIEnv* env, jobject, jlong handle, jstring json) {
    auto* renderer = FromHandle(handle);
    if (!renderer || !json) return env->NewStringUTF("{\"ok\":false}");
    const char* chars = env->GetStringUTFChars(json, nullptr);
    if (!chars) return nullptr;
    std::string request(chars);
    env->ReleaseStringUTFChars(json, chars);
    return env->NewStringUTF(renderer->BenchCommand(request).c_str());
}

JNIEXPORT jstring JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeWorkshopState(
        JNIEnv* env, jobject, jlong handle) {
    auto* renderer = FromHandle(handle);
    return env->NewStringUTF(renderer ? renderer->WorkshopState().c_str() : "");
}

JNIEXPORT jboolean JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeRestoreWorkshopState(
        JNIEnv* env, jobject, jlong handle, jstring json) {
    auto* renderer = FromHandle(handle);
    if (!renderer || !json) return JNI_FALSE;
    const char* chars = env->GetStringUTFChars(json, nullptr);
    if (!chars) return JNI_FALSE;
    std::string state(chars);
    env->ReleaseStringUTFChars(json, chars);
    return renderer->RestoreWorkshopState(state) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeSetAssemblyJson(JNIEnv* env, jclass, jlong handle, jstring json) {
    auto* renderer = FromHandle(handle);
    if (!renderer || !json) return;
    const char* chars = env->GetStringUTFChars(json, nullptr);
    if (!chars) return;
    renderer->SetAssemblyJson(std::string(chars));
    env->ReleaseStringUTFChars(json, chars);
}

JNIEXPORT jstring JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeGetAssemblyJson(JNIEnv* env, jclass, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) return env->NewStringUTF("{}");
    return env->NewStringUTF(renderer->GetAssemblyJson().c_str());
}

JNIEXPORT void JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeServicePart(JNIEnv*, jclass, jlong handle, jint action) {
    if (auto* renderer = FromHandle(handle)) renderer->ServicePart(action);
}

JNIEXPORT jstring JNICALL
Java_com_example_cylinderworks_engine_NativeBridge_nativeRunShopDiagnostics(JNIEnv* env, jclass, jlong handle) {
    auto* renderer = FromHandle(handle);
    if (!renderer) return env->NewStringUTF("{}");
    return env->NewStringUTF(renderer->RunShopDiagnosticsJson().c_str());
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
    putInt("deviceThermal", controls.deviceThermal);
    putDouble("thermalHeadroom", controls.thermalHeadroom);
    putDouble("physicsMs", controls.physicsMs);
    putDouble("simBacklogMs", controls.simBacklogMs);
    putDouble("renderScale", controls.renderScale);
    putDouble("simRate", controls.simRate);
    putBool("simLimited", controls.simLimited ? JNI_TRUE : JNI_FALSE);
    putInt("engineId", controls.engineId);
    putInt("engineAvailable", controls.engineAvailable);
    putInt("cycleDeg", controls.cycleDeg);
    putInt("cameraPreset", controls.cameraPreset);
    putInt("quality", controls.quality);
    putDouble("rpm", controls.rpm);
    putBool("mechanicalIdle", telemetry.mechanicalIdle ? JNI_TRUE : JNI_FALSE);
    putDouble("idleScrew", telemetry.idleScrew);
    putBool("assembled", controls.assembled ? JNI_TRUE : JNI_FALSE);
    putBool("paused", controls.paused ? JNI_TRUE : JNI_FALSE);
    putBool("audioEnabled", controls.audioEnabled ? JNI_TRUE : JNI_FALSE);
    putBool("audioAvailable", controls.audioAvailable ? JNI_TRUE : JNI_FALSE);
    putBool("resolutionScaleLocked", controls.resolutionScaleLocked ? JNI_TRUE : JNI_FALSE);
    putInt("visibleMask", controls.visibleMask);
    auto putSamples = [&](const char* key, const double* data, jsize count) -> bool {
        jdoubleArray values = env->NewDoubleArray(count);
        if (!values) return false;
        if (count) env->SetDoubleArrayRegion(values, 0, count, data);
        if (env->ExceptionCheck()) return false;
        jstring jKey = env->NewStringUTF(key);
        if (!jKey) return false;
        env->CallObjectMethod(map, putMethod, jKey, values);
        env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(values);
        return !env->ExceptionCheck();
    };
    putInt("partAnchorMask", static_cast<jint>(controls.partAnchorMask));
    if (!putSamples("partAnchors", controls.partAnchors.data(), 14)) return nullptr;
    putInt("selectedPart", controls.selectedPart);
    putInt("selectedCylinder", controls.selectedCylinder);
    putInt("selectionGroupMask", static_cast<jint>(controls.selectionGroupMask));
    const double dimEndpoints[4] = {
        controls.dimEndpoints[0], controls.dimEndpoints[1],
        controls.dimEndpoints[2], controls.dimEndpoints[3],
    };
    if (!putSamples("dimEndpoints", dimEndpoints, 4)) return nullptr;
    putDouble("dimValueMm", controls.dimValueMm);
    putInt("dimValid", controls.dimValid ? 1 : 0);
    putDouble("angleDeg", controls.angleDeg);
    putDouble("offsetX", controls.offsetX);
    putDouble("offsetZ", controls.offsetZ);
    putDouble("actualRpm", controls.actualRpm);
    putDouble("throttleOpening", telemetry.throttleOpening);
    putDouble("throttleDemand", telemetry.throttleDemand);
    putInt("throttleEpoch", controls.throttleEpoch);
    putInt("state", controls.state);
    putDouble("busVolts", telemetry.busVolts);
    putDouble("currentAmps", telemetry.currentAmps);
    putDouble("pressureBar", telemetry.pressureBar);
    putDouble("temperatureK", telemetry.temperatureK);
    putDouble("volumeCc", telemetry.volumeCc);
    putDouble("intakeMm", telemetry.intakeMm);
    putDouble("exhaustMm", telemetry.exhaustMm);
    putDouble("boreMm", telemetry.boreMm);
    putDouble("strokeMm", telemetry.strokeMm);
    putDouble("rodMm", telemetry.rodMm);
    putDouble("compression", telemetry.compression);
    putDouble("trappedCompression", telemetry.trappedCompression);
    putDouble("minIdle", telemetry.minIdle);
    putDouble("maxIdle", telemetry.maxIdle);
    putDouble("caseBar", telemetry.caseBar);
    putDouble("caseCc", telemetry.caseCc);
    putDouble("reedMm", telemetry.reedMm);
    putDouble("reedFlow", telemetry.reedFlow);
    putDouble("transferFlow", telemetry.transferFlow);
    putDouble("intakeFlow", telemetry.intakeFlow);
    putDouble("exhaustFlow", telemetry.exhaustFlow);
    putDouble("transferAreaMm2", telemetry.transferAreaMm2);
    putDouble("exhaustAreaMm2", telemetry.exhaustAreaMm2);
    putDouble("exhaustTiming", telemetry.exhaustTiming);
    putDouble("transferTiming", telemetry.transferTiming);
    putDouble("reedLiftMax", telemetry.reedLiftMax);
    putBool("configCustom", telemetry.configCustom ? JNI_TRUE : JNI_FALSE);
    putDouble("configBore", controls.config.bore);
    putDouble("configStroke", controls.config.stroke);
    putDouble("configRod", controls.config.rod);
    putDouble("configCompression", controls.config.compression);
    putDouble("configExhaustTiming", controls.config.exhaustTiming);
    putDouble("configTransferTiming", controls.config.transferTiming);
    putDouble("configReedLift", controls.config.reedLift);
    putDouble("configMaxMeanPistonSpeed", controls.config.maxMeanPistonSpeed);
    putDouble("configPipeLength", controls.config.pipeLength);
    putBool("configStock", controls.config.IsStock() ? JNI_TRUE : JNI_FALSE);
    putInt("configCylinders", controls.config.cylinders);
    putDouble("maxMeanPistonSpeed", telemetry.maxMeanPistonSpeed);
    putDouble("revLimitRpm", telemetry.revLimitRpm);
    putDouble("pipeLengthMm", telemetry.pipeLengthMm);
    putDouble("pipePeakRpm", telemetry.pipePeakRpm);
    putDouble("pipeBar", telemetry.pipeBar);
    putDouble("returnPulseBar", telemetry.returnPulseBar);
    putDouble("deliveryRatio", telemetry.deliveryRatio);
    putDouble("trappingPct", telemetry.trappingPct);
    putInt("cylinders", controls.cylinders);
    putInt("focusCylinder", controls.focusCylinder);
    putDouble("focusedAngleDeg", controls.focusedAngleDeg);
    putDouble("totalDisplacementCc", controls.totalDisplacementCc);
    putDouble("headTempK", telemetry.headTempK);
    putDouble("wear", telemetry.wear);
    putDouble("fouling", telemetry.fouling);
    putDouble("knockDamage", telemetry.knockDamage);
    putDouble("overRevDamage", telemetry.overRevDamage);
    putDouble("heatDamage", telemetry.heatDamage);
    putInt("knocks", telemetry.knocks);
    putBool("traceReady", telemetry.traceReady ? JNI_TRUE : JNI_FALSE);
    if (controls.engineId == 1) {
        const int count = std::clamp(controls.cylinders, 1, engine::ColdStart::kMaxCylinders);
        double angles[engine::ColdStart::kMaxCylinders], pressure[engine::ColdStart::kMaxCylinders];
        double caseBar[engine::ColdStart::kMaxCylinders], temperature[engine::ColdStart::kMaxCylinders];
        double volume[engine::ColdStart::kMaxCylinders], caseCc[engine::ColdStart::kMaxCylinders];
        double reedMm[engine::ColdStart::kMaxCylinders], reedFlow[engine::ColdStart::kMaxCylinders];
        double transferFlow[engine::ColdStart::kMaxCylinders], exhaustFlow[engine::ColdStart::kMaxCylinders];
        double spark[engine::ColdStart::kMaxCylinders], burn[engine::ColdStart::kMaxCylinders];
        double wear[engine::ColdStart::kMaxCylinders], fouling[engine::ColdStart::kMaxCylinders];
        double knock[engine::ColdStart::kMaxCylinders], overRev[engine::ColdStart::kMaxCylinders];
        double heat[engine::ColdStart::kMaxCylinders], knocks[engine::ColdStart::kMaxCylinders];
        for (int i = 0; i < count; ++i) {
            const auto& d = controls.cylinderDisplay[i];
            const auto& h = controls.cylinderHealth[i];
            angles[i] = d.angleDeg;
            pressure[i] = d.pressureBar;
            caseBar[i] = d.caseBar;
            temperature[i] = d.temperatureK;
            volume[i] = d.volumeCc;
            caseCc[i] = d.caseCc;
            reedMm[i] = d.reedMm;
            reedFlow[i] = d.reedFlow;
            transferFlow[i] = d.transferFlow;
            exhaustFlow[i] = d.exhaustFlow;
            spark[i] = d.spark;
            burn[i] = d.burn;
            wear[i] = h.wear;
            fouling[i] = h.fouling;
            knock[i] = h.knockDamage;
            overRev[i] = h.overRevDamage;
            heat[i] = h.heatDamage;
            knocks[i] = static_cast<double>(h.knocks);
        }
        const std::pair<const char*, const double*> lists[] = {
            {"cylinderAngles", angles}, {"cylinderPressureBar", pressure},
            {"cylinderCaseBar", caseBar}, {"cylinderTemperatureK", temperature},
            {"cylinderVolumeCc", volume}, {"cylinderCaseCc", caseCc},
            {"cylinderReedMm", reedMm}, {"cylinderReedFlow", reedFlow},
            {"cylinderTransferFlow", transferFlow}, {"cylinderExhaustFlow", exhaustFlow},
            {"cylinderSpark", spark}, {"cylinderBurn", burn},
            {"cylinderWear", wear}, {"cylinderFouling", fouling},
            {"cylinderKnockDamage", knock}, {"cylinderOverRevDamage", overRev},
            {"cylinderHeatDamage", heat}, {"cylinderKnocks", knocks},
        };
        for (const auto& list : lists) {
            if (!putSamples(list.first, list.second, count)) return nullptr;
        }
    }
    const auto& tune = controls.tune;
    putDouble("carbMm", tune.carbMm);
    putDouble("pilotPct", tune.pilotPct);
    putDouble("mainPct", tune.mainPct);
    putDouble("advanceDeg", tune.advanceDeg);
    putDouble("flywheelKg", tune.flywheelKg);
    putDouble("reedPct", tune.reedPct);
    putDouble("coolingPct", tune.coolingPct);
    putDouble("brakeNm", telemetry.brakeNm);
    putDouble("torqueNm", telemetry.torqueNm);
    putDouble("powerKw", telemetry.powerKw);
    putDouble("bmepBar", telemetry.bmepBar);
    putDouble("fuelGph", telemetry.fuelGph);
    putDouble("vePct", telemetry.vePct);
    putDouble("egtK", telemetry.egtK);
    putDouble("lambda", telemetry.lambda);
    putDouble("brakeKw", telemetry.brakeKw);
    putBool("dynoReady", telemetry.dynoReady ? JNI_TRUE : JNI_FALSE);
    putDouble("maxBrakeNm", controls.brakeLimit);
    const auto& pull = controls.pull;
    putInt("pullStatus", pull.status);
    putDouble("pullElapsed", pull.elapsed);
    putDouble("pullBrakeNm", pull.brakeNm);
    const int rows = std::clamp(pull.count, 0, static_cast<int>(pull.samples.size() / 7));
    if (!putSamples("pullSamples", pull.samples.data(), rows * 7)) return nullptr;
    if (telemetry.traceReady) {
        const jsize count = controls.cycleDeg == 360 ? 73 : 145;
        if (!putSamples("pressureTrace", telemetry.pressureTrace.data(), count)) return nullptr;
        if (controls.engineId == 1 &&
            !putSamples("caseTrace", controls.caseTrace.data(), 73)) return nullptr;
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

int engine_renderer_set_engine(int64_t handle, int engineId) {
    auto* renderer = FromPointer(handle);
    return renderer && renderer->SetEngine(engineId) ? 1 : 0;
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

void engine_renderer_set_config(int64_t handle, double bore, double stroke, double rod,
                                double compression, double exhaustTiming,
                                double transferTiming, double reedLift, int cylinders,
                                double maxMeanPistonSpeed, double pipeLength) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetConfig(bore, stroke, rod, compression, exhaustTiming, transferTiming,
                        reedLift, cylinders, maxMeanPistonSpeed, pipeLength);
}

void engine_renderer_set_focus_cylinder(int64_t handle, int slot) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetFocusCylinder(slot);
}

void engine_renderer_set_cylinder_angle_degrees(int64_t handle, int slot, float degrees) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetCylinderAngleDegrees(slot, degrees);
}

void engine_renderer_rebuild(int64_t handle) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->Rebuild();
}

void engine_renderer_set_health(int64_t handle, double wear, double fouling, int knocks,
                                double knockDamage, double overRevDamage, double heatDamage) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetHealth(wear, fouling, knocks, knockDamage, overRevDamage, heatDamage);
}

void engine_renderer_set_cylinder_health(int64_t handle, int slot, double wear,
                                         double fouling, int knocks, double knockDamage,
                                         double overRevDamage, double heatDamage) {
    auto* renderer = FromPointer(handle);
    if (!renderer) {
        return;
    }
    renderer->SetCylinderHealth(slot, wear, fouling, knocks, knockDamage,
                                overRevDamage, heatDamage);
}

}  // extern "C"
