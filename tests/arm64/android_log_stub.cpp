// Stub de __android_log_vprint para o arnes de validacao (execucao em qemu ou
// host ARM64). O runtime de producao usa liblog; aqui o log vai para stderr e o
// binario de teste pode ser estaticamente linkado sem -llog.
#include <cstdarg>
#include <cstdio>

extern "C" int __android_log_vprint(int priority, const char* tag, const char* format, va_list arguments) {
    std::fprintf(stderr, "[log %d %s] ", priority, tag ? tag : "");
    std::vfprintf(stderr, format, arguments);
    std::fputc('\n', stderr);
    return 0;
}
