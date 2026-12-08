// ============================================================================
// win32_crt_variadic.cpp - Varargs guest x86 + lote msvcr100 nao thunkavel
//
// O GuestThunk<Fn, ...> le argumentos fixos da pilha, mas nao consegue ler os
// argumentos variaveis de printf/sprintf (o numero depende do formato). Aqui ha
// um motor de formato que consome slots da pilha guest, e thunks escritos a mao
// (GuestCPU&) que:
//   - leem o formato da pilha guest,
//   - formatam para um buffer do host,
//   - devolvem em EAX o numero de caracteres,
//   - avancam ESP em 4 (retorno) e, quando cdecl, NAO limpam argumentos.
//
// Tambem registra o lote de matematica/strings do msvcr100 que antes ficava de
// fora por devolver double em ST(0) (agora suportado por win32_abi.h).
// ============================================================================

#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <cctype>
#include <cerrno>

extern "C" bool Win32_InGuestRange(std::uint32_t address);

namespace {

using win32abi::ReadU32;

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------
std::string WideToUtf8(const std::uint16_t* w) {
    std::string out;
    if (!w) return out;
    while (*w) {
        std::uint32_t cp = *w++;
        if (cp >= 0xD800 && cp <= 0xDBFF && *w >= 0xDC00 && *w <= 0xDFFF) {
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (*w - 0xDC00u);
            ++w;
        }
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::vector<std::uint16_t> Utf8ToWide(const std::string& s) {
    std::vector<std::uint16_t> out;
    std::size_t i = 0;
    while (i < s.size()) {
        std::uint32_t cp = static_cast<unsigned char>(s[i++]);
        if (cp >= 0xF0 && i + 2 < s.size()) {
            cp = ((cp & 0x07u) << 18) | ((static_cast<unsigned char>(s[i]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
            i += 3;
        } else if (cp >= 0xE0 && i + 1 < s.size()) {
            cp = ((cp & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
            i += 2;
        } else if (cp >= 0xC0 && i < s.size()) {
            cp = ((cp & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i]) & 0x3Fu);
            ++i;
        }
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(static_cast<std::uint16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<std::uint16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    out.push_back(0);
    return out;
}

const char* GuestCString(std::uint32_t guest) {
    if (!guest || !Win32_InGuestRange(guest)) return nullptr;
    return static_cast<const char*>(Win32_GuestToHost(guest));
}

const std::uint16_t* GuestWString(std::uint32_t guest) {
    if (!guest || !Win32_InGuestRange(guest)) return nullptr;
    return static_cast<const std::uint16_t*>(Win32_GuestToHost(guest));
}

// ---------------------------------------------------------------------------
// Leitor de argumentos variaveis na pilha guest
// ---------------------------------------------------------------------------
struct GuestArgs {
    std::uint32_t cursor = 0;

    std::uint32_t fetch32() {
        const std::uint32_t v = ReadU32(cursor);
        cursor += 4;
        return v;
    }
    std::uint64_t fetch64() {
        const std::uint64_t lo = fetch32();
        const std::uint64_t hi = fetch32();
        return lo | (hi << 32);
    }
    double fetchDouble() {
        const std::uint64_t bits = fetch64();
        double d = 0.0;
        std::memcpy(&d, &bits, sizeof(d));
        return d;
    }
};

// ---------------------------------------------------------------------------
// Motor de formato: consome argumentos da pilha guest (sem va_list do host).
// Retorna o tamanho que o texto teria (como snprintf). -1 = formato invalido.
// ---------------------------------------------------------------------------
int GuestVFormat(char* out, std::size_t cap, std::uint32_t fmtGuest, GuestArgs args) {
    if (!out || cap == 0) return -1;
    out[0] = '\0';
    const char* fmt = GuestCString(fmtGuest);
    if (!fmt) {
        Win32_Log("[crt] formato com ponteiro guest invalido: 0x%08X", fmtGuest);
        return -1;
    }

    std::size_t o = 0;
    const auto putChar = [&](char c) {
        if (o + 1 < cap) out[o] = c;
        ++o;
    };
    const auto putText = [&](const char* s, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) putChar(s[i]);
    };

    while (*fmt) {
        if (*fmt != '%') {
            putChar(*fmt++);
            continue;
        }
        const char* specStart = fmt++;
        if (*fmt == '%') {
            putChar('%');
            ++fmt;
            continue;
        }

        char spec[96];
        std::size_t si = 0;
        spec[si++] = '%';

        while (*fmt && std::strchr("-+ #0'", *fmt) != nullptr && si + 8 < sizeof(spec))
            spec[si++] = *fmt++;
        while (*fmt == '*') {
            const int w = static_cast<int>(args.fetch32());
            const int wrote = std::snprintf(spec + si, sizeof(spec) - si, "%d", w);
            if (wrote > 0) si += static_cast<std::size_t>(wrote);
            ++fmt;
        }
        while (*fmt >= '0' && *fmt <= '9' && si + 8 < sizeof(spec)) spec[si++] = *fmt++;
        if (*fmt == '.') {
            if (si + 8 < sizeof(spec)) spec[si++] = '.';
            ++fmt;
            while (*fmt == '*') {
                const int p = static_cast<int>(args.fetch32());
                const int wrote = std::snprintf(spec + si, sizeof(spec) - si, "%d", p);
                if (wrote > 0) si += static_cast<std::size_t>(wrote);
                ++fmt;
            }
            while (*fmt >= '0' && *fmt <= '9' && si + 8 < sizeof(spec)) spec[si++] = *fmt++;
        }

        const std::size_t specNoLen = si;   // ponto antes dos modificadores de tamanho
        bool wideArg = false;
        int longs = 0;
        for (;;) {
            const char c = *fmt;
            if (c == 'h') {
                ++fmt;
            } else if (c == 'l') {
                ++longs;
                ++fmt;
            } else if (c == 'L') {
                wideArg = true;
                ++fmt;
            } else if (c == 'I') {
                ++fmt;
                if (fmt[0] == '6' && fmt[1] == '4') { longs = 2; fmt += 2; }
                else if (fmt[0] == '3' && fmt[1] == '2') { fmt += 2; }
                else ++longs;
            } else if (c == 'z' || c == 'j' || c == 't') {
                ++fmt;
            } else {
                break;
            }
        }
        if (!*fmt) {
            putText(specStart, static_cast<std::size_t>(fmt - specStart));
            break;
        }

        const char conv = *fmt++;
        char tmp[1024];
        int n = -1;
        const auto closeSpec = [&](char c) {
            spec[specNoLen] = c;
            spec[specNoLen + 1] = '\0';
        };

        switch (conv) {
            case 'd':
            case 'i': {
                const long long v = (longs >= 2) ? static_cast<long long>(args.fetch64())
                                                 : static_cast<long long>(static_cast<std::int32_t>(args.fetch32()));
                spec[specNoLen] = 'l';
                spec[specNoLen + 1] = 'l';
                spec[specNoLen + 2] = 'd';
                spec[specNoLen + 3] = '\0';
                n = std::snprintf(tmp, sizeof(tmp), spec, v);
                break;
            }
            case 'u':
            case 'o':
            case 'x':
            case 'X': {
                const unsigned long long v = (longs >= 2) ? static_cast<unsigned long long>(args.fetch64())
                                                          : static_cast<unsigned long long>(args.fetch32());
                spec[specNoLen] = 'l';
                spec[specNoLen + 1] = 'l';
                spec[specNoLen + 2] = conv;
                spec[specNoLen + 3] = '\0';
                n = std::snprintf(tmp, sizeof(tmp), spec, v);
                break;
            }
            case 'c': {
                const int ch = static_cast<int>(args.fetch32());
                closeSpec('c');
                n = std::snprintf(tmp, sizeof(tmp), spec, ch);
                break;
            }
            case 's':
            case 'S': {
                const std::uint32_t p = args.fetch32();
                std::string converted;
                const char* text = nullptr;
                if (wideArg || conv == 'S') {
                    const std::uint16_t* w = GuestWString(p);
                    converted = WideToUtf8(w);
                    text = converted.c_str();
                } else {
                    text = GuestCString(p);
                    if (!text) text = "(null)";
                }
                closeSpec('s');
                n = std::snprintf(tmp, sizeof(tmp), spec, text);
                break;
            }
            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G':
            case 'a':
            case 'A': {
                // %Lf chega como long double (10 bytes) na MSVC; consumimos os 8
                // primeiros bytes, que e o que o guest empilha para %f/%lf.
                const double v = args.fetchDouble();
                closeSpec(conv);
                n = std::snprintf(tmp, sizeof(tmp), spec, v);
                break;
            }
            case 'p': {
                const std::uint32_t v = args.fetch32();
                n = std::snprintf(tmp, sizeof(tmp), "0x%08x", v);
                break;
            }
            case 'n': {
                // %n escreveria na memoria do guest; nao reimplementamos (seria
                // efeito colateral invisivel). Consumimos o argumento.
                (void)args.fetch32();
                n = 0;
                break;
            }
            default: {
                putText(specStart, static_cast<std::size_t>(fmt - specStart));
                continue;
            }
        }
        if (n > 0) putText(tmp, static_cast<std::size_t>(n));
    }

    out[(o < cap) ? o : (cap - 1)] = '\0';
    return static_cast<int>(o);
}

// ---------------------------------------------------------------------------
// Thunks cdecl
// ---------------------------------------------------------------------------
void RegisterThunk(const char* dll, const char* name, GuestThunkFn fn) {
    Win32_RegisterExport(dll, name, reinterpret_cast<void*>(fn));
}

void ReturnCount(GuestCPU& cpu, int n) {
    cpu.eax = (n < 0) ? 0u : static_cast<std::uint32_t>(n);
    cpu.esp += 4;   // retorno (cdecl: argumentos ficam com o chamador)
}

int FormatIntoGuest(std::uint32_t bufGuest, std::size_t cap, std::uint32_t fmtGuest, GuestArgs args,
                    bool msvcSnprintf) {
    const char* buf = GuestCString(bufGuest);
    if (!buf) {
        Win32_Log("[crt] buffer guest invalido: 0x%08X", bufGuest);
        return -1;
    }
    int n = GuestVFormat(const_cast<char*>(buf), cap, fmtGuest, args);
    if (msvcSnprintf && n >= 0 && static_cast<std::size_t>(n) >= cap) return -1;
    return n;
}

void thunk_printf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t fmtGuest = ReadU32(base);
    std::vector<char> buf(4096);
    const int n = GuestVFormat(buf.data(), buf.size(), fmtGuest, GuestArgs{base + 4});
    if (n > 0) {
        const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), buf.size() - 1);
        std::fwrite(buf.data(), 1, len, stdout);
        std::fflush(stdout);
    }
    ReturnCount(cpu, n);
}

void thunk_sprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), 1u << 20, ReadU32(base + 4),
                                     GuestArgs{base + 8}, false));
}

void thunk_sprintf_s(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 8),
                                     GuestArgs{base + 12}, false));
}

