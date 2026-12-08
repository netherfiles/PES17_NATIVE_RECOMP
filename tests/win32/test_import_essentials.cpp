// ============================================================================
// test_import_essentials.cpp - Verifica o lote de imports essenciais de verdade
//
// Cada caso monta argumentos na pilha guest, despacha o thunk registrado e
// confere o efeito observado (memoria guest, EAX, ST(0)). Nada de "so compila".
// ============================================================================

#include "execution/machine_state.h"
#include "win32/win32_abi.h"
#include "win32/win32_bridge.h"
#include "win32/win32_types.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" uint32_t Win32_ResolveImport(const char* dll, const char* name);
extern "C" uint32_t Win32_ResolveImportOrdinal(const char* dll, std::uint16_t ordinal);
extern "C" void Win32_SetupGuestArguments(const char* exePath);
extern "C" bool Win32_InGuestRange(std::uint32_t address);

using pes17::execution::MachineState;
using pes17::ir::Register;

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("  FAIL: %s\n", what);
    }
}

struct Call {
    MachineState& state;
    std::uint32_t esp;

    Call(MachineState& s, std::uint32_t stackTop) : state(s), esp(stackTop) {}

    Call& arg(std::uint32_t value) {
        esp -= 4;
        state.memory.write32(esp, value);
        return *this;
    }

    // Atualiza ESP com pilha limpa e chama o thunk.
    template <typename R>
    R invoke(std::uint32_t thunk, R* out = nullptr) {
        // O thunk espera ESP apontando para o endereco de retorno empilhado
        // (como um CALL real); os argumentos ficam acima dele.
        const std::uint32_t withReturn = esp - 4;
        state.memory.write32(withReturn, 0);
        state.reg(Register::ESP) = withReturn;
        state.reg(Register::EAX) = 0;
        const bool dispatched = pes17::execution::DispatchWin32Thunk(state, thunk);
        if (!dispatched) return static_cast<R>(0);
        // O thunk roda sobre o proprio MachineState: o resultado esta la.
        const auto eax = static_cast<R>(state.reg(Register::EAX));
        if (out) *out = eax;
        return eax;
    }

    bool invokeDouble(std::uint32_t thunk, double* value) {
        const std::uint32_t withReturn = esp - 4;
        state.memory.write32(withReturn, 0);
        state.reg(Register::ESP) = withReturn;
        const bool dispatched = pes17::execution::DispatchWin32Thunk(state, thunk);
        if (dispatched) {
            if (value) *value = static_cast<double>(state.fpu(0));
            return true;
        }
        return false;
    }
};

std::uint32_t WriteA(MachineState& s, std::uint32_t at, const char* text) {
    const std::size_t n = std::strlen(text);
    for (std::size_t i = 0; i <= n; ++i) s.memory.write8(at + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(text[i]));
    return at;
}

std::uint32_t WriteW(MachineState& s, std::uint32_t at, const wchar_t* text) {
    std::size_t i = 0;
    for (; text[i]; ++i) s.memory.write16(at + static_cast<std::uint32_t>(i * 2), static_cast<std::uint16_t>(text[i]));
    s.memory.write16(at + static_cast<std::uint32_t>(i * 2), 0);
    return at;
}

std::string ReadW(MachineState& s, std::uint32_t at) {
    std::string out;
    for (std::uint32_t i = 0; i < 256; ++i) {
        const auto ch = s.memory.read16(at + i * 2);
        if (!ch || *ch == 0) break;
        out.push_back(static_cast<char>(*ch));
    }
    return out;
}

} // namespace

