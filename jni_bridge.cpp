#include <jni.h>
#include <android/native_window_jni.h>
#include <exception>
#include <string>
#include "android/native_analyzer.h"
#include "runtime/android/gles_backend.h"
#include "runtime/android/runtime_bridge.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_getNativeMessage(JNIEnv* env, jobject) {
    const std::string message = "PES17 Native Recompiler | ARM64 host | Capstone x86-32";
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_analyzeExecutable(JNIEnv* env, jobject, jstring executablePath, jstring outputDirectory) {
    if (!executablePath || !outputDirectory) return env->NewStringUTF("Erro: caminho vazio.");
    const char* p = env->GetStringUTFChars(executablePath, nullptr);
    const char* o = env->GetStringUTFChars(outputDirectory, nullptr);
    if (!p || !o) {
        if (p) env->ReleaseStringUTFChars(executablePath, p);
        if (o) env->ReleaseStringUTFChars(outputDirectory, o);
        return env->NewStringUTF("Erro JNI ao acessar os caminhos.");
    }
    const std::string path(p), output(o);
    env->ReleaseStringUTFChars(executablePath, p);
    env->ReleaseStringUTFChars(outputDirectory, o);
    try {
        const std::string result = pes17::android::analyzeExecutable(path, output);
        return env->NewStringUTF(result.c_str());
    } catch (const std::exception& e) {
        const std::string message = std::string("Falha nativa: ") + e.what();
        return env->NewStringUTF(message.c_str());
    } catch (...) { return env->NewStringUTF("Falha nativa desconhecida."); }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_initRuntime(JNIEnv*, jobject) {
    return pes17::android::initRuntime() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_runRecompiledSmokeTest(JNIEnv* env, jobject) {
    const std::string result = pes17::android::runRecompiledSmokeTest();
    return env->NewStringUTF(result.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_findRecompiledFunction(JNIEnv*, jobject, jint address) {
    return pes17::android::findRecompiledFunction(static_cast<std::uint32_t>(address)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_dispatchCall(JNIEnv*, jobject, jint target) {
    return pes17::android::dispatchCall(static_cast<std::uint32_t>(target)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_pes17_recomp_MainActivity_getEax(JNIEnv*, jobject) {
    return static_cast<jint>(pes17::android::currentEax());
}

extern "C" JNIEXPORT jint JNICALL
Java_com_pes17_recomp_MainActivity_getEsp(JNIEnv*, jobject) {
    return static_cast<jint>(pes17::android::currentEsp());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_prepareBatWorkingDirectory(JNIEnv* env, jobject, jstring batPath) {
    if (!batPath) return env->NewStringUTF("Erro: caminho vazio.");
    const char* p = env->GetStringUTFChars(batPath, nullptr);
    if (!p) return env->NewStringUTF("Erro JNI ao acessar o caminho.");
    const std::string path(p);
    env->ReleaseStringUTFChars(batPath, p);
    try {
        const std::string result = pes17::android::prepareBatWorkingDirectory(path);
        return env->NewStringUTF(result.c_str());
    } catch (const std::exception& e) {
        const std::string message = std::string("Falha nativa: ") + e.what();
        return env->NewStringUTF(message.c_str());
    } catch (...) { return env->NewStringUTF("Falha nativa desconhecida."); }
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_loadPeExecutable(JNIEnv* env, jobject, jstring executablePath) {
    if (!executablePath) return env->NewStringUTF("Erro: caminho vazio.");
    const char* p = env->GetStringUTFChars(executablePath, nullptr);
    if (!p) return env->NewStringUTF("Erro JNI ao acessar o caminho.");
    const std::string path(p);
    env->ReleaseStringUTFChars(executablePath, p);
    try {
        const std::string result = pes17::android::loadPeExecutable(path);
        return env->NewStringUTF(result.c_str());
    } catch (const std::exception& e) {
        const std::string message = std::string("Falha nativa: ") + e.what();
        return env->NewStringUTF(message.c_str());
    } catch (...) { return env->NewStringUTF("Falha nativa desconhecida."); }
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_attemptEntryPoint(JNIEnv* env, jobject, jstring executablePath) {
    if (!executablePath) return env->NewStringUTF("Erro: caminho vazio.");
    const char* p = env->GetStringUTFChars(executablePath, nullptr);
    if (!p) return env->NewStringUTF("Erro JNI ao acessar o caminho.");
    const std::string path(p);
    env->ReleaseStringUTFChars(executablePath, p);
    try {
        const std::string result = pes17::android::attemptEntryPoint(path);
        return env->NewStringUTF(result.c_str());
    } catch (const std::exception& e) {
        const std::string message = std::string("Falha nativa: ") + e.what();
        return env->NewStringUTF(message.c_str());
    } catch (...) { return env->NewStringUTF("Falha nativa desconhecida."); }
}
// ---------------------------------------------------------------------------
// Backend grafico GLES/EGL: surface vem do SurfaceView do app.
// ---------------------------------------------------------------------------
extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesAttach(JNIEnv* env, jobject, jobject surface,
                                                    jint width, jint height) {
    if (!surface) return JNI_FALSE;
    ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
    if (!window) return JNI_FALSE;
    const int w = width > 0 ? width : 1280;
    const int h = height > 0 ? height : 720;
    const bool ok = Pes17Gles_Initialize(window, w, h);
    if (ok) Pes17Gles_Backend();   // registra no runtime D3D9
    ANativeWindow_release(window);
    return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesResize(JNIEnv* env, jobject, jobject surface,
                                                    jint width, jint height) {
    ANativeWindow* window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
    const bool ok = Pes17Gles_OnSurfaceChanged(window, width > 0 ? width : 1280,
                                               height > 0 ? height : 720);
    if (window) ANativeWindow_release(window);
    return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesDetach(JNIEnv*, jobject) {
    Pes17Gles_OnSurfaceLost();
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesStatus(JNIEnv* env, jobject) {
    return env->NewStringUTF(Pes17Gles_Status());
}

extern "C" JNIEXPORT jint JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesPresents(JNIEnv*, jobject) {
    return static_cast<jint>(Pes17Gles_Presents());
}

// Diagnostico: limpa o backbuffer e apresenta um frame. Nao e conteudo do PES;
// serve para comprovar EGL/surface/swap na GPU real do aparelho.
extern "C" JNIEXPORT jboolean JNICALL
Java_com_pes17_recomp_MainActivity_nativeGlesSelfTest(JNIEnv*, jobject, jint argb) {
    return Pes17Gles_SelfTest(static_cast<std::uint32_t>(argb)) ? JNI_TRUE : JNI_FALSE;
}