void thunk__snprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 8),
                                     GuestArgs{base + 12}, true));
}

void thunk__vsnprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 8),
                                     GuestArgs{ReadU32(base + 12)}, true));
}

void thunk__vsnprintf_s(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 12),
                                     GuestArgs{ReadU32(base + 16)}, false));
}

void thunk__vsnprintf_s_l(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 12),
                                     GuestArgs{ReadU32(base + 20)}, false));
}

void thunk__vscprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    std::vector<char> scratch(1);
    const int n = GuestVFormat(scratch.data(), 1, ReadU32(base), GuestArgs{ReadU32(base + 4)});
    ReturnCount(cpu, n);
}

void thunk__vscprintf_l(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    std::vector<char> scratch(1);
    const int n = GuestVFormat(scratch.data(), 1, ReadU32(base), GuestArgs{ReadU32(base + 8)});
    ReturnCount(cpu, n);
}

void thunk_vprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    std::vector<char> buf(4096);
    const int n = GuestVFormat(buf.data(), buf.size(), ReadU32(base), GuestArgs{ReadU32(base + 4)});
    if (n > 0) {
        const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), buf.size() - 1);
        std::fwrite(buf.data(), 1, len, stdout);
        std::fflush(stdout);
    }
    ReturnCount(cpu, n);
}

