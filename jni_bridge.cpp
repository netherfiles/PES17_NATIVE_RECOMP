#include <jni.h>
#include <exception>
#include <string>
#include "android/native_analyzer.h"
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