int main() {
    MachineState state(0x00400000u, 0x08000000u);
    pes17::execution::BindWin32Memory(state);
    Win32_SetupGuestArguments("C:\\pes2013.exe");

    const std::uint32_t base = state.memory.base();
    const std::uint32_t stack = base + 0x00700000u;
    const std::uint32_t data = base + 0x00001000u;
    const std::uint32_t strings = base + 0x00002000u;
    const std::uint32_t outPtr = base + 0x00003000u;

    std::printf("import essentials test (guest base 0x%08x)\n", base);

    // --- 1. advapi32!ConvertSidToStringSidW ---------------------------------
    {
        // S-1-5-21-1111111111-2222222222-3333333333-1001
        const std::uint8_t sid[] = {1, 4, 0, 0, 0, 0, 0, 5,
                                    0x01, 0x02, 0x03, 0x04,
                                    0x05, 0x06, 0x07, 0x08,
                                    0x09, 0x0A, 0x0B, 0x0C,
                                    0xE9, 0x03, 0x00, 0x00};
        for (std::size_t i = 0; i < sizeof(sid); ++i) state.memory.write8(data + static_cast<std::uint32_t>(i), sid[i]);
        state.memory.write32(outPtr, 0);
        const std::uint32_t thunk = Win32_ResolveImport("advapi32.dll", "ConvertSidToStringSidW");
        Check(thunk != 0, "ConvertSidToStringSidW resolvido");
        Call call(state, stack);
        call.arg(outPtr).arg(data);
        const auto ok = call.invoke<std::uint32_t>(thunk);
        Check(ok == 1, "ConvertSidToStringSidW retorna TRUE");
        const auto strPtr = state.memory.read32(outPtr).value_or(0);
        Check(strPtr != 0 && Win32_InGuestRange(strPtr), "string SID alocada no heap guest");
        const std::string sidText = ReadW(state, strPtr);
        if (sidText != "S-1-5-67305985-134678021-202050057-1001")
            std::printf("  SID obtido: '%s'\n", sidText.c_str());
        Check(sidText == "S-1-5-67305985-134678021-202050057-1001",
              "formato SID-RID correto");
    }

    // --- 2. advapi32!LookupAccountNameW -------------------------------------
    {
        const std::uint32_t account = WriteW(state, strings, L"pes17user");
        const std::uint32_t sidBuf = data + 0x400;
        const std::uint32_t sidSizeAt = data + 0x500;
        const std::uint32_t domain = strings + 0x200;
        const std::uint32_t domainSizeAt = data + 0x510;
        const std::uint32_t useAt = data + 0x520;
        state.memory.write32(sidSizeAt, 68);
        state.memory.write32(domainSizeAt, 64);
        state.memory.write32(useAt, 0);
        const std::uint32_t thunk = Win32_ResolveImport("advapi32.dll", "LookupAccountNameW");
        Call call(state, stack);
        call.arg(useAt).arg(domainSizeAt).arg(domain).arg(sidSizeAt).arg(sidBuf).arg(account).arg(0);
        const auto ok = call.invoke<std::uint32_t>(thunk);
        Check(ok == 1, "LookupAccountNameW retorna TRUE com buffers adequados");
        const auto revision = state.memory.read8(sidBuf).value_or(0);
        const auto subCount = state.memory.read8(sidBuf + 1).value_or(0);
        Check(revision == 1 && subCount == 4, "SID retornado tem revisao 1 e 4 subautoridades");
        Check(ReadW(state, domain) == "DESKTOP-PES17", "dominio retornado");
        Check(state.memory.read32(useAt).value_or(0) == 1, "SidTypeUser");
    }

    // --- 3. msvcr100!sprintf_s com varargs guest ----------------------------
    {
        const std::uint32_t buffer = data + 0x600;
        const std::uint32_t fmt = WriteA(state, strings + 0x400, "%d|%s|%.2f|%x");
        const std::uint32_t text = WriteA(state, strings + 0x500, "PES");
        const double value = 3.14159;
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, 8);
        const std::uint32_t thunk = Win32_ResolveImport("msvcr100.dll", "sprintf_s");
        Check(thunk != 0, "sprintf_s resolvido (varargs)");
        Call call(state, stack);
        call.arg(static_cast<std::uint32_t>(0x2a))
            .arg(static_cast<std::uint32_t>(bits >> 32))
            .arg(static_cast<std::uint32_t>(bits))
            .arg(text)
            .arg(static_cast<std::uint32_t>(42))
            .arg(fmt)
            .arg(64)
            .arg(buffer);
        const auto written = call.invoke<std::uint32_t>(thunk);
        const char* result = static_cast<const char*>(Win32_GuestToHost(buffer));
        Check(written > 0, "sprintf_s retorna o tamanho");
        Check(std::string(result) == "42|PES|3.14|2a", "formato %d|%s|%.2f|%x correto");
    }

    // --- 4. double em ST(0): msvcr100!sqrt ----------------------------------
    {
        const double input = 144.0;
        std::uint64_t bits = 0;
        std::memcpy(&bits, &input, 8);
        const std::uint32_t thunk = Win32_ResolveImport("msvcr100.dll", "sqrt");
        Check(thunk != 0, "sqrt resolvido");
        Call call(state, stack);
        call.arg(static_cast<std::uint32_t>(bits >> 32)).arg(static_cast<std::uint32_t>(bits));
        double result = 0.0;
        Check(call.invokeDouble(thunk, &result), "sqrt despachado");
        Check(std::fabs(result - 12.0) < 1e-9, "sqrt(144) == 12 via ST(0)");
    }

    // --- 5. Import de DADOS: msvcr100!__argc / __argv -----------------------
    {
        const std::uint32_t argcVa = Win32_ResolveImport("msvcr100.dll", "__argc");
        Check(argcVa != 0 && Win32_InGuestRange(argcVa), "__argc aponta para memoria guest");
        Check(state.memory.read32(argcVa).value_or(0) == 1, "__argc == 1");
        const std::uint32_t argvVa = Win32_ResolveImport("msvcr100.dll", "__argv");
        const auto argv0 = state.memory.read32(argvVa).value_or(0);
        Check(argv0 != 0 && Win32_InGuestRange(argv0), "__argv[0] valido");
    }

    // --- 6. Ordinal: dsound!3 (DirectSoundEnumerateW) -----------------------
    {
        const std::uint32_t thunk = Win32_ResolveImportOrdinal("dsound.dll", 3);
        Check(thunk != 0, "dsound ordinal 3 resolvido");
        Call call(state, stack);
        call.arg(0).arg(0);
        const auto hr = call.invoke<std::uint32_t>(thunk);
        Check(hr == 0, "DirectSoundEnumerateW devolve DS_OK com zero dispositivos");
        const std::uint32_t create = Win32_ResolveImportOrdinal("dsound.dll", 1);
        Call createCall(state, stack);
        createCall.arg(0).arg(0).arg(0);
        const auto hrCreate = createCall.invoke<std::uint32_t>(create);
        Check(hrCreate == 0x88780078u, "DirectSoundCreate devolve DSERR_NODRIVER");
    }

    // --- 7. ws2_32 ordinais com conversao real ------------------------------
    {
        const std::uint32_t htons = Win32_ResolveImportOrdinal("ws2_32.dll", 9);
        Call call(state, stack);
        call.arg(0x1234);
        Check(call.invoke<std::uint32_t>(htons) == 0x3412, "htons(0x1234) == 0x3412");
        const std::uint32_t inetAddr = Win32_ResolveImportOrdinal("ws2_32.dll", 11);
        const std::uint32_t text = WriteA(state, strings + 0x700, "1.2.3.4");
        Call inetCall(state, stack);
        inetCall.arg(text);
        Check(inetCall.invoke<std::uint32_t>(inetAddr) == 0x04030201u, "inet_addr(\"1.2.3.4\")");
    }

    // --- 8. kernel32 SRW lock e prioridade ----------------------------------
    {
        const std::uint32_t lockVa = data + 0x800;
        state.memory.write32(lockVa, 0xDEADBEEFu);
        const std::uint32_t init = Win32_ResolveImport("kernel32.dll", "InitializeSRWLock");
        Call initCall(state, stack);
        initCall.arg(lockVa);
        initCall.invoke<std::uint32_t>(init);
        Check(state.memory.read32(lockVa).value_or(1) == 0, "InitializeSRWLock zera o lock");
        const std::uint32_t acquire = Win32_ResolveImport("kernel32.dll", "AcquireSRWLockExclusive");
        const std::uint32_t release = Win32_ResolveImport("kernel32.dll", "ReleaseSRWLockExclusive");
        Call acq(state, stack);
        acq.arg(lockVa);
        acq.invoke<std::uint32_t>(acquire);
        Check(state.memory.read32(lockVa).value_or(0) == 1, "AcquireSRWLockExclusive marca o lock");
        Call rel(state, stack);
        rel.arg(lockVa);
        rel.invoke<std::uint32_t>(release);
        Check(state.memory.read32(lockVa).value_or(1) == 0, "ReleaseSRWLockExclusive libera o lock");
    }

    // --- 9. steam_api: ausencia de Steam relatada com honestidade -----------
    {
        const std::uint32_t init = Win32_ResolveImport("steam_api.dll", "SteamAPI_Init");
        Check(init != 0, "SteamAPI_Init resolvido");
        Call call(state, stack);
        Check(call.invoke<std::uint32_t>(init) == 0, "SteamAPI_Init devolve FALSE (sem Steam)");
    }

    // --- 10. user32: classe + janela reais ---------------------------------
    {
        const std::uint32_t name = WriteW(state, strings + 0x900, L"PES17Class");
        const std::uint32_t wndClass = data + 0x900;
        for (int i = 0; i < 48; ++i) state.memory.write8(wndClass + static_cast<std::uint32_t>(i), 0);
        state.memory.write32(wndClass + 0, 48);
        state.memory.write32(wndClass + 8, 0x00500000u);   // WndProc ficticio
        state.memory.write32(wndClass + 40, name);
        const std::uint32_t reg = Win32_ResolveImport("user32.dll", "RegisterClassExW");
        Call regCall(state, stack);
        regCall.arg(wndClass);
        const auto atom = regCall.invoke<std::uint32_t>(reg);
        Check(atom != 0, "RegisterClassExW devolve um atom");

        const std::uint32_t title = WriteW(state, strings + 0xA00, L"PES 2017");
        const std::uint32_t create = Win32_ResolveImport("user32.dll", "CreateWindowExW");
        Call createCall(state, stack);
        createCall.arg(0)      // param
                  .arg(0)      // instance
                  .arg(0)      // menu
                  .arg(0)      // parent
                  .arg(720)    // height
                  .arg(1280)   // width
                  .arg(0).arg(0)
                  .arg(0x00CF0000u)
                  .arg(title)
                  .arg(name)
                  .arg(0);     // exStyle
        const auto hwnd = createCall.invoke<std::uint32_t>(create);
        Check(hwnd != 0, "CreateWindowExW devolve HWND");

        const std::uint32_t lenThunk = Win32_ResolveImport("user32.dll", "GetWindowTextLengthW");
        Call lenCall(state, stack);
        lenCall.arg(hwnd);
        Check(lenCall.invoke<std::uint32_t>(lenThunk) == 8, "GetWindowTextLengthW == 8 (\"PES 2017\")");
    }

    std::printf("%d checks, %d falhas\n", g_checks, g_failures);
    if (g_failures == 0) std::printf("IMPORT ESSENTIALS PASSED\n");
    return g_failures == 0 ? 0 : 1;
}