// ---------------------------------------------------------------------------
// Leitura formatada: sscanf/sscanf_s/fscanf escrevem nos ponteiros guest
// ---------------------------------------------------------------------------
extern "C" FILE* Cr_FileResolve(FILE* f);

void WriteGuest(std::uint32_t addr, const void* src, std::size_t size) {
    if (!addr || !Win32_InGuestRange(addr)) return;
    std::memcpy(Win32_GuestToHost(addr), src, size);
}

int GuestScan(const char* input, std::uint32_t fmtGuest, GuestArgs args, bool secure,
              int* consumedOut) {
    if (consumedOut) *consumedOut = 0;
    const char* fmt = GuestCString(fmtGuest);
    if (!input || !fmt) return -1;
    const char* p = input;
    const char* begin = input;
    int assigned = 0;

    while (*fmt) {
        if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n' || *fmt == '\r') {
            while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
            ++fmt;
            continue;
        }
        if (*fmt != '%') {
            if (*p != *fmt) break;
            ++p;
            ++fmt;
            continue;
        }
        ++fmt;
        if (*fmt == '%') {
            if (*p == '%') ++p;
            ++fmt;
            continue;
        }
        bool suppress = false;
        if (*fmt == '*') { suppress = true; ++fmt; }
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); ++fmt; }
        bool isLong = false, isDouble = false;
        while (*fmt == 'h' || *fmt == 'l' || *fmt == 'L' || *fmt == 'I' || *fmt == 'z' ||
               *fmt == 'j' || *fmt == 't') {
            if (*fmt == 'l') isLong = true;
            if (*fmt == 'L') isDouble = true;
            ++fmt;
        }
        const char conv = *fmt ? *fmt++ : '\0';
        if (!conv) break;
        if (conv != 'c' && conv != 'n')
            while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;

        const auto destination = [&]() -> std::uint32_t { return suppress ? 0u : args.fetch32(); };

        switch (conv) {
            case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': {
                const char* start = p;
                std::size_t n = 0;
                const std::size_t limit = width > 0 ? static_cast<std::size_t>(width) : 64u;
                char buf[66];
                while (*p && n < limit && n < 64) {
                    const bool ok = (conv == 'f') ? false
                        : (conv == 'x' || conv == 'X') ? std::isxdigit(static_cast<unsigned char>(*p)) != 0
                        : (conv == 'o') ? (*p >= '0' && *p <= '7')
                        : (std::isdigit(static_cast<unsigned char>(*p)) || (n == 0 && (*p == '+' || *p == '-')));
                    if (!ok) break;
                    buf[n++] = *p++;
                }
                if (n == 0) { p = start; if (consumedOut) *consumedOut = (int)(p - begin); return assigned; }
                buf[n] = 0;
                const int base = (conv == 'i') ? 0 : (conv == 'x' || conv == 'X') ? 16 : (conv == 'o') ? 8 : 10;
                const std::uint32_t dest = destination();
                if (dest) {
                    if (conv == 'd' || conv == 'i') {
                        const long long v = std::strtoll(buf, nullptr, base);
                        if (isLong) { std::int64_t w = v; WriteGuest(dest, &w, 8); }
                        else { std::int32_t w = static_cast<std::int32_t>(v); WriteGuest(dest, &w, 4); }
                    } else {
                        const unsigned long long v = std::strtoull(buf, nullptr, base);
                        if (isLong) { std::uint64_t w = v; WriteGuest(dest, &w, 8); }
                        else { std::uint32_t w = static_cast<std::uint32_t>(v); WriteGuest(dest, &w, 4); }
                    }
                    ++assigned;
                }
                break;
            }
            case 'f': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
                char* end = nullptr;
                const double v = std::strtod(p, &end);
                if (end == p) { if (consumedOut) *consumedOut = (int)(p - begin); return assigned; }
                p = end;
                const std::uint32_t dest = destination();
                if (dest) {
                    if (isLong || isDouble) WriteGuest(dest, &v, 8);
                    else { const float f = static_cast<float>(v); WriteGuest(dest, &f, 4); }
                    ++assigned;
                }
                break;
            }
            case 's': {
                const char* start = p;
                std::size_t n = 0;
                const std::size_t limit = width > 0 ? static_cast<std::size_t>(width) : 0;
                while (*p && !std::isspace(static_cast<unsigned char>(*p)) && (limit == 0 || n < limit)) {
                    ++p; ++n;
                }
                if (n == 0) { p = start; if (consumedOut) *consumedOut = (int)(p - begin); return assigned; }
                const std::uint32_t dest = destination();
                const std::uint32_t capacity = secure ? args.fetch32() : 0;
                if (dest) {
                    const std::size_t writable = capacity ? std::min<std::size_t>(capacity - 1, n) : n;
                    WriteGuest(dest, start, writable);
                    const char zero = 0;
                    WriteGuest(dest + static_cast<std::uint32_t>(writable), &zero, 1);
                    ++assigned;
                }
                break;
            }
            case 'c': {
                const std::size_t n = width > 0 ? static_cast<std::size_t>(width) : 1u;
                std::size_t avail = 0;
                while (p[avail] && avail < n) ++avail;
                if (avail < n) { if (consumedOut) *consumedOut = (int)(p - begin); return assigned; }
                const std::uint32_t dest = destination();
                if (secure) (void)args.fetch32();
                if (dest) { WriteGuest(dest, p, n); ++assigned; }
                p += n;
                break;
            }
            case 'n': {
                const std::uint32_t dest = args.fetch32();
                if (dest) { const std::int32_t used = static_cast<std::int32_t>(p - begin); WriteGuest(dest, &used, 4); }
                break;
            }
            default:
                if (consumedOut) *consumedOut = (int)(p - begin);
                return assigned;
        }
    }
    if (consumedOut) *consumedOut = static_cast<int>(p - begin);
    return assigned;
}

