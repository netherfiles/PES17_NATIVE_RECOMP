#include <jni.h>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>

#include "pe/pe_image.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_getNativeMessage(JNIEnv* env, jobject /* this */) {
    const std::string message = "PES17 Native Runtime inicializado.";
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_pes17_recomp_MainActivity_inspectExecutable(
    JNIEnv* env, jobject /* this */, jstring javaPath) {
    if (javaPath == nullptr) {
        return env->NewStringUTF("ERRO: caminho do executável vazio.");
    }

    const char* pathChars = env->GetStringUTFChars(javaPath, nullptr);
    if (pathChars == nullptr) {
        return env->NewStringUTF("ERRO: não foi possível ler o caminho.");
    }

    const std::string path(pathChars);
    env->ReleaseStringUTFChars(javaPath, pathChars);

    pes17::PeImage image;
    if (!image.load(path)) {
        const std::string error = "PE inválido ou não suportado: " + image.error();
        return env->NewStringUTF(error.c_str());
    }

    std::ostringstream report;
    report << "ANÁLISE DO EXECUTÁVEL CONCLUÍDA\n\n"
           << "Formato: PE32\n"
           << "Máquina: 0x" << std::hex << std::setw(4) << std::setfill('0')
           << image.machine() << "\n"
           << "ImageBase: 0x" << std::hex << image.imageBase() << "\n"
           << "EntryPoint RVA: 0x" << std::hex << image.entryPointRva() << "\n"
           << std::dec << "Seções: " << image.sectionCount() << "\n";

    if (image.machine() != 0x014c) {
        report << "\nAVISO: o executável não é x86 (I386).";
    } else {
        report << "\nArquitetura x86 (32-bit): reconhecida.";
    }

    return env->NewStringUTF(report.str().c_str());
}
