// JNI entry points for com.pitcharium.audio.NativeEngine.
// Control-rate calls, plus two getters the Compose screens read once per display frame.
// Nothing runs per sample.

#include <android/native_window_jni.h>
#include <jni.h>
#include <oboe/Oboe.h>

#include <memory>
#include <mutex>
#include <string>

#include "Engine.h"
#include "PitchConstants.h"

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
Java_com_pitcharium_audio_NativeEngine_setSpectrogramVisible(JNIEnv*, jobject,
                                                              jboolean visible) {
    engine().setSpectrogramVisible(visible == JNI_TRUE);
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

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_getReadout(JNIEnv* env, jobject, jfloatArray out) {
    const pm::EngineReadout r = engine().readout();
    const jfloat values[7] = {r.hasNote ? 1.0f : 0.0f, static_cast<jfloat>(r.midiNote), r.cents,
                              r.frequencyHz, r.signalDb, r.renderFps, r.renderMs};
    env->SetFloatArrayRegion(out, 0, 7, values);
}

JNIEXPORT void JNICALL
Java_com_pitcharium_audio_NativeEngine_getLatestColumn(JNIEnv* env, jobject, jfloatArray out) {
    jfloat column[pm::kPitchClassBins];
    engine().copyLatestColumn(column);
    env->SetFloatArrayRegion(out, 0, pm::kPitchClassBins, column);
}

}  // extern "C"