void thunk_sscanf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const char* input = GuestCString(ReadU32(base));
    const int n = GuestScan(input, ReadU32(base + 4), GuestArgs{base + 8}, false, nullptr);
    ReturnCount(cpu, n);
}
void thunk_sscanf_s(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const char* input = GuestCString(ReadU32(base));
    const int n = GuestScan(input, ReadU32(base + 4), GuestArgs{base + 8}, true, nullptr);
    ReturnCount(cpu, n);
}
void thunk_fscanf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    FILE* file = Cr_FileResolve(reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(ReadU32(base))));
    if (!file) { ReturnCount(cpu, -1); return; }
    const long start = std::ftell(file);
    std::string content;
    char buffer[4096];
    std::size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) content.append(buffer, got);
    int consumed = 0;
    const int n = GuestScan(content.c_str(), ReadU32(base + 4), GuestArgs{base + 8}, false, &consumed);
    if (start >= 0) std::fseek(file, start + consumed, SEEK_SET);
    ReturnCount(cpu, n);
}
void thunk_vsprintf_s(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t size = ReadU32(base + 4);
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), size ? size : 1u, ReadU32(base + 8),
                                     GuestArgs{ReadU32(base + 12)}, false));
}
void thunk_fprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    FILE* file = Cr_FileResolve(reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(ReadU32(base))));
    if (!file) { ReturnCount(cpu, -1); return; }
    std::vector<char> buf(4096);
    const int n = GuestVFormat(buf.data(), buf.size(), ReadU32(base + 4), GuestArgs{base + 8});
    if (n > 0) {
        const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), buf.size() - 1);
        std::fwrite(buf.data(), 1, len, file);
        std::fflush(file);
    }
    ReturnCount(cpu, n);
}

