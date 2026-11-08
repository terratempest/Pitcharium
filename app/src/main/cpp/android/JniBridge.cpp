// JNI entry points for com.pitcharium.audio.NativeEngine.
// Control-rate calls, plus a blocking readout wait that returns once per changed result.
// Nothing runs per sample.

#include <android/native_window_jni.h>
#include <jni.h>
#include <oboe/Oboe.h>

#include <memory>
#include <mutex>
#include <string>

#include "Engine.h"

namespace {

std::mutex gEngineMutex;
std::unique_ptr<pm::Engine> gEngine;

pm::Engine& engine() {
    std::lock_guard<std::mutex> lock(gEngineMutex);
    if (!gEngine) gEngine = std::make_unique<pm::Engine>();
    return *gEngine;
}

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_pitcharium_audio_NativeEngine_versionInfo(JNIEnv* env, jobject) {
    std::string info = "native engine loaded, Oboe ";
    info += oboe::getVersionText();
    return env->NewStringUTF(info.c_str());
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_setSurface(JNIEnv* env, jobject,
                                                             jobject surface) {
    ANativeWindow* window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
    engine().setSurface(window);
    if (window) ANativeWindow_release(window);  // the engine holds its own reference
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_surfaceResized(JNIEnv*, jobject) {
    engine().onSurfaceResized();
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_setViewMode(JNIEnv*, jobject, jint mode, jfloat density) {
    engine().setViewMode(static_cast<pm::ViewMode>(mode), density);
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_setCaptureActive(JNIEnv*, jobject,
                                                                   jboolean active) {
    engine().setCaptureActive(active == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_setSettings(
    JNIEnv*, jobject, jint windowType, jint sampleRateCode, jint analysisRateCode,
    jint sensitivity, jint calibrationPitchClass, jfloat calibrationHz) {
    pm::AnalysisSettings settings;
    settings.windowType = windowType == 0 ? pm::WindowType::Hann : pm::WindowType::Gaussian;
    settings.sampleRateCode = sampleRateCode;
    settings.analysisRateCode = analysisRateCode;
    settings.sensitivity = sensitivity == 1 ? pm::Sensitivity::Maximum : pm::Sensitivity::Normal;
    settings.calibrationPitchClass = calibrationPitchClass;
    settings.calibrationHz = calibrationHz;
    engine().setSettings(settings);
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_setTestToneHz(JNIEnv*, jobject, jfloat hz) {
    engine().setTestToneHz(hz);
}

JNIEXPORT jboolean JNICALL
Java_com_pitcharium_audio_NativeEngine_waitForReadout(JNIEnv* env, jobject, jfloatArray out,
                                                      jint timeoutMs) {
    pm::EngineReadout r;
    if (!engine().waitForReadout(r, timeoutMs)) return JNI_FALSE;
    const jfloat values[7] = {r.hasNote ? 1.0f : 0.0f, static_cast<jfloat>(r.midiNote), r.cents,
                              r.frequencyHz, r.signalDb, r.renderFps, r.renderMs};
    env->SetFloatArrayRegion(out, 0, 7, values);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_cancelReadoutWait(JNIEnv*, jobject) {
    engine().cancelReadoutWait();
}

}  // extern "C"