// ---------------------------------------------------------------------------
// Versoes wide (WCHAR guest = uint16_t)
// ---------------------------------------------------------------------------
void thunk_wprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::string narrow = WideToUtf8(GuestWString(ReadU32(base)));
    // O formato wide vira UTF-8; os argumentos continuam na pilha guest.
    // Reformatamos usando uma copia ASCII do formato no heap guest nao e
    // possivel (somente leitura), entao reaproveitamos o motor com um formato
    // temporario alocado no heap guest.
    const std::uint32_t fmtCopy = Win32_GuestAlloc(static_cast<std::uint32_t>(narrow.size() + 1));
    if (!fmtCopy) {
        ReturnCount(cpu, -1);
        return;
    }
    std::memcpy(Win32_GuestToHost(fmtCopy), narrow.c_str(), narrow.size() + 1);
    std::vector<char> buf(4096);
    const int n = GuestVFormat(buf.data(), buf.size(), fmtCopy, GuestArgs{base + 4});
    if (n > 0) {
        const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), buf.size() - 1);
        std::fwrite(buf.data(), 1, len, stdout);
        std::fflush(stdout);
    }
    Win32_GuestFree(fmtCopy, static_cast<std::uint32_t>(narrow.size() + 1));
    ReturnCount(cpu, n);
}

// Formata para um buffer wide guest. capW conta WCHARs (0 = sem limite).
int WideFormatIntoGuest(std::uint32_t bufGuest, std::uint32_t capW, std::uint32_t fmtGuest,
                        GuestArgs args) {
    const std::uint16_t* wbuf = GuestWString(bufGuest);
    if (!wbuf) {
        Win32_Log("[crt] buffer wide guest invalido: 0x%08X", bufGuest);
        return -1;
    }
    const std::string narrowFmt = WideToUtf8(GuestWString(fmtGuest));
    const std::uint32_t fmtCopy = Win32_GuestAlloc(static_cast<std::uint32_t>(narrowFmt.size() + 1));
    if (!fmtCopy) return -1;
    std::memcpy(Win32_GuestToHost(fmtCopy), narrowFmt.c_str(), narrowFmt.size() + 1);

    std::vector<char> utf8(4096);
    const int n = GuestVFormat(utf8.data(), utf8.size(), fmtCopy, args);
    Win32_GuestFree(fmtCopy, static_cast<std::uint32_t>(narrowFmt.size() + 1));
    if (n < 0) return -1;

    const std::string text(utf8.data(), std::min<std::size_t>(static_cast<std::size_t>(n), utf8.size() - 1));
    const std::vector<std::uint16_t> wide = Utf8ToWide(text);
    const std::size_t limit = (capW == 0) ? wide.size() : std::min<std::size_t>(capW, wide.size());
    auto* out = const_cast<std::uint16_t*>(wbuf);
    for (std::size_t i = 0; i + 1 < limit; ++i) out[i] = wide[i];
    out[limit ? limit - 1 : 0] = 0;
    return n;
}

void thunk_swprintf_s(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    ReturnCount(cpu, WideFormatIntoGuest(ReadU32(base), ReadU32(base + 4),
                                         ReadU32(base + 8), GuestArgs{base + 12}));
}

void thunk__vsnwprintf(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    ReturnCount(cpu, WideFormatIntoGuest(ReadU32(base), ReadU32(base + 4),
                                         ReadU32(base + 8), GuestArgs{ReadU32(base + 12)}));
}

void thunk_wsprintfW(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    ReturnCount(cpu, WideFormatIntoGuest(ReadU32(base), 0, ReadU32(base + 4), GuestArgs{base + 8}));
}

void thunk_wsprintfA(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    ReturnCount(cpu, FormatIntoGuest(ReadU32(base), 1u << 20, ReadU32(base + 4),
                                     GuestArgs{base + 8}, false));
}

// ---------------------------------------------------------------------------
// Matematica (retorno double em ST(0), agora suportado)
// ---------------------------------------------------------------------------
double cr2_acos(double x) { return std::acos(x); }
double cr2_asin(double x) { return std::asin(x); }
double cr2_atan(double x) { return std::atan(x); }
double cr2_atan2(double y, double x) { return std::atan2(y, x); }
double cr2_cos(double x) { return std::cos(x); }
double cr2_cosh(double x) { return std::cosh(x); }
double cr2_sin(double x) { return std::sin(x); }
double cr2_sinh(double x) { return std::sinh(x); }
double cr2_tan(double x) { return std::tan(x); }
double cr2_tanh(double x) { return std::tanh(x); }
double cr2_exp(double x) { return std::exp(x); }
double cr2_log(double x) { return std::log(x); }
double cr2_log10(double x) { return std::log10(x); }
double cr2_pow(double b, double e) { return std::pow(b, e); }
double cr2_sqrt(double x) { return std::sqrt(x); }
double cr2_fabs(double x) { return std::fabs(x); }
double cr2_floor(double x) { return std::floor(x); }
double cr2_ceil(double x) { return std::ceil(x); }
double cr2_fmod(double a, double b) { return std::fmod(a, b); }
double cr2_frexp(double x, int* e) { return std::frexp(x, e); }
double cr2_ldexp(double x, int e) { return std::ldexp(x, e); }
double cr2_modf(double x, double* ip) { return std::modf(x, ip); }
double cr2_strtod(const char* s, char** end) { return std::strtod(s, end); }
double cr2_atof(const char* s) { return std::atof(s); }
int cr2_finite(double x) { return std::isfinite(x) ? 1 : 0; }

// ---------------------------------------------------------------------------
// Strings com limite (faltavam no lote anterior)
// ---------------------------------------------------------------------------
char* cr2_strncpy(char* d, const char* s, std::size_t n) { return std::strncpy(d, s, n); }
char* cr2_strncat(char* d, const char* s, std::size_t n) { return std::strncat(d, s, n); }
int cr2_memcpy_s(void* d, std::size_t dn, const void* s, std::size_t sn) {
    if (!d || dn == 0) return EINVAL;
    if (!s) { std::memset(d, 0, dn); return EINVAL; }
    if (sn > dn) { std::memset(d, 0, dn); return ERANGE; }
    std::memcpy(d, s, sn);
    return 0;
}
int cr2_memmove_s(void* d, std::size_t dn, const void* s, std::size_t sn) {
    if (!d || dn == 0) return EINVAL;
    if (!s) { std::memset(d, 0, dn); return EINVAL; }
    if (sn > dn) { std::memset(d, 0, dn); return ERANGE; }
    std::memmove(d, s, sn);
    return 0;
}
char* cr2_strtok_s(char* str, const char* delim, char** ctx) {
    return strtok_r(str, delim, ctx);
}

// strerror devolve um ponteiro ESTAVEL na memoria guest (nao um ponteiro host).
char* cr2_strerror(int err) {
    static std::uint32_t cache[1024] = {0};
    const int idx = (err >= 0 && err < 1024) ? err : 0;
    if (cache[idx] == 0) {
        const char* msg = std::strerror(idx);
        const std::size_t n = std::strlen(msg);
        const std::uint32_t va = Win32_GuestAlloc(static_cast<std::uint32_t>(n + 1));
        if (!va) return nullptr;
        std::memcpy(Win32_GuestToHost(va), msg, n + 1);
        cache[idx] = va;
    }
    return static_cast<char*>(Win32_GuestToHost(cache[idx]));
}

long long cr2_difftime64(long long t1, long long t0) { return t1 - t0; }

void cr2_set_app_type(int type) { (void)type; }
int cr2_dllonexit(void* fn, void** begin, void** end) { (void)fn; (void)begin; (void)end; return 0; }
void cr2_crt_debugger_hook(int id) { (void)id; }

// Registro: nomes reais do msvcr100 para os simbolos implementados acima.
#define CRT2_EXPORT(realname, ident)                                                        \
    static Win32ExportRegistrar _cr2_##ident(                                               \
        "msvcr100.dll", realname,                                                           \
        reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&ident, false>::Invoke)))

struct VariadicRegistrar {
    VariadicRegistrar() {
        RegisterThunk("msvcr100.dll", "printf", &thunk_printf);
        RegisterThunk("msvcr100.dll", "vprintf", &thunk_vprintf);
        RegisterThunk("msvcr100.dll", "sprintf", &thunk_sprintf);
        RegisterThunk("msvcr100.dll", "sprintf_s", &thunk_sprintf_s);
        RegisterThunk("msvcr100.dll", "_snprintf", &thunk__snprintf);
        RegisterThunk("msvcr100.dll", "snprintf", &thunk__snprintf);
        RegisterThunk("msvcr100.dll", "_vsnprintf", &thunk__vsnprintf);
        RegisterThunk("msvcr100.dll", "vsnprintf", &thunk__vsnprintf);
        RegisterThunk("msvcr100.dll", "_vsnprintf_s", &thunk__vsnprintf_s);
        RegisterThunk("msvcr100.dll", "_vsnprintf_s_l", &thunk__vsnprintf_s_l);
        RegisterThunk("msvcr100.dll", "_vscprintf", &thunk__vscprintf);
        RegisterThunk("msvcr100.dll", "_vscprintf_l", &thunk__vscprintf_l);
        RegisterThunk("msvcr100.dll", "vsprintf_s", &thunk_vsprintf_s);
        RegisterThunk("msvcr100.dll", "fprintf", &thunk_fprintf);
        RegisterThunk("msvcr100.dll", "sscanf", &thunk_sscanf);
        RegisterThunk("msvcr100.dll", "sscanf_s", &thunk_sscanf_s);
        RegisterThunk("msvcr100.dll", "fscanf", &thunk_fscanf);
        RegisterThunk("msvcr100.dll", "wprintf", &thunk_wprintf);
        RegisterThunk("msvcr100.dll", "swprintf_s", &thunk_swprintf_s);
        RegisterThunk("msvcr100.dll", "_vsnwprintf", &thunk__vsnwprintf);
        RegisterThunk("user32.dll", "wsprintfW", &thunk_wsprintfW);
        RegisterThunk("user32.dll", "wsprintfA", &thunk_wsprintfA);
    }
};
VariadicRegistrar g_variadicRegistrar;

CRT2_EXPORT("acos", cr2_acos);
CRT2_EXPORT("asin", cr2_asin);
CRT2_EXPORT("atan", cr2_atan);
CRT2_EXPORT("atan2", cr2_atan2);
CRT2_EXPORT("cos", cr2_cos);
CRT2_EXPORT("cosh", cr2_cosh);
CRT2_EXPORT("sin", cr2_sin);
CRT2_EXPORT("sinh", cr2_sinh);
CRT2_EXPORT("tan", cr2_tan);
CRT2_EXPORT("tanh", cr2_tanh);
CRT2_EXPORT("exp", cr2_exp);
CRT2_EXPORT("log", cr2_log);
CRT2_EXPORT("log10", cr2_log10);
CRT2_EXPORT("pow", cr2_pow);
CRT2_EXPORT("sqrt", cr2_sqrt);
CRT2_EXPORT("fabs", cr2_fabs);
CRT2_EXPORT("floor", cr2_floor);
CRT2_EXPORT("ceil", cr2_ceil);
CRT2_EXPORT("fmod", cr2_fmod);
CRT2_EXPORT("frexp", cr2_frexp);
CRT2_EXPORT("ldexp", cr2_ldexp);
CRT2_EXPORT("modf", cr2_modf);
CRT2_EXPORT("strtod", cr2_strtod);
CRT2_EXPORT("atof", cr2_atof);
CRT2_EXPORT("_finite", cr2_finite);
// Equivalentes _CI* do msvcr100 (mesma semantica das versoes acima).
struct CiRegistrar {
    CiRegistrar() {
        struct Entry { const char* name; GuestThunkFn fn; };
        const Entry table[] = {
            {"_CIacos", &GuestThunk<&cr2_acos, false>::Invoke},
            {"_CIasin", &GuestThunk<&cr2_asin, false>::Invoke},
            {"_CIatan", &GuestThunk<&cr2_atan, false>::Invoke},
            {"_CIatan2", &GuestThunk<&cr2_atan2, false>::Invoke},
            {"_CIcos", &GuestThunk<&cr2_cos, false>::Invoke},
            {"_CIcosh", &GuestThunk<&cr2_cosh, false>::Invoke},
            {"_CIsin", &GuestThunk<&cr2_sin, false>::Invoke},
            {"_CIsinh", &GuestThunk<&cr2_sinh, false>::Invoke},
            {"_CItan", &GuestThunk<&cr2_tan, false>::Invoke},
            {"_CItanh", &GuestThunk<&cr2_tanh, false>::Invoke},
            {"_CIexp", &GuestThunk<&cr2_exp, false>::Invoke},
            {"_CIlog", &GuestThunk<&cr2_log, false>::Invoke},
            {"_CIlog10", &GuestThunk<&cr2_log10, false>::Invoke},
            {"_CIpow", &GuestThunk<&cr2_pow, false>::Invoke},
            {"_CIsqrt", &GuestThunk<&cr2_sqrt, false>::Invoke},
            {"_CIfmod", &GuestThunk<&cr2_fmod, false>::Invoke},
        };
        for (const auto& e : table)
            Win32_RegisterExport("msvcr100.dll", e.name, reinterpret_cast<void*>(e.fn));
    }
};
CiRegistrar g_ciRegistrar;
CRT2_EXPORT("strncpy", cr2_strncpy);
CRT2_EXPORT("strncat", cr2_strncat);
CRT2_EXPORT("memcpy_s", cr2_memcpy_s);
CRT2_EXPORT("memmove_s", cr2_memmove_s);
CRT2_EXPORT("strtok_s", cr2_strtok_s);
CRT2_EXPORT("strerror", cr2_strerror);
CRT2_EXPORT("_difftime64", cr2_difftime64);
CRT2_EXPORT("__set_app_type", cr2_set_app_type);
CRT2_EXPORT("__dllonexit", cr2_dllonexit);
CRT2_EXPORT("_crt_debugger_hook", cr2_crt_debugger_hook);

// Dados exportados pelo CRT: a IAT guarda o endereco da variavel guest.
struct CrtDataRegistrar {
    CrtDataRegistrar() {
        const std::int32_t argcValue = 1;
        const std::int32_t fmode = 0;      // _O_TEXT
        const std::int32_t commode = 0;
        const double hugeValue = std::numeric_limits<double>::infinity();
        Win32_RegisterDataExport("msvcr100.dll", "__argc", &argcValue, sizeof(argcValue));
        Win32_RegisterDataExport("msvcr100.dll", "_fmode", &fmode, sizeof(fmode));
        Win32_RegisterDataExport("msvcr100.dll", "_commode", &commode, sizeof(commode));
        Win32_RegisterDataExport("msvcr100.dll", "_HUGE", &hugeValue, sizeof(hugeValue));
    }
};
CrtDataRegistrar g_crtDataRegistrar;

} // namespace
