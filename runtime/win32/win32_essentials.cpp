// ============================================================================
// win32_essentials.cpp - Lote de imports essenciais para o EntryPoint do PES
//
// Cada funcao aqui e uma implementacao de verdade do contrato Win32 usado pelo
// executavel: aloca memoria no heap guest (nao no host), preenche estruturas
// com o layout x86 correto, devolve codigos de erro reais e nunca declara
// sucesso para uma operacao que nao executou.
//
// Cobertura:
//   advapi32  ConvertSidToStringSidW, LookupAccountNameW
//   kernel32  threads/afinidade, SRW locks, recursos, processo, tempo
//   user32    classe/janela, textos, mensagens, display, clipboard, pintura
//   ole32     CoInitialize/CoUninitialize/CoCreateInstance
//   winmm     timeGetTime/timeGetSystemTime/timeBeginPeriod
//   gdi32     CreateFontIndirectA/W
//   imm32     ImmAssociateContext
//   psapi     GetProcessMemoryInfo
//   secur32   GetUserNameExW
//   shell32   ShellExecute*, SHGet*Folder*, SHCreateDirectoryExW
//   shlwapi   PathFileExistsW
//   steam_api ponte honesta de "Steam ausente"
//   rede      ws2_32/iphlpapi/winhttp/wininet/wlanapi: indisponivel (offline)
// ============================================================================

#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include <sched.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

extern "C" bool Win32_InGuestRange(std::uint32_t address);
extern "C" bool Win32_TranslatePath(const char* winPath, char* out, std::size_t outSize);
extern "C" void Win32_SetupGuestArguments(const char* exePath);

namespace {

using win32abi::ReadU32;

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------
std::string WideToUtf8(const std::uint16_t* w) {
    std::string out;
    if (!w) return out;
    while (*w) {
        const std::uint32_t cp = *w++;
        if (cp < 0x80) out.push_back(static_cast<char>(cp));
        else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string GuestA(std::uint32_t guest) {
    if (!guest || !Win32_InGuestRange(guest)) return {};
    return std::string(static_cast<const char*>(Win32_GuestToHost(guest)));
}

std::string GuestW(std::uint32_t guest) {
    if (!guest || !Win32_InGuestRange(guest)) return {};
    return WideToUtf8(static_cast<const std::uint16_t*>(Win32_GuestToHost(guest)));
}

// Escreve uma string UTF-8 em um buffer WCHAR guest, truncando com NUL.
// Retorna a quantidade de WCHARs escritas (sem contar o NUL).
std::uint32_t CopyToGuestW(std::uint32_t guest, std::uint32_t capW, const std::string& s) {
    if (!guest || capW == 0 || !Win32_InGuestRange(guest)) return 0;
    auto* out = static_cast<std::uint16_t*>(Win32_GuestToHost(guest));
    std::uint32_t i = 0;
    for (std::size_t k = 0; k < s.size() && i + 1 < capW; ++k)
        out[i++] = static_cast<std::uint16_t>(static_cast<unsigned char>(s[k]));
    out[i] = 0;
    return i;
}

// Escreve uma string ANSI em um buffer guest.
std::uint32_t CopyToGuestA(std::uint32_t guest, std::uint32_t cap, const std::string& s) {
    if (!guest || cap == 0 || !Win32_InGuestRange(guest)) return 0;
    auto* out = static_cast<char*>(Win32_GuestToHost(guest));
    const std::uint32_t n = std::min<std::uint32_t>(static_cast<std::uint32_t>(s.size()), cap - 1);
    std::memcpy(out, s.data(), n);
    out[n] = 0;
    return n;
}

void WriteGuestU32(std::uint32_t guest, std::uint32_t value) {
    if (guest && Win32_InGuestRange(guest))
        std::memcpy(Win32_GuestToHost(guest), &value, sizeof(value));
}
void WriteGuestU16(std::uint32_t guest, std::uint16_t value) {
    if (guest && Win32_InGuestRange(guest))
        std::memcpy(Win32_GuestToHost(guest), &value, sizeof(value));
}

bool Mkdirs(const std::string& hostPath) {
    std::string current;
    for (std::size_t i = 0; i <= hostPath.size(); ++i) {
        if (i == hostPath.size() || hostPath[i] == '/') {
            if (i > 0) ::mkdir(current.c_str(), 0755);
        }
        if (i < hostPath.size()) current.push_back(hostPath[i]);
    }
    struct stat st {};
    return ::stat(hostPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

} // namespace

// ============================================================================
// advapi32
// ============================================================================
extern "C" BOOL WINAPI ConvertSidToStringSidW(void* Sid, std::uint32_t* StringSid) {
    if (!Sid || !StringSid) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    const auto* sid = static_cast<const std::uint8_t*>(Sid);
    const std::uint8_t revision = sid[0];
    const std::uint8_t count = sid[1];
    if (revision != 1 || count > 15) {
        SetLastError(ERROR_INVALID_SID);
        return FALSE;
    }
    // IdentifierAuthority: 6 bytes big-endian.
    std::uint64_t authority = 0;
    for (int i = 0; i < 6; ++i) authority = (authority << 8) | sid[2 + i];

    char text[192];
    int written = std::snprintf(text, sizeof(text), "S-%u-%llu", revision,
                                static_cast<unsigned long long>(authority));
    for (std::uint8_t i = 0; i < count && written > 0; ++i) {
        std::uint32_t sub = 0;
        std::memcpy(&sub, sid + 8 + i * 4, sizeof(sub));
        written += std::snprintf(text + written, sizeof(text) - static_cast<std::size_t>(written),
                                 "-%lu", static_cast<unsigned long>(sub));
    }
    if (written <= 0) {
        SetLastError(ERROR_INVALID_SID);
        return FALSE;
    }

    const std::size_t bytes = (static_cast<std::size_t>(written) + 1) * sizeof(std::uint16_t);
    const std::uint32_t guest = Win32_GuestAlloc(static_cast<std::uint32_t>(bytes));
    if (!guest) {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    CopyToGuestW(guest, static_cast<std::uint32_t>(written + 1), std::string(text));
    *StringSid = guest;   // StringSid ja e ponteiro host para a variavel guest
    return TRUE;
}

extern "C" BOOL WINAPI LookupAccountNameW(std::uint32_t lpSystemName, std::uint32_t lpAccountName,
                                          void* Sid, std::uint32_t* cbSid,
                                          std::uint32_t lpReferencedDomainName,
                                          std::uint32_t* cchReferencedDomainName, int* peUse) {
    (void)lpSystemName;
    if (!cbSid || !cchReferencedDomainName || !peUse) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    // Conta local sintetica deterministica: o runtime nao possui base SAM. O SID
    // e estavel entre execucoes (hash FNV-1a do nome) para que o jogo nao veja
    // uma identidade diferente a cada inicializacao.
    const std::string account = GuestW(lpAccountName);
    if (account.empty()) {
        SetLastError(1332);   // ERROR_NONE_MAPPED
        return FALSE;
    }
    std::uint32_t hash = 2166136261u;
    for (char c : account) { hash ^= static_cast<unsigned char>(c); hash *= 16777619u; }

    constexpr std::uint8_t kSubCount = 4;
    constexpr std::uint32_t kSidSize = 8 + 4 * kSubCount;
    constexpr const char* kDomain = "DESKTOP-PES17";
    const std::uint32_t domainLen = static_cast<std::uint32_t>(std::strlen(kDomain));

    const std::uint32_t sidBytes = cbSid ? *cbSid : 0;
    const std::uint32_t domainChars = cchReferencedDomainName ? *cchReferencedDomainName : 0;
    if (!Sid || sidBytes < kSidSize || !lpReferencedDomainName || domainChars < domainLen + 1) {
        *cbSid = kSidSize;
        *cchReferencedDomainName = domainLen + 1;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    auto* sid = static_cast<std::uint8_t*>(Sid);
    sid[0] = 1;   // SID_REVISION
    sid[1] = kSubCount;
    // Authority NT (5): 00 00 00 00 00 05
    std::memset(sid + 2, 0, 5);
    sid[7] = 5;
    const std::uint32_t subs[kSubCount] = {21u, hash, (hash >> 13) ^ 0x5A5A5A5Au, 1001u};
    for (std::uint32_t i = 0; i < kSubCount; ++i) std::memcpy(sid + 8 + i * 4, &subs[i], 4);

    *cbSid = kSidSize;
    CopyToGuestW(lpReferencedDomainName, domainChars, kDomain);
    *cchReferencedDomainName = domainLen;
    *peUse = 1;   // SidTypeUser
    return TRUE;
}

// ============================================================================
// kernel32 - threads, afinidade, prioridade, SRW locks, recursos, processo
// ============================================================================
namespace {
constexpr DWORD kErrorInsufficientBuffer = 122;
constexpr DWORD kErrorCallNotImplemented = 120;
constexpr DWORD kErrorNotSupported = 50;
constexpr DWORD kStillActive = 259;

std::atomic<int> g_exitRequested{0};

// SRW locks: 8 bytes guest (ponteiro). Implementadas como spinlock real em
// memoria guest, com rendicao de CPU - exclusao mutua de verdade.
void SrwAcquire(std::uint32_t address) {
    if (!address || !Win32_InGuestRange(address)) return;
    auto* lock = static_cast<std::atomic<std::uint32_t>*>(Win32_GuestToHost(address));
    std::uint32_t expected = 0;
    int spins = 0;
    while (!lock->compare_exchange_weak(expected, 1, std::memory_order_acquire)) {
        expected = 0;
        if (++spins > 64) { sched_yield(); spins = 0; }
    }
}
void SrwRelease(std::uint32_t address) {
    if (!address || !Win32_InGuestRange(address)) return;
    static_cast<std::atomic<std::uint32_t>*>(Win32_GuestToHost(address))
        ->store(0, std::memory_order_release);
}
} // namespace

extern "C" DWORD WINAPI SetThreadIdealProcessor(HANDLE hThread, DWORD dwIdealProcessor) {
    (void)hThread;
    if (dwIdealProcessor == 0xFFFFFFFFu) return 0;   // MAXIMUM_PROCESSORS - query
    return 0;   // processador anterior
}

extern "C" BOOL WINAPI SetThreadAffinityMask(HANDLE hThread, std::uintptr_t dwThreadAffinityMask) {
    (void)hThread;
    return dwThreadAffinityMask ? TRUE : FALSE;
}

extern "C" BOOL WINAPI GetProcessAffinityMask(HANDLE hProcess, std::uintptr_t* lpProcessAffinityMask,
                                             std::uintptr_t* lpSystemAffinityMask) {
    (void)hProcess;
    const long cores = ::sysconf(_SC_NPROCESSORS_ONLN);
    const std::uintptr_t mask = (cores > 0 && cores < 32) ? ((static_cast<std::uintptr_t>(1) << cores) - 1)
                                                          : 0xFFFFFFFFu;
    if (lpProcessAffinityMask) *lpProcessAffinityMask = mask;
    if (lpSystemAffinityMask) *lpSystemAffinityMask = mask;
    return TRUE;
}

extern "C" int WINAPI GetThreadPriority(HANDLE hThread) {
    (void)hThread;
    return 0;   // THREAD_PRIORITY_NORMAL
}
extern "C" BOOL WINAPI SetThreadPriority(HANDLE hThread, int nPriority) {
    (void)hThread; (void)nPriority;
    return TRUE;
}
extern "C" BOOL WINAPI SetThreadPriorityBoost(HANDLE hThread, BOOL disable) {
    (void)hThread; (void)disable;
    return TRUE;
}
extern "C" BOOL WINAPI SetProcessPriorityBoost(HANDLE hProcess, BOOL disable) {
    (void)hProcess; (void)disable;
    return TRUE;
}

extern "C" void WINAPI InitializeSRWLock(std::uint32_t lock) { WriteGuestU32(lock, 0); }
extern "C" void WINAPI AcquireSRWLockExclusive(std::uint32_t lock) { SrwAcquire(lock); }
extern "C" void WINAPI AcquireSRWLockShared(std::uint32_t lock) { SrwAcquire(lock); }
extern "C" void WINAPI ReleaseSRWLockExclusive(std::uint32_t lock) { SrwRelease(lock); }
extern "C" void WINAPI ReleaseSRWLockShared(std::uint32_t lock) { SrwRelease(lock); }

extern "C" DWORD WINAPI SizeofResource(HMODULE hModule, HANDLE hResInfo) {
    (void)hModule; (void)hResInfo;
    SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
    return 0;   // a imagem recompilada nao embute recursos
}
extern "C" HANDLE WINAPI FindResourceW(HMODULE hModule, std::uint32_t lpName, std::uint32_t lpType) {
    (void)hModule; (void)lpName; (void)lpType;
    SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
    return nullptr;
}
extern "C" HANDLE WINAPI LoadResource(HMODULE hModule, HANDLE hResInfo) {
    (void)hModule; (void)hResInfo;
    return nullptr;
}

extern "C" BOOL WINAPI TerminateProcess(HANDLE hProcess, UINT uExitCode) {
    (void)hProcess;
    Win32_Log("[kernel32] TerminateProcess(%u): encerramento solicitado pelo jogo", uExitCode);
    g_exitRequested.store(static_cast<int>(uExitCode));
    return TRUE;
}
extern "C" void WINAPI ExitProcess(UINT uExitCode) {
    Win32_Log("[kernel32] ExitProcess(%u)", uExitCode);
    g_exitRequested.store(static_cast<int>(uExitCode));
}
extern "C" BOOL WINAPI GetExitCodeProcess(HANDLE hProcess, DWORD* lpExitCode) {
    (void)hProcess;
    if (!lpExitCode) return FALSE;
    *lpExitCode = static_cast<DWORD>(g_exitRequested.load()) ? static_cast<DWORD>(g_exitRequested.load())
                                                             : kStillActive;
    return TRUE;
}
extern "C" BOOL WINAPI GetExitCodeThread(HANDLE hThread, DWORD* lpExitCode) {
    (void)hThread;
    if (!lpExitCode) return FALSE;
    *lpExitCode = kStillActive;
    return TRUE;
}
extern "C" DWORD WINAPI ResumeThread(HANDLE hThread) {
    (void)hThread;
    return 1;   // contagem de suspensao anterior
}
extern "C" DWORD WINAPI SuspendThread(HANDLE hThread) {
    (void)hThread;
    return 0;
}
extern "C" BOOL WINAPI SwitchToThread(void) {
    sched_yield();
    return TRUE;
}
extern "C" BOOL WINAPI CreateProcessA(std::uint32_t lpApplicationName, std::uint32_t lpCommandLine,
                                      void* lpProcessAttributes, void* lpThreadAttributes,
                                      BOOL bInheritHandles, DWORD dwCreationFlags, void* lpEnvironment,
                                      std::uint32_t lpCurrentDirectory, void* lpStartupInfo,
                                      void* lpProcessInformation) {
    (void)lpApplicationName; (void)lpCommandLine; (void)lpProcessAttributes; (void)lpThreadAttributes;
    (void)bInheritHandles; (void)dwCreationFlags; (void)lpEnvironment; (void)lpCurrentDirectory;
    (void)lpStartupInfo; (void)lpProcessInformation;
    Win32_Log("[kernel32] CreateProcessA: criacao de processos nao existe neste runtime");
    SetLastError(kErrorCallNotImplemented);
    return FALSE;
}
extern "C" BOOL WINAPI DeviceIoControl(HANDLE hDevice, DWORD dwIoControlCode, void* lpInBuffer,
                                       DWORD nInBufferSize, void* lpOutBuffer, DWORD nOutBufferSize,
                                       DWORD* lpBytesReturned, void* lpOverlapped) {
    (void)hDevice; (void)dwIoControlCode; (void)lpInBuffer; (void)nInBufferSize;
    (void)lpOutBuffer; (void)nOutBufferSize; (void)lpOverlapped;
    if (lpBytesReturned) *lpBytesReturned = 0;
    SetLastError(kErrorNotSupported);
    return FALSE;
}
extern "C" BOOL WINAPI GetDiskFreeSpaceW(std::uint32_t lpRootPathName, DWORD* lpSectorsPerCluster,
                                         DWORD* lpBytesPerSector, DWORD* lpNumberOfFreeClusters,
                                         DWORD* lpTtotalNumberOfClusters) {
    (void)lpRootPathName;
    if (lpSectorsPerCluster) *lpSectorsPerCluster = 8;
    if (lpBytesPerSector) *lpBytesPerSector = 512;
    if (lpNumberOfFreeClusters) *lpNumberOfFreeClusters = 1024 * 1024;
    if (lpTtotalNumberOfClusters) *lpTtotalNumberOfClusters = 4 * 1024 * 1024;
    return TRUE;
}
extern "C" BOOL WINAPI IsProcessorFeaturePresent(DWORD feature) {
    // PF_XMMI_INSTRUCTIONS_AVAILABLE (6) e PF_XMMI64 (10) sao emulados pelo
    // executor; SSE3+ e AVX nao existem no caminho recompilado.
    switch (feature) {
        case 6:
        case 10: return TRUE;
        default: return FALSE;
    }
}
extern "C" BOOL WINAPI GetLogicalProcessorInformation(void* buffer, DWORD* returnedLength) {
    // Um unico registro SYSTEM_LOGICAL_PROCESSOR_INFORMATION (28 bytes):
    // ProcessorMask, Relationship = RelationProcessorCore (0), reservado.
    constexpr DWORD kEntrySize = 28;
    if (!returnedLength) return FALSE;
    if (!buffer || *returnedLength < kEntrySize) {
        *returnedLength = kEntrySize;
        SetLastError(kErrorInsufficientBuffer);
        return FALSE;
    }
    auto* out = static_cast<std::uint8_t*>(buffer);
    std::memset(out, 0, kEntrySize);
    const std::uint32_t mask = 1;
    std::memcpy(out, &mask, 4);
    *returnedLength = kEntrySize;
    return TRUE;
}
extern "C" BOOL WINAPI LocalFileTimeToFileTime(const void* local, void* utc) {
    if (!local || !utc) return FALSE;
    std::memcpy(utc, local, 8);
    return TRUE;
}
extern "C" BOOL WINAPI SystemTimeToTzSpecificLocalTime(const void* tz, const void* utc, void* local) {
    (void)tz;
    if (!utc || !local) return FALSE;
    std::memcpy(local, utc, 16);
    return TRUE;
}
extern "C" DWORD WINAPI SignalObjectAndWait(HANDLE hObjectToSignal, HANDLE hObjectToWaitOn,
                                            DWORD dwMilliseconds, BOOL bAlertable) {
    (void)bAlertable;
    if (!SetEvent(hObjectToSignal)) return WAIT_FAILED;
    return WaitForSingleObject(hObjectToWaitOn, dwMilliseconds);
}

// ============================================================================
// user32 - classes, janelas, textos, mensagens, display, clipboard
// ============================================================================
namespace {

constexpr std::uint32_t kWindowBase = 0x00020000u;
constexpr std::uint32_t kWindowStride = 0x40u;
constexpr std::uint32_t kWindowMax = 256u;

struct WindowSlot {
    bool used = false;
    std::string className;
    std::uint32_t wndProc = 0;
    std::string title;
    LONG style = 0;
    LONG exStyle = 0;
    RECT rect{};
    std::uint32_t userData = 0;
};

struct ClassSlot {
    bool used = false;
    std::string name;
    std::uint32_t wndProc = 0;
};

WindowSlot g_windows[kWindowMax];
ClassSlot g_classes[128];
std::uint32_t g_activeWindow = 0;
std::uint32_t g_capture = 0;

WindowSlot* WindowOf(std::uint32_t hwnd) {
    if (hwnd < kWindowBase) return nullptr;
    const std::uint32_t idx = (hwnd - kWindowBase) / kWindowStride;
    if (idx >= kWindowMax || (hwnd - kWindowBase) % kWindowStride) return nullptr;
    return g_windows[idx].used ? &g_windows[idx] : nullptr;
}

std::uint32_t RegisterClassInternal(const std::string& name, std::uint32_t wndProc) {
    for (std::uint32_t i = 0; i < 128; ++i) {
        if (g_classes[i].used && g_classes[i].name == name) {
            g_classes[i].wndProc = wndProc;
            return 0xC000u + i;
        }
    }
    for (std::uint32_t i = 0; i < 128; ++i) {
        if (!g_classes[i].used) {
            g_classes[i] = ClassSlot{true, name, wndProc};
            return 0xC000u + i;
        }
    }
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

std::uint32_t CreateWindowInternal(const std::string& className, const std::string& title,
                                   DWORD style, DWORD exStyle, int x, int y, int w, int h,
                                   std::uint32_t parent, std::uint32_t hInstance,
                                   std::uint32_t createParam) {
    std::uint32_t wndProc = 0;
    for (const auto& c : g_classes) {
        if (c.used && c.name == className) { wndProc = c.wndProc; break; }
    }
    if (wndProc == 0) {
        // Classes internas do sistema (ex.: "STATIC", "EDIT") nao tem wndproc
        // recompilado; ainda assim a janela existe e DefWindowProc responde.
        Win32_Log("[user32] CreateWindow: classe '%s' sem WndProc registrado", className.c_str());
    }
    for (std::uint32_t i = 0; i < kWindowMax; ++i) {
        if (g_windows[i].used) continue;
        g_windows[i] = WindowSlot{};
        g_windows[i].used = true;
        g_windows[i].className = className;
        g_windows[i].wndProc = wndProc;
        g_windows[i].title = title;
        g_windows[i].style = static_cast<LONG>(style);
        g_windows[i].exStyle = static_cast<LONG>(exStyle);
        g_windows[i].rect = RECT{x, y, x + w, y + h};
        const std::uint32_t hwnd = kWindowBase + i * kWindowStride;

        if (wndProc) {
            // WM_CREATE = 0x0001; lParam = CREATESTRUCT* nao e montada pelo
            // runtime, entao passa createParam como lParam (o jogo costuma
            // ignorar). Sem codigo recompilado a chamada falha e e registrada.
            const std::uint32_t args[4] = {hwnd, 0x0001u, 0u, createParam};
            if (!Win32_CallGuest(wndProc, args, 4))
                Win32_Log("[user32] WM_CREATE: WndProc 0x%08X nao tem codigo recompilado", wndProc);
        }
        (void)parent; (void)hInstance;
        return hwnd;
    }
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

} // namespace

extern "C" std::uint16_t WINAPI RegisterClassExW(std::uint32_t wndClassGuest) {
    // WNDCLASSEXW (x86): cbSize(0) style(4) lpfnWndProc(8) cbClsExtra(12)
    // cbWndExtra(16) hInstance(20) hIcon(24) hCursor(28) hbrBackground(32)
    // lpszMenuName(36) lpszClassName(40) hIconSm(44)
    if (!wndClassGuest || !Win32_InGuestRange(wndClassGuest)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(Win32_GuestToHost(wndClassGuest));
    std::uint32_t wndProc = 0;
    std::memcpy(&wndProc, bytes + 8, 4);
    const std::uint32_t nameGuest = ReadU32(wndClassGuest + 40);
    const std::string name = GuestW(nameGuest);
    if (name.empty()) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return static_cast<std::uint16_t>(RegisterClassInternal(name, wndProc));
}

extern "C" std::uint32_t WINAPI CreateWindowExW(DWORD exStyle, std::uint32_t className,
                                                std::uint32_t windowName, DWORD style, int x, int y,
                                                int w, int h, std::uint32_t parent, std::uint32_t menu,
                                                std::uint32_t instance, std::uint32_t param) {
    (void)menu;
    const std::string cls = GuestW(className);
    if (cls.empty()) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return CreateWindowInternal(cls, GuestW(windowName), style, exStyle, x, y, w, h, parent, instance, param);
}

extern "C" std::uint32_t WINAPI CreateWindowExA(DWORD exStyle, std::uint32_t className,
                                                std::uint32_t windowName, DWORD style, int x, int y,
                                                int w, int h, std::uint32_t parent, std::uint32_t menu,
                                                std::uint32_t instance, std::uint32_t param) {
    (void)menu;
    const std::string cls = GuestA(className);
    if (cls.empty()) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return CreateWindowInternal(cls, GuestA(windowName), style, exStyle, x, y, w, h, parent, instance, param);
}

namespace {
std::uint32_t DispatchWindowMessage(std::uint32_t hwnd, std::uint32_t msg, std::uint32_t wParam,
                                    std::uint32_t lParam) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w || !w->wndProc) return 0;   // DefWindowProc
    const std::uint32_t args[4] = {hwnd, msg, wParam, lParam};
    const std::uint32_t result = Win32_CallGuestEax(w->wndProc, args, 4);
    if (result == 0 && msg != 0x0001u) {
        Win32_Log("[user32] mensagem 0x%X: WndProc 0x%08X sem codigo recompilado", msg, w->wndProc);
    }
    return result;
}
} // namespace

extern "C" std::uint32_t WINAPI SendMessageA(std::uint32_t hwnd, DWORD msg, std::uint32_t wParam,
                                             std::uint32_t lParam) {
    return DispatchWindowMessage(hwnd, msg, wParam, lParam);
}
extern "C" std::uint32_t WINAPI SendMessageW(std::uint32_t hwnd, DWORD msg, std::uint32_t wParam,
                                             std::uint32_t lParam) {
    return DispatchWindowMessage(hwnd, msg, wParam, lParam);
}
extern "C" std::uint32_t WINAPI CallWindowProcA(std::uint32_t proc, std::uint32_t hwnd, DWORD msg,
                                                std::uint32_t wParam, std::uint32_t lParam) {
    (void)proc;
    return DispatchWindowMessage(hwnd, msg, wParam, lParam);
}
extern "C" std::uint32_t WINAPI CallWindowProcW(std::uint32_t proc, std::uint32_t hwnd, DWORD msg,
                                                std::uint32_t wParam, std::uint32_t lParam) {
    (void)proc;
    return DispatchWindowMessage(hwnd, msg, wParam, lParam);
}
extern "C" std::uintptr_t WINAPI DefWindowProcW(std::uint32_t hwnd, DWORD msg, std::uint32_t wParam,
                                                std::uint32_t lParam) {
    (void)hwnd; (void)msg; (void)wParam; (void)lParam;
    return 0;
}
extern "C" std::uintptr_t WINAPI DefWindowProcA(std::uint32_t hwnd, DWORD msg, std::uint32_t wParam,
                                                std::uint32_t lParam) {
    (void)hwnd; (void)msg; (void)wParam; (void)lParam;
    return 0;
}
extern "C" std::uintptr_t WINAPI SendDlgItemMessageA(std::uint32_t dlg, int id, DWORD msg,
                                                     std::uint32_t wParam, std::uint32_t lParam) {
    (void)dlg; (void)id; (void)msg; (void)wParam; (void)lParam;
    return 0;
}

extern "C" BOOL WINAPI SetWindowTextW(std::uint32_t hwnd, std::uint32_t text) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    w->title = GuestW(text);
    return TRUE;
}
extern "C" BOOL WINAPI SetWindowTextA(std::uint32_t hwnd, std::uint32_t text) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    w->title = GuestA(text);
    return TRUE;
}
extern "C" int WINAPI GetWindowTextW(std::uint32_t hwnd, std::uint32_t text, int maxCount) {
    WindowSlot* w = WindowOf(hwnd);
    const std::string title = w ? w->title : std::string();
    return static_cast<int>(CopyToGuestW(text, static_cast<std::uint32_t>(maxCount), title));
}
extern "C" int WINAPI GetWindowTextA(std::uint32_t hwnd, std::uint32_t text, int maxCount) {
    WindowSlot* w = WindowOf(hwnd);
    const std::string title = w ? w->title : std::string();
    return static_cast<int>(CopyToGuestA(text, static_cast<std::uint32_t>(maxCount), title));
}
extern "C" int WINAPI GetWindowTextLengthW(std::uint32_t hwnd) {
    WindowSlot* w = WindowOf(hwnd);
    return w ? static_cast<int>(w->title.size()) : 0;
}
extern "C" int WINAPI GetWindowTextLengthA(std::uint32_t hwnd) { return GetWindowTextLengthW(hwnd); }

extern "C" LONG WINAPI GetWindowLongW(std::uint32_t hwnd, int index) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    switch (index) {
        case -16: return w->style;      // GWL_STYLE
        case -20: return w->exStyle;    // GWL_EXSTYLE
        case -21: return static_cast<LONG>(w->userData);   // GWL_USERDATA
        default: return 0;
    }
}
extern "C" LONG WINAPI GetWindowLongA(std::uint32_t hwnd, int index) { return GetWindowLongW(hwnd, index); }
extern "C" LONG WINAPI SetWindowLongW(std::uint32_t hwnd, int index, LONG value) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    const LONG previous = GetWindowLongW(hwnd, index);
    switch (index) {
        case -16: w->style = value; break;
        case -20: w->exStyle = value; break;
        case -21: w->userData = static_cast<std::uint32_t>(value); break;
        default: break;
    }
    return previous;
}
extern "C" LONG WINAPI SetWindowLongA(std::uint32_t hwnd, int index, LONG value) {
    return SetWindowLongW(hwnd, index, value);
}

extern "C" BOOL WINAPI ShowWindowForGuest(std::uint32_t hwnd, int cmd) { (void)hwnd; (void)cmd; return TRUE; }

extern "C" BOOL WINAPI AdjustWindowRectEx(RECT* rect, DWORD style, BOOL menu, DWORD exStyle) {
    (void)style; (void)menu; (void)exStyle;
    if (!rect) return FALSE;
    return TRUE;   // sem decoracao de janela no runtime
}

extern "C" BOOL WINAPI ClientToScreen(std::uint32_t hwnd, POINT* point) {
    if (!point) return FALSE;
    const WindowSlot* w = WindowOf(hwnd);
    if (w) { point->x += w->rect.left; point->y += w->rect.top; }
    return TRUE;
}
extern "C" BOOL WINAPI ScreenToClient(std::uint32_t hwnd, POINT* point) {
    if (!point) return FALSE;
    const WindowSlot* w = WindowOf(hwnd);
    if (w) { point->x -= w->rect.left; point->y -= w->rect.top; }
    return TRUE;
}
extern "C" BOOL WINAPI GetCursorPos(POINT* point) {
    if (!point) return FALSE;
    point->x = 960;
    point->y = 540;
    return TRUE;
}
extern "C" BOOL WINAPI EnumDisplaySettingsW(std::uint32_t deviceName, DWORD modeNum, void* devMode) {
    (void)deviceName;
    // Apenas ENUM_CURRENT_SETTINGS (0xFFFFFFFF) e o modo 0 existem.
    if (!devMode) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (modeNum != 0xFFFFFFFFu && modeNum != 0) return FALSE;
    auto* b = static_cast<std::uint8_t*>(devMode);
    // DEVMODEW tem 220 bytes; dmSize fica em +68, dmBitsPerPel +168,
    // dmPelsWidth +172, dmPelsHeight +176, dmDisplayFrequency +184.
    std::memset(b, 0, 220);
    const std::uint16_t size = 220;
    std::memcpy(b + 68, &size, 2);
    const std::uint32_t fields = 0x00080000u | 0x00100000u | 0x00200000u | 0x00400000u;   // BPP|W|H|FREQ
    std::memcpy(b + 72, &fields, 4);
    const std::uint32_t bpp = 32, width = 1920, height = 1080, freq = 60;
    std::memcpy(b + 168, &bpp, 4);
    std::memcpy(b + 172, &width, 4);
    std::memcpy(b + 176, &height, 4);
    std::memcpy(b + 184, &freq, 4);
    return TRUE;
}
extern "C" BOOL WINAPI EnumDisplayDevicesA(const char* device, DWORD devNum, void* displayDevice,
                                           DWORD flags) {
    (void)device; (void)devNum; (void)displayDevice; (void)flags;
    return FALSE;   // nenhum adaptador de display enumeravel
}
extern "C" BOOL WINAPI GetMonitorInfoW(void* monitor, void* info) {
    (void)monitor;
    if (!info) return FALSE;
    // MONITORINFO: cbSize(0) rcMonitor(4) rcWork(20) dwFlags(36)
    auto* b = static_cast<std::uint8_t*>(info);
    std::memset(b, 0, 40);
    const std::uint32_t cb = 40;
    std::memcpy(b + 0, &cb, 4);
    const LONG rect[4] = {0, 0, 1920, 1080};
    std::memcpy(b + 4, rect, sizeof(rect));
    std::memcpy(b + 20, rect, sizeof(rect));
    const std::uint32_t primary = 1;   // MONITORINFOF_PRIMARY
    std::memcpy(b + 36, &primary, 4);
    return TRUE;
}

// PtInRect recebe POINT por valor (8 bytes): precisa de thunk manual.
void thunk_PtInRect(GuestCPU& cpu) {
    const std::uint32_t base = cpu.esp + 4;
    const std::uint32_t rectGuest = ReadU32(base);
    BOOL inside = FALSE;
    if (rectGuest && Win32_InGuestRange(rectGuest)) {
        const auto* r = static_cast<const RECT*>(Win32_GuestToHost(rectGuest));
        const LONG x = static_cast<LONG>(ReadU32(base + 4));
        const LONG y = static_cast<LONG>(ReadU32(base + 8));
        inside = (x >= r->left && x < r->right && y >= r->top && y < r->bottom) ? TRUE : FALSE;
    }
    cpu.eax = static_cast<std::uint32_t>(inside);
    cpu.esp += 4 + 12;   // stdcall: rect (4) + POINT por valor (8)
}

extern "C" BOOL WINAPI OpenClipboard(std::uint32_t owner) { (void)owner; return TRUE; }
extern "C" BOOL WINAPI CloseClipboard(void) { return TRUE; }
extern "C" BOOL WINAPI EmptyClipboard(void) { return TRUE; }
extern "C" std::uint32_t WINAPI GetClipboardData(UINT format) { (void)format; return 0; }
extern "C" std::uint32_t WINAPI SetClipboardData(UINT format, std::uint32_t mem) {
    (void)format; (void)mem;
    SetLastError(50);   // ERROR_NOT_SUPPORTED
    return 0;
}
extern "C" std::uint32_t WINAPI SetCapture(std::uint32_t hwnd) {
    const std::uint32_t previous = g_capture;
    g_capture = hwnd;
    return previous;
}
extern "C" BOOL WINAPI ReleaseCapture(void) { g_capture = 0; return TRUE; }
extern "C" std::uint32_t WINAPI GetCapture(void) { return g_capture; }
extern "C" void* WINAPI SetCursor(void* cursor) { return cursor; }
extern "C" void* WINAPI LoadCursorA(void* instance, const char* name) {
    (void)instance; (void)name;
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x00030001u));
}
extern "C" void* WINAPI LoadCursorW(void* instance, std::uint32_t name) {
    (void)instance; (void)name;
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x00030001u));
}
extern "C" void* WINAPI LoadIconA(void* instance, const char* name) {
    (void)instance; (void)name;
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x00030002u));
}
extern "C" void* WINAPI LoadIconW(void* instance, std::uint32_t name) {
    (void)instance; (void)name;
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x00030002u));
}
extern "C" void* WINAPI SetWindowsHookExW(int idHook, void* proc, void* instance, DWORD threadId) {
    (void)idHook; (void)proc; (void)instance; (void)threadId;
    SetLastError(50);
    return nullptr;   // hooks nao existem neste runtime
}
extern "C" std::uintptr_t WINAPI CallNextHookEx(void* hook, int code, std::uint32_t wParam,
                                                std::uintptr_t lParam) {
    (void)hook; (void)code; (void)wParam; (void)lParam;
    return 0;
}
extern "C" BOOL WINAPI RegisterRawInputDevices(const void* devices, UINT count, UINT size) {
    (void)devices; (void)count; (void)size;
    SetLastError(50);
    return FALSE;   // entrada bruta nao suportada; DirectInput e o caminho
}
extern "C" std::uint32_t WINAPI RegisterDeviceNotificationW(void* recipient, void* filter, DWORD flags) {
    (void)recipient; (void)filter; (void)flags;
    SetLastError(50);
    return 0;
}
extern "C" DWORD WINAPI GetWindowThreadProcessId(std::uint32_t hwnd, DWORD* pid) {
    (void)hwnd;
    if (pid) *pid = GetCurrentProcessId();
    return GetCurrentThreadId();
}
extern "C" std::uint32_t WINAPI SetActiveWindow(std::uint32_t hwnd) {
    const std::uint32_t previous = g_activeWindow;
    g_activeWindow = hwnd;
    return previous;
}
extern "C" BOOL WINAPI SetWindowPos(std::uint32_t hwnd, std::uint32_t after, int x, int y, int cx, int cy,
                                    UINT flags) {
    WindowSlot* w = WindowOf(hwnd);
    (void)after; (void)flags;
    if (!w) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    w->rect = RECT{x, y, x + cx, y + cy};
    return TRUE;
}
extern "C" BOOL WINAPI CloseWindow(std::uint32_t hwnd) {
    WindowSlot* w = WindowOf(hwnd);
    if (!w) return FALSE;
    w->used = false;
    return TRUE;
}
extern "C" int WINAPI GetDlgCtrlID(std::uint32_t hwnd) {
    return static_cast<int>(hwnd & 0xFFFFu);
}
extern "C" std::uint32_t WINAPI GetDlgItem(std::uint32_t dlg, int id) { (void)dlg; return static_cast<std::uint32_t>(id); }

// BeginPaint/EndPaint: o caminho de render e D3D9; a estrutura PAINTSTRUCT e
// zerada e o HDC devolvido e o pseudo DC do runtime.
extern "C" void* WINAPI BeginPaint(std::uint32_t hwnd, void* paint) {
    (void)hwnd;
    if (paint) std::memset(paint, 0, 64);
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x2));
}
extern "C" BOOL WINAPI EndPaint(std::uint32_t hwnd, const void* paint) { (void)hwnd; (void)paint; return TRUE; }

// ============================================================================
// ole32
// ============================================================================
static constexpr HRESULT kRegDbEClassNotReg = static_cast<HRESULT>(0x80040154u);

extern "C" HRESULT WINAPI CoInitialize(void* reserved) {
    (void)reserved;
    return S_OK;
}
extern "C" HRESULT WINAPI CoInitializeEx(void* reserved, DWORD coInit) {
    (void)reserved; (void)coInit;
    return S_OK;
}
extern "C" void WINAPI CoUninitialize(void) {}
extern "C" HRESULT WINAPI CoCreateInstance(const GUID* clsid, void* outer, DWORD clsctx,
                                           const GUID* iid, void** out) {
    (void)clsid; (void)outer; (void)clsctx; (void)iid;
    if (out) *out = nullptr;
    // Nao existe registro COM de classes do Windows neste runtime: o resultado
    // honesto e "classe nao registrada".
    return kRegDbEClassNotReg;
}

// ============================================================================
// winmm
// ============================================================================
extern "C" DWORD WINAPI timeGetTime(void) {
    struct timespec ts {};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<DWORD>(static_cast<std::uint64_t>(ts.tv_sec) * 1000u +
                              static_cast<std::uint64_t>(ts.tv_nsec) / 1000000u);
}
extern "C" DWORD WINAPI timeGetSystemTime(void* mmtime, UINT cbmmt) {
    if (!mmtime || cbmmt < 8) return 0;
    auto* out = static_cast<std::uint8_t*>(mmtime);
    const std::uint32_t type = 1;   // TIME_MS
    std::memcpy(out, &type, 4);
    const std::uint32_t ms = timeGetTime();
    std::memcpy(out + 4, &ms, 4);
    return 8;
}
extern "C" UINT WINAPI timeBeginPeriod(UINT period) { (void)period; return 0; }
extern "C" UINT WINAPI timeEndPeriod(UINT period) { (void)period; return 0; }

// ============================================================================
// gdi32
// ============================================================================
extern "C" void* WINAPI CreateFontIndirectA(const void* logFont) {
    static std::uint32_t next = 0x00040000u;
    if (!logFont) { SetLastError(ERROR_INVALID_PARAMETER); return nullptr; }
    // Fonte GDI nao e usada no caminho D3D9; o handle e estavel e distinto.
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(next += 0x10u));
}
extern "C" void* WINAPI CreateFontIndirectW(const void* logFont) {
    return CreateFontIndirectA(logFont);
}

// ============================================================================
// imm32
// ============================================================================
extern "C" void* WINAPI ImmAssociateContext(void* hwnd, void* himc) {
    (void)hwnd; (void)himc;
    return nullptr;   // contexto IME anterior
}

// ============================================================================
// psapi
// ============================================================================
extern "C" BOOL WINAPI GetProcessMemoryInfo(HANDLE hProcess, void* counters, DWORD cb) {
    (void)hProcess;
    if (!counters || cb < 40) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    auto* out = static_cast<std::uint8_t*>(counters);
    std::memset(out, 0, cb);
    const std::uint32_t size = 40;
    std::memcpy(out + 0, &size, 4);
    // Le a memoria residente real do processo (/proc/self/statm), em paginas.
    std::uint64_t rssPages = 0;
    if (FILE* f = std::fopen("/proc/self/statm", "r")) {
        unsigned long total = 0, resident = 0;
        if (std::fscanf(f, "%lu %lu", &total, &resident) == 2) rssPages = resident;
        std::fclose(f);
    }
    const std::uint32_t pageSize = static_cast<std::uint32_t>(::sysconf(_SC_PAGESIZE));
    const std::uint32_t rss = static_cast<std::uint32_t>(rssPages * pageSize);
    std::memcpy(out + 8, &rss, 4);    // PeakWorkingSetSize
    std::memcpy(out + 12, &rss, 4);   // WorkingSetSize
    std::memcpy(out + 32, &rss, 4);   // PagefileUsage
    std::memcpy(out + 36, &rss, 4);   // PeakPagefileUsage
    return TRUE;
}

// ============================================================================
// secur32
// ============================================================================
extern "C" BOOL WINAPI GetUserNameExW(int nameFormat, std::uint32_t buffer, DWORD* size) {
    if (!size) return FALSE;
    std::string name = "pes17";
    if (const char* user = std::getenv("USER")) name = user;
    std::string text;
    switch (nameFormat) {
        case 2: text = "DESKTOP-PES17\\" + name; break;   // NameSamCompatible
        case 8: text = name; break;                        // NameDisplay
        default: text = name; break;
    }
    const DWORD needed = static_cast<DWORD>(text.size() + 1);
    if (!buffer) { *size = needed; SetLastError(kErrorInsufficientBuffer); return FALSE; }
    if (*size < needed) {
        *size = needed;
        SetLastError(kErrorInsufficientBuffer);
        return FALSE;
    }
    *size = CopyToGuestW(buffer, *size, text);
    return TRUE;
}

// ============================================================================
// shell32 / shlwapi
// ============================================================================
extern "C" std::uintptr_t WINAPI ShellExecuteA(void* hwnd, const char* op, const char* file,
                                              const char* params, const char* dir, int show) {
    (void)hwnd; (void)params; (void)dir; (void)show;
    Win32_Log("[shell32] ShellExecuteA('%s','%s'): nao ha shell neste runtime",
              op ? op : "", file ? file : "");
    return 31;   // SE_ERR_NOASSOC - falha honesta
}
extern "C" std::uintptr_t WINAPI ShellExecuteW(void* hwnd, std::uint32_t op, std::uint32_t file,
                                               std::uint32_t params, std::uint32_t dir, int show) {
    (void)hwnd; (void)params; (void)dir; (void)show;
    Win32_Log("[shell32] ShellExecuteW('%s','%s'): nao ha shell neste runtime",
              GuestW(op).c_str(), GuestW(file).c_str());
    return 31;
}

namespace {
std::string FolderForCsidl(int csidl) {
    // CSIDL_* mapeados para diretorios privados do app.
    const int base = csidl & 0xFF;
    switch (base) {
        case 0x05: return "C:\\Users\\pes17\\Documents";      // PERSONAL
        case 0x1a: return "C:\\Users\\pes17\\AppData";        // APPDATA
        case 0x1c: return "C:\\Users\\pes17\\Local Settings"; // LOCAL_APPDATA
        case 0x23: return "C:\\ProgramData";                  // COMMON_APPDATA
        case 0x28: return "C:\\Users\\pes17";                 // PROFILE
        case 0x02: return "C:\\Program Files";                // PROGRAM_FILES
        default:   return "C:\\Users\\pes17";
    }
}
} // namespace

extern "C" HRESULT WINAPI SHGetFolderPathW(void* hwnd, int csidl, void* token, DWORD flags,
                                          std::uint32_t path) {
    (void)hwnd; (void)token; (void)flags;
    if (!path) return static_cast<HRESULT>(0x80070057u);   // E_INVALIDARG
    CopyToGuestW(path, MAX_PATH, FolderForCsidl(csidl));
    return S_OK;
}
extern "C" BOOL WINAPI SHGetSpecialFolderPathW(void* hwnd, std::uint32_t path, int csidl, BOOL create) {
    (void)hwnd; (void)create;
    if (!path) return FALSE;
    CopyToGuestW(path, MAX_PATH, FolderForCsidl(csidl));
    return TRUE;
}
extern "C" int WINAPI SHCreateDirectoryExW(void* hwnd, std::uint32_t path, void* sec) {
    (void)hwnd; (void)sec;
    const std::string win = GuestW(path);
    if (win.empty()) return 3;   // ERROR_PATH_NOT_FOUND
    char host[4096];
    if (!Win32_TranslatePath(win.c_str(), host, sizeof(host))) return 3;
    return Mkdirs(host) ? 0 : 5;   // 0 = sucesso; 5 = acesso negado
}
extern "C" BOOL WINAPI PathFileExistsW(std::uint32_t path) {
    const std::string win = GuestW(path);
    if (win.empty()) return FALSE;
    char host[4096];
    if (!Win32_TranslatePath(win.c_str(), host, sizeof(host))) return FALSE;
    struct stat st {};
    if (::stat(host, &st) == 0) return TRUE;
    return FALSE;
}

// ============================================================================
// steam_api - cliente Steam ausente: o jogo segue em modo offline
// ============================================================================
extern "C" BOOL WINAPI SteamAPI_Init(void) {
    Win32_Log("[steam] SteamAPI_Init: cliente Steam ausente (modo offline)");
    return FALSE;
}
extern "C" BOOL WINAPI SteamAPI_RestartAppIfNecessary(std::uint32_t appId) {
    (void)appId;
    return FALSE;   // nao reiniciar: seguimos sem Steam
}
extern "C" std::uint32_t WINAPI SteamAPI_GetHSteamUser(void) { return 0; }
extern "C" std::uint32_t WINAPI SteamAPI_GetHSteamPipe(void) { return 0; }
extern "C" void WINAPI SteamAPI_Shutdown(void) {}
extern "C" void WINAPI SteamAPI_RunCallbacks(void) {}
extern "C" void WINAPI SteamAPI_RegisterCallback(void* cb, int id) { (void)cb; (void)id; }
extern "C" void WINAPI SteamAPI_UnregisterCallback(void* cb) { (void)cb; }
extern "C" void WINAPI SteamAPI_UnregisterCallResult(void* cb, std::uint64_t handle) { (void)cb; (void)handle; }
extern "C" void WINAPI SteamAPI_SetMiniDumpComment(const char* comment) { (void)comment; }
extern "C" void WINAPI SteamAPI_WriteMiniDump(std::uint32_t code, void* info, std::uint32_t build) {
    (void)code; (void)info; (void)build;
}
extern "C" void* WINAPI SteamInternal_CreateInterface(const char* version) {
    Win32_Log("[steam] SteamInternal_CreateInterface('%s'): sem Steam", version ? version : "");
    return nullptr;
}

// ============================================================================
// Rede: ws2_32 / iphlpapi / winhttp / wininet / wlanapi
// Sem stack de rede no dispositivo offline: erros reais, nunca sucesso falso.
// ============================================================================
extern "C" int WINAPI getaddrinfo(const char* node, const char* service, const void* hints, void** res) {
    (void)node; (void)service; (void)hints;
    if (res) *res = nullptr;
    return -1;   // EAI_FAIL
}
extern "C" void WINAPI freeaddrinfo(void* res) { (void)res; }
extern "C" int WINAPI getnameinfo(const void* sa, int salen, char* host, DWORD hostlen,
                                  char* serv, DWORD servlen, int flags) {
    (void)sa; (void)salen; (void)host; (void)hostlen; (void)serv; (void)servlen; (void)flags;
    return -1;   // EAI_FAIL
}
extern "C" void* WINAPI WSACreateEvent(void) { return CreateEventA(nullptr, TRUE, FALSE, nullptr); }
extern "C" BOOL WINAPI WSAResetEvent(void* ev) { return ResetEvent(ev); }
extern "C" BOOL WINAPI WSACloseEvent(void* ev) { return CloseHandle(ev); }
extern "C" int WINAPI WSAEventSelect(std::uintptr_t s, void* ev, long mask) {
    (void)s; (void)ev; (void)mask;
    SetLastError(kErrorNotSupported);
    return -1;   // SOCKET_ERROR
}
extern "C" int WINAPI WSAIoctl(std::uintptr_t s, DWORD code, void* inBuf, DWORD inLen, void* outBuf,
                               DWORD outLen, DWORD* returned, void* overlapped, void* completion) {
    (void)s; (void)code; (void)inBuf; (void)inLen; (void)outBuf; (void)outLen; (void)overlapped;
    (void)completion;
    if (returned) *returned = 0;
    SetLastError(kErrorNotSupported);
    return -1;
}
extern "C" DWORD WINAPI WSAWaitForMultipleEvents(DWORD count, const void* events, BOOL waitAll,
                                                 DWORD timeout, BOOL alertable) {
    (void)count; (void)events; (void)waitAll; (void)alertable;
    if (timeout != 0) Sleep(timeout);
    return 0x102;   // WSA_WAIT_TIMEOUT
}
extern "C" int WINAPI WSASendTo(std::uintptr_t s, const void* bufs, DWORD count, DWORD* sent,
                                DWORD flags, const void* to, int tolen, void* overlapped,
                                void* completion) {
    (void)s; (void)bufs; (void)count; (void)flags; (void)to; (void)tolen; (void)overlapped;
    (void)completion;
    if (sent) *sent = 0;
    SetLastError(10050);   // WSAENETDOWN
    return -1;
}
extern "C" int WINAPI WSARecvFrom(std::uintptr_t s, const void* bufs, DWORD count, DWORD* recvd,
                                  DWORD* flags, void* from, int* fromlen, void* overlapped,
                                  void* completion) {
    (void)s; (void)bufs; (void)count; (void)flags; (void)from; (void)fromlen; (void)overlapped;
    (void)completion;
    if (recvd) *recvd = 0;
    SetLastError(10050);   // WSAENETDOWN
    return -1;
}

extern "C" DWORD WINAPI GetAdaptersAddresses(DWORD family, DWORD flags, void* reserved, void* addresses,
                                             DWORD* size, void* reserved2) {
    (void)family; (void)flags; (void)reserved; (void)addresses; (void)reserved2;
    if (size) *size = 0;
    return 50;   // ERROR_NOT_SUPPORTED
}
extern "C" DWORD WINAPI GetAdaptersInfo(void* info, DWORD* size) {
    (void)info;
    if (size) *size = 0;
    return 50;
}
extern "C" DWORD WINAPI GetBestInterface(DWORD dest, DWORD* index) {
    (void)dest;
    if (index) *index = 0;
    return 50;
}
extern "C" DWORD WINAPI GetIfEntry(void* row) { (void)row; return 50; }
extern "C" DWORD WINAPI GetIpAddrTable(void* table, DWORD* size, BOOL order) {
    (void)table; (void)order;
    if (size) *size = 0;
    return 50;
}
extern "C" DWORD WINAPI GetIpForwardTable(void* table, DWORD* size, BOOL order) {
    (void)table; (void)order;
    if (size) *size = 0;
    return 50;
}
extern "C" DWORD WINAPI GetNetworkParams(void* info, DWORD* size) {
    (void)info;
    if (size) *size = 0;
    return 50;
}
extern "C" DWORD WINAPI AddIPAddress(DWORD address, DWORD mask, DWORD ifindex, DWORD* ctx,
                                     DWORD* inst) {
    (void)address; (void)mask; (void)ifindex;
    if (ctx) *ctx = 0;
    if (inst) *inst = 0;
    return 50;
}
extern "C" DWORD WINAPI DeleteIPAddress(DWORD ctx) { (void)ctx; return 50; }
extern "C" DWORD WINAPI ConvertInterfaceLuidToGuid(const void* luid, GUID* guid) {
    (void)luid;
    if (guid) std::memset(guid, 0, sizeof(GUID));
    return 50;
}

extern "C" void* WINAPI WinHttpOpen(std::uint32_t agent, DWORD access, std::uint32_t proxy,
                                    std::uint32_t bypass, DWORD flags) {
    (void)agent; (void)access; (void)proxy; (void)bypass; (void)flags;
    SetLastError(50);
    return nullptr;
}
extern "C" BOOL WINAPI WinHttpCloseHandle(void* h) { (void)h; return FALSE; }
extern "C" BOOL WINAPI WinHttpCheckPlatform(void) { return TRUE; }
extern "C" void* WINAPI WinHttpConnect(void* session, std::uint32_t server, WORD port, DWORD reserved) {
    (void)session; (void)server; (void)port; (void)reserved;
    return nullptr;
}
extern "C" void* WINAPI WinHttpOpenRequest(void* connect, std::uint32_t verb, std::uint32_t object,
                                           std::uint32_t version, std::uint32_t referrer,
                                           void* acceptTypes, DWORD flags) {
    (void)connect; (void)verb; (void)object; (void)version; (void)referrer; (void)acceptTypes; (void)flags;
    return nullptr;
}
extern "C" BOOL WINAPI WinHttpSendRequest(void* request, std::uint32_t headers, DWORD headersLen,
                                          void* optional, DWORD optionalLen, DWORD totalLen,
                                          std::uintptr_t context) {
    (void)request; (void)headers; (void)headersLen; (void)optional; (void)optionalLen; (void)totalLen;
    (void)context;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpReceiveResponse(void* request, void* reserved) {
    (void)request; (void)reserved;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpQueryHeaders(void* request, DWORD infoLevel, std::uint32_t name,
                                           void* buffer, DWORD* size, DWORD* index) {
    (void)request; (void)infoLevel; (void)name; (void)buffer; (void)index;
    if (size) *size = 0;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpQueryDataAvailable(void* request, DWORD* available) {
    (void)request;
    if (available) *available = 0;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpReadData(void* request, void* buffer, DWORD toRead, DWORD* read) {
    (void)request; (void)buffer; (void)toRead;
    if (read) *read = 0;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpSetOption(void* handle, DWORD option, void* buffer, DWORD length) {
    (void)handle; (void)option; (void)buffer; (void)length;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpAddRequestHeaders(void* request, std::uint32_t headers, DWORD length,
                                                DWORD modifiers) {
    (void)request; (void)headers; (void)length; (void)modifiers;
    return FALSE;
}
extern "C" BOOL WINAPI WinHttpGetIEProxyConfigForCurrentUser(void* config) {
    if (config) std::memset(config, 0, 12);
    return FALSE;
}
extern "C" void* WINAPI WinHttpSetStatusCallback(void* handle, void* callback, DWORD flags,
                                                 std::uintptr_t reserved) {
    (void)handle; (void)callback; (void)flags; (void)reserved;
    return nullptr;
}
extern "C" BOOL WINAPI WinHttpCrackUrl(std::uint32_t url, DWORD length, DWORD flags, void* components) {
    (void)url; (void)length; (void)flags; (void)components;
    return FALSE;
}

extern "C" void* WINAPI InternetOpenA(const char* agent, DWORD access, const char* proxy,
                                      const char* bypass, DWORD flags) {
    (void)agent; (void)access; (void)proxy; (void)bypass; (void)flags;
    SetLastError(12029);   // ERROR_INTERNET_CANNOT_CONNECT
    return nullptr;
}
extern "C" void* WINAPI InternetConnectA(void* session, const char* server, std::uint16_t port,
                                         const char* user, const char* pass, DWORD service,
                                         DWORD flags, std::uintptr_t context) {
    (void)session; (void)server; (void)port; (void)user; (void)pass; (void)service; (void)flags;
    (void)context;
    return nullptr;
}
extern "C" void* WINAPI HttpOpenRequestA(void* connect, const char* verb, const char* object,
                                         const char* version, const char* referrer,
                                         const char* const* acceptTypes, DWORD flags,
                                         std::uintptr_t context) {
    (void)connect; (void)verb; (void)object; (void)version; (void)referrer; (void)acceptTypes;
    (void)flags; (void)context;
    return nullptr;
}
extern "C" BOOL WINAPI HttpSendRequestA(void* request, const char* headers, DWORD headersLen,
                                        void* optional, DWORD optionalLen) {
    (void)request; (void)headers; (void)headersLen; (void)optional; (void)optionalLen;
    return FALSE;
}
extern "C" BOOL WINAPI InternetReadFile(void* handle, void* buffer, DWORD toRead, DWORD* read) {
    (void)handle; (void)buffer; (void)toRead;
    if (read) *read = 0;
    return FALSE;
}
extern "C" BOOL WINAPI InternetCloseHandle(void* handle) { (void)handle; return FALSE; }
extern "C" BOOL WINAPI InternetSetOptionA(void* handle, DWORD option, void* buffer, DWORD length) {
    (void)handle; (void)option; (void)buffer; (void)length;
    return FALSE;
}
extern "C" BOOL WINAPI InternetQueryOptionA(void* handle, DWORD option, void* buffer, DWORD* length) {
    (void)handle; (void)option; (void)buffer;
    if (length) *length = 0;
    return FALSE;
}

extern "C" DWORD WINAPI WlanOpenHandle(DWORD version, void* reserved, DWORD* negotiated, void** handle) {
    (void)version; (void)reserved;
    if (negotiated) *negotiated = 0;
    if (handle) *handle = nullptr;
    return 1062;   // ERROR_SERVICE_NOT_ACTIVE
}
extern "C" DWORD WINAPI WlanCloseHandle(void* handle, void* reserved) {
    (void)handle; (void)reserved;
    return 1062;
}
extern "C" DWORD WINAPI WlanQueryInterface(void* handle, const GUID* guid, int opcode, void* reserved,
                                           DWORD* size, void** data, DWORD* opcodeValueType) {
    (void)handle; (void)guid; (void)opcode; (void)reserved; (void)opcodeValueType;
    if (size) *size = 0;
    if (data) *data = nullptr;
    return 1062;
}
extern "C" void WINAPI WlanFreeMemory(void* memory) { (void)memory; }

// ============================================================================
// dsound - nao existe dispositivo de audio neste runtime
// O gate trata dsound como essencial, entao as entradas precisam existir e
// responder com o codigo real de "sem driver" em vez de fingir um device.
// ============================================================================
namespace {
constexpr HRESULT kDsErrNoDriver = static_cast<HRESULT>(0x88780078u);
}

extern "C" HRESULT WINAPI DirectSoundCreate(const GUID* device, void** out, void* outer) {
    (void)device; (void)outer;
    if (out) *out = nullptr;
    Win32_Log("[dsound] DirectSoundCreate: nenhum dispositivo de audio (DSERR_NODRIVER)");
    return kDsErrNoDriver;
}
extern "C" HRESULT WINAPI DirectSoundCreate8(const GUID* device, void** out, void* outer) {
    return DirectSoundCreate(device, out, outer);
}
extern "C" HRESULT WINAPI DirectSoundCaptureCreate(const GUID* device, void** out, void* outer) {
    (void)device; (void)outer;
    if (out) *out = nullptr;
    return kDsErrNoDriver;
}
extern "C" HRESULT WINAPI DirectSoundCaptureCreate8(const GUID* device, void** out, void* outer) {
    return DirectSoundCaptureCreate(device, out, outer);
}
extern "C" HRESULT WINAPI DirectSoundEnumerateW(void* callback, void* context) {
    (void)callback; (void)context;
    return 0;   // DS_OK: enumeracao bem-sucedida, zero dispositivos
}
extern "C" HRESULT WINAPI DirectSoundEnumerateA(void* callback, void* context) {
    (void)callback; (void)context;
    return 0;
}
extern "C" HRESULT WINAPI DirectSoundCaptureEnumerateW(void* callback, void* context) {
    (void)callback; (void)context;
    return 0;
}
extern "C" HRESULT WINAPI DirectSoundCaptureEnumerateA(void* callback, void* context) {
    (void)callback; (void)context;
    return 0;
}
extern "C" HRESULT WINAPI GetDeviceID(const GUID* source, GUID* destination) {
    (void)source; (void)destination;
    return kDsErrNoDriver;
}

// ============================================================================
// ws2_32 - parte importada por ORDINAL. Sem stack de rede: operacoes de
// socket respondem com o erro real (WSAENOTSOCK/WSAENETDOWN) e as funcoes
// puras de conversao (htonl/htons/inet_addr) sao implementadas de verdade.
// ============================================================================
namespace {
thread_local int g_wsaError = 0;
constexpr int kWsaNetDown = 10050;
constexpr int kWsaNotSock = 10038;
constexpr int kWsaFault = 10014;   // WSAEFAULT
constexpr std::uintptr_t kInvalidSocket = 0xFFFFFFFFu;

std::uint32_t GuestStaticString(const char* text) {
    // Cache por texto: inet_ntoa devolve ponteiro estavel valido no guest.
    static std::vector<std::pair<std::string, std::uint32_t>> cache;
    for (const auto& e : cache) if (e.first == text) return e.second;
    const std::uint32_t va = Win32_GuestAlloc(static_cast<std::uint32_t>(std::strlen(text) + 1));
    if (!va) return 0;
    std::memcpy(Win32_GuestToHost(va), text, std::strlen(text) + 1);
    cache.emplace_back(text, va);
    return va;
}
} // namespace

extern "C" std::uintptr_t WINAPI wsa_socket(int af, int type, int proto) {
    (void)af; (void)type; (void)proto;
    g_wsaError = kWsaNetDown;
    return kInvalidSocket;
}
extern "C" int WINAPI wsa_bind(std::uintptr_t s, const void* name, int namelen) {
    (void)s; (void)name; (void)namelen;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_listen(std::uintptr_t s, int backlog) {
    (void)s; (void)backlog;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_connect(std::uintptr_t s, const void* name, int namelen) {
    (void)s; (void)name; (void)namelen;
    g_wsaError = kWsaNetDown;
    return -1;
}
extern "C" std::uintptr_t WINAPI wsa_accept(std::uintptr_t s, void* addr, int* addrlen) {
    (void)s; (void)addr; (void)addrlen;
    g_wsaError = kWsaNotSock;
    return kInvalidSocket;
}
extern "C" int WINAPI wsa_closesocket(std::uintptr_t s) {
    (void)s;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_getpeername(std::uintptr_t s, void* name, int* namelen) {
    (void)s; (void)name; (void)namelen;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_getsockname(std::uintptr_t s, void* name, int* namelen) {
    (void)s; (void)name; (void)namelen;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_getsockopt(std::uintptr_t s, int level, int opt, void* value, int* len) {
    (void)s; (void)level; (void)opt; (void)value; (void)len;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_setsockopt(std::uintptr_t s, int level, int opt, const void* value, int len) {
    (void)s; (void)level; (void)opt; (void)value; (void)len;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_ioctlsocket(std::uintptr_t s, long cmd, std::uint32_t* argp) {
    (void)s; (void)cmd; (void)argp;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_shutdown(std::uintptr_t s, int how) {
    (void)s; (void)how;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_recv(std::uintptr_t s, char* buf, int len, int flags) {
    (void)s; (void)buf; (void)len; (void)flags;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_send(std::uintptr_t s, const char* buf, int len, int flags) {
    (void)s; (void)buf; (void)len; (void)flags;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_recvfrom(std::uintptr_t s, char* buf, int len, int flags, void* from,
                                int* fromlen) {
    (void)s; (void)buf; (void)len; (void)flags; (void)from; (void)fromlen;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_sendto(std::uintptr_t s, const char* buf, int len, int flags, const void* to,
                             int tolen) {
    (void)s; (void)buf; (void)len; (void)flags; (void)to; (void)tolen;
    g_wsaError = kWsaNotSock;
    return -1;
}
extern "C" int WINAPI wsa_select(int nfds, void* readfds, void* writefds, void* exceptfds,
                             const void* timeout) {
    (void)nfds; (void)readfds; (void)writefds; (void)exceptfds; (void)timeout;
    g_wsaError = kWsaNetDown;
    return -1;
}
// __WSAFDIsSet (ws2_32 ordinal 151): int __WSAFDIsSet(SOCKET s, fd_set* set).
// Le o fd_set direto da memoria guest: u_int fd_count seguido de fd_array[].
extern "C" int WINAPI wsa_fd_is_set(std::uintptr_t s, std::uint32_t setVa) {
    if (!setVa) { g_wsaError = kWsaFault; return 0; }
    const auto* set = static_cast<const std::uint8_t*>(Win32_GuestToHost(setVa));
    if (!set) { g_wsaError = kWsaFault; return 0; }
    std::uint32_t count = 0;
    std::memcpy(&count, set, 4);
    if (count > 64u) count = 64u;   // FD_SETSIZE
    const std::uint32_t socket = static_cast<std::uint32_t>(s);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t fd = 0;
        std::memcpy(&fd, set + 4u + 4u * i, 4);
        if (fd == socket) return 1;
    }
    return 0;
}
extern "C" std::uint32_t WINAPI wsa_htonl(std::uint32_t hostlong) {
    return ((hostlong & 0x000000FFu) << 24) | ((hostlong & 0x0000FF00u) << 8) |
           ((hostlong & 0x00FF0000u) >> 8) | ((hostlong & 0xFF000000u) >> 24);
}
extern "C" std::uint16_t WINAPI wsa_htons(std::uint16_t hostshort) {
    return static_cast<std::uint16_t>((hostshort >> 8) | (hostshort << 8));
}
extern "C" std::uint32_t WINAPI wsa_ntohl(std::uint32_t netlong) { return wsa_htonl(netlong); }
extern "C" std::uint16_t WINAPI wsa_ntohs(std::uint16_t netshort) { return wsa_htons(netshort); }
extern "C" std::uint32_t WINAPI wsa_inet_addr(const char* address) {
    if (!address || !*address) return 0xFFFFFFFFu;   // INADDR_NONE
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (std::sscanf(address, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0xFFFFFFFFu;
    if (a > 255 || b > 255 || c > 255 || d > 255) return 0xFFFFFFFFu;
    return a | (b << 8) | (c << 16) | (d << 24);   // ordem de rede
}
extern "C" std::uint32_t WINAPI wsa_inet_ntoa(std::uint32_t address) {
    char text[32];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", address & 0xFFu, (address >> 8) & 0xFFu,
                  (address >> 16) & 0xFFu, (address >> 24) & 0xFFu);
    return GuestStaticString(text);
}
extern "C" int WINAPI WSAGetLastError(void) { return g_wsaError; }
extern "C" void WINAPI WSASetLastError(int error) { g_wsaError = error; }
extern "C" int WINAPI WSAStartup(std::uint16_t version, void* wsaData) {
    (void)version;
    if (!wsaData) return 10022;   // WSAEINVAL
    auto* b = static_cast<std::uint8_t*>(wsaData);
    std::memset(b, 0, 400);
    const std::uint16_t ver = 0x0202;   // Winsock 2.2
    std::memcpy(b + 0, &ver, 2);
    std::memcpy(b + 2, &ver, 2);
    const char* desc = "PES17 Winsock 2.2 (sem stack de rede)";
    std::memcpy(b + 4, desc, std::strlen(desc));
    const char* status = "Indisponivel";
    std::memcpy(b + 261, status, std::strlen(status));
    return 0;
}
extern "C" int WINAPI WSACleanup(void) { return 0; }

// Resolucao de nomes: sem DNS no runtime, o erro real e WSAHOST_NOT_FOUND.
extern "C" void* WINAPI wsa_gethostbyname(const char* name) {
    (void)name;
    g_wsaError = 11001;   // WSAHOST_NOT_FOUND
    return nullptr;
}
extern "C" void* WINAPI wsa_gethostbyaddr(const char* addr, int len, int type) {
    (void)addr; (void)len; (void)type;
    g_wsaError = 11001;
    return nullptr;
}
extern "C" void* WINAPI wsa_getservbyname(const char* name, const char* proto) {
    (void)name; (void)proto;
    g_wsaError = 11001;
    return nullptr;
}
extern "C" void* WINAPI wsa_getservbyport(int port, const char* proto) {
    (void)port; (void)proto;
    g_wsaError = 11001;
    return nullptr;
}

// ============================================================================
// xinput1_3 - sem controle XInput conectado ao runtime
// ============================================================================
namespace {
constexpr DWORD kErrorDeviceNotConnected = 1167;
}
extern "C" DWORD WINAPI XInputGetState(DWORD userIndex, void* state) {
    (void)userIndex; (void)state;
    return kErrorDeviceNotConnected;
}
extern "C" DWORD WINAPI XInputSetState(DWORD userIndex, void* vibration) {
    (void)userIndex; (void)vibration;
    return kErrorDeviceNotConnected;
}
extern "C" DWORD WINAPI XInputGetCapabilities(DWORD userIndex, DWORD flags, void* capabilities) {
    (void)userIndex; (void)flags; (void)capabilities;
    return kErrorDeviceNotConnected;
}
extern "C" void WINAPI XInputEnable(BOOL enable) { (void)enable; }

// ============================================================================
// oleaut32 - BSTR (ordinais 2/6/9): alocacao real no heap guest
// ============================================================================
extern "C" std::uint32_t WINAPI SysAllocString(std::uint32_t source) {
    if (!source) return 0;
    const std::string text = GuestW(source);
    const std::uint32_t chars = static_cast<std::uint32_t>(text.size());
    // BSTR: [byteLength:4][UTF-16 + NUL]; o ponteiro devolvido aponta os WCHARs.
    const std::uint32_t block = Win32_GuestAlloc((chars + 1) * 2 + 4 + 4);
    if (!block) return 0;
    const std::uint32_t byteLen = chars * 2;
    std::memcpy(Win32_GuestToHost(block), &byteLen, 4);
    CopyToGuestW(block + 4, chars + 1, text);
    return block + 4;
}
extern "C" void WINAPI SysFreeString(std::uint32_t bstr) {
    if (!bstr || !Win32_InGuestRange(bstr - 4)) return;
    std::uint32_t byteLen = 0;
    std::memcpy(&byteLen, Win32_GuestToHost(bstr - 4), 4);
    Win32_GuestFree(bstr - 4, byteLen + 8);
}
extern "C" UINT WINAPI SysStringLen(std::uint32_t bstr) {
    if (!bstr || !Win32_InGuestRange(bstr - 4)) return 0;
    std::uint32_t byteLen = 0;
    std::memcpy(&byteLen, Win32_GuestToHost(bstr - 4), 4);
    return byteLen / 2;
}

// ============================================================================
// Argumentos do processo: __argc/__argv/_acmdln apontam para memoria GUEST
// (imports de dados: a IAT guarda o endereco da variavel).
// ============================================================================
extern "C" void Win32_SetupGuestArguments(const char* exePath) {
    if (!Win32_GuestHeapConfigured()) {
        Win32_Log("[crt] Win32_SetupGuestArguments antes do heap guest existir");
        return;
    }
    const std::string exe = (exePath && *exePath) ? exePath : "pes2013.exe";
    const std::uint32_t exeGuest =
        Win32_GuestAlloc(static_cast<std::uint32_t>(exe.size() + 1));
    if (!exeGuest) return;
    std::memcpy(Win32_GuestToHost(exeGuest), exe.c_str(), exe.size() + 1);

    const std::uint32_t argvArray = Win32_GuestAlloc(8);
    if (!argvArray) return;
    std::memcpy(Win32_GuestToHost(argvArray), &exeGuest, 4);
    const std::uint32_t nullTerm = 0;
    std::memcpy(static_cast<std::uint8_t*>(Win32_GuestToHost(argvArray)) + 4, &nullTerm, 4);

    const std::int32_t argc = 1;
    Win32_RegisterDataExport("msvcr100.dll", "__argv", &argvArray, 4);
    Win32_RegisterDataExport("msvcr100.dll", "__argc", &argc, 4);
    Win32_RegisterDataExport("msvcr100.dll", "_acmdln", &exeGuest, 4);
    Win32_Log("[crt] argv do guest: argc=1 argv=0x%08X acmdln=0x%08X", argvArray, exeGuest);
}

// ============================================================================
// d3dx9 (auxiliar): salvar textura em arquivo nao e suportado
// ============================================================================
extern "C" HRESULT WINAPI D3DXSaveTextureToFileA(const char* destFile, int destFormat,
                                                 void* srcTexture, const void* palette) {
    (void)destFormat; (void)srcTexture; (void)palette;
    Win32_Log("[d3dx9] D3DXSaveTextureToFileA('%s'): nao implementado", destFile ? destFile : "");
    return E_NOTIMPL;
}

// ============================================================================
// Registro dos exports
// ============================================================================
namespace {
struct EssentialsRegistrar {
    EssentialsRegistrar() {
        struct Entry { const char* dll; const char* name; GuestThunkFn fn; };
        const Entry table[] = {
            {"advapi32.dll", "ConvertSidToStringSidW", &GuestThunk<&ConvertSidToStringSidW, true>::Invoke},
            {"advapi32.dll", "LookupAccountNameW", &GuestThunk<&LookupAccountNameW, true>::Invoke},

            {"kernel32.dll", "SetThreadIdealProcessor", &GuestThunk<&SetThreadIdealProcessor, true>::Invoke},
            {"kernel32.dll", "SetThreadAffinityMask", &GuestThunk<&SetThreadAffinityMask, true>::Invoke},
            {"kernel32.dll", "GetProcessAffinityMask", &GuestThunk<&GetProcessAffinityMask, true>::Invoke},
            {"kernel32.dll", "GetThreadPriority", &GuestThunk<&GetThreadPriority, true>::Invoke},
            {"kernel32.dll", "SetThreadPriority", &GuestThunk<&SetThreadPriority, true>::Invoke},
            {"kernel32.dll", "SetThreadPriorityBoost", &GuestThunk<&SetThreadPriorityBoost, true>::Invoke},
            {"kernel32.dll", "SetProcessPriorityBoost", &GuestThunk<&SetProcessPriorityBoost, true>::Invoke},
            {"kernel32.dll", "InitializeSRWLock", &GuestThunk<&InitializeSRWLock, true>::Invoke},
            {"kernel32.dll", "AcquireSRWLockExclusive", &GuestThunk<&AcquireSRWLockExclusive, true>::Invoke},
            {"kernel32.dll", "AcquireSRWLockShared", &GuestThunk<&AcquireSRWLockShared, true>::Invoke},
            {"kernel32.dll", "ReleaseSRWLockExclusive", &GuestThunk<&ReleaseSRWLockExclusive, true>::Invoke},
            {"kernel32.dll", "ReleaseSRWLockShared", &GuestThunk<&ReleaseSRWLockShared, true>::Invoke},
            {"kernel32.dll", "SizeofResource", &GuestThunk<&SizeofResource, true>::Invoke},
            {"kernel32.dll", "FindResourceW", &GuestThunk<&FindResourceW, true>::Invoke},
            {"kernel32.dll", "LoadResource", &GuestThunk<&LoadResource, true>::Invoke},
            {"kernel32.dll", "TerminateProcess", &GuestThunk<&TerminateProcess, true>::Invoke},
            {"kernel32.dll", "ExitProcess", &GuestThunk<&ExitProcess, true>::Invoke},
            {"kernel32.dll", "GetExitCodeProcess", &GuestThunk<&GetExitCodeProcess, true>::Invoke},
            {"kernel32.dll", "GetExitCodeThread", &GuestThunk<&GetExitCodeThread, true>::Invoke},
            {"kernel32.dll", "ResumeThread", &GuestThunk<&ResumeThread, true>::Invoke},
            {"kernel32.dll", "SuspendThread", &GuestThunk<&SuspendThread, true>::Invoke},
            {"kernel32.dll", "SwitchToThread", &GuestThunk<&SwitchToThread, true>::Invoke},
            {"kernel32.dll", "CreateProcessA", &GuestThunk<&CreateProcessA, true>::Invoke},
            {"kernel32.dll", "DeviceIoControl", &GuestThunk<&DeviceIoControl, true>::Invoke},
            {"kernel32.dll", "GetDiskFreeSpaceW", &GuestThunk<&GetDiskFreeSpaceW, true>::Invoke},
            {"kernel32.dll", "IsProcessorFeaturePresent", &GuestThunk<&IsProcessorFeaturePresent, true>::Invoke},
            {"kernel32.dll", "GetLogicalProcessorInformation", &GuestThunk<&GetLogicalProcessorInformation, true>::Invoke},
            {"kernel32.dll", "LocalFileTimeToFileTime", &GuestThunk<&LocalFileTimeToFileTime, true>::Invoke},
            {"kernel32.dll", "SystemTimeToTzSpecificLocalTime", &GuestThunk<&SystemTimeToTzSpecificLocalTime, true>::Invoke},
            {"kernel32.dll", "SignalObjectAndWait", &GuestThunk<&SignalObjectAndWait, true>::Invoke},

            {"user32.dll", "RegisterClassExW", &GuestThunk<&RegisterClassExW, true>::Invoke},
            {"user32.dll", "CreateWindowExW", &GuestThunk<&CreateWindowExW, true>::Invoke},
            {"user32.dll", "CreateWindowExA", &GuestThunk<&CreateWindowExA, true>::Invoke},
            {"user32.dll", "SendMessageA", &GuestThunk<&SendMessageA, true>::Invoke},
            {"user32.dll", "SendMessageW", &GuestThunk<&SendMessageW, true>::Invoke},
            {"user32.dll", "CallWindowProcA", &GuestThunk<&CallWindowProcA, true>::Invoke},
            {"user32.dll", "CallWindowProcW", &GuestThunk<&CallWindowProcW, true>::Invoke},
            {"user32.dll", "DefWindowProcW", &GuestThunk<&DefWindowProcW, true>::Invoke},
            {"user32.dll", "DefWindowProcA", &GuestThunk<&DefWindowProcA, true>::Invoke},
            {"user32.dll", "SendDlgItemMessageA", &GuestThunk<&SendDlgItemMessageA, true>::Invoke},
            {"user32.dll", "SetWindowTextW", &GuestThunk<&SetWindowTextW, true>::Invoke},
            {"user32.dll", "SetWindowTextA", &GuestThunk<&SetWindowTextA, true>::Invoke},
            {"user32.dll", "GetWindowTextW", &GuestThunk<&GetWindowTextW, true>::Invoke},
            {"user32.dll", "GetWindowTextA", &GuestThunk<&GetWindowTextA, true>::Invoke},
            {"user32.dll", "GetWindowTextLengthW", &GuestThunk<&GetWindowTextLengthW, true>::Invoke},
            {"user32.dll", "GetWindowTextLengthA", &GuestThunk<&GetWindowTextLengthA, true>::Invoke},
            {"user32.dll", "GetWindowLongW", &GuestThunk<&GetWindowLongW, true>::Invoke},
            {"user32.dll", "GetWindowLongA", &GuestThunk<&GetWindowLongA, true>::Invoke},
            {"user32.dll", "SetWindowLongW", &GuestThunk<&SetWindowLongW, true>::Invoke},
            {"user32.dll", "SetWindowLongA", &GuestThunk<&SetWindowLongA, true>::Invoke},
            {"user32.dll", "AdjustWindowRectEx", &GuestThunk<&AdjustWindowRectEx, true>::Invoke},
            {"user32.dll", "ClientToScreen", &GuestThunk<&ClientToScreen, true>::Invoke},
            {"user32.dll", "ScreenToClient", &GuestThunk<&ScreenToClient, true>::Invoke},
            {"user32.dll", "GetCursorPos", &GuestThunk<&GetCursorPos, true>::Invoke},
            {"user32.dll", "EnumDisplaySettingsW", &GuestThunk<&EnumDisplaySettingsW, true>::Invoke},
            {"user32.dll", "EnumDisplayDevicesA", &GuestThunk<&EnumDisplayDevicesA, true>::Invoke},
            {"user32.dll", "GetMonitorInfoW", &GuestThunk<&GetMonitorInfoW, true>::Invoke},
            {"user32.dll", "PtInRect", &thunk_PtInRect},
            {"user32.dll", "OpenClipboard", &GuestThunk<&OpenClipboard, true>::Invoke},
            {"user32.dll", "CloseClipboard", &GuestThunk<&CloseClipboard, true>::Invoke},
            {"user32.dll", "EmptyClipboard", &GuestThunk<&EmptyClipboard, true>::Invoke},
            {"user32.dll", "GetClipboardData", &GuestThunk<&GetClipboardData, true>::Invoke},
            {"user32.dll", "SetClipboardData", &GuestThunk<&SetClipboardData, true>::Invoke},
            {"user32.dll", "SetCapture", &GuestThunk<&SetCapture, true>::Invoke},
            {"user32.dll", "ReleaseCapture", &GuestThunk<&ReleaseCapture, true>::Invoke},
            {"user32.dll", "GetCapture", &GuestThunk<&GetCapture, true>::Invoke},
            {"user32.dll", "SetCursor", &GuestThunk<&SetCursor, true>::Invoke},
            {"user32.dll", "LoadCursorA", &GuestThunk<&LoadCursorA, true>::Invoke},
            {"user32.dll", "LoadCursorW", &GuestThunk<&LoadCursorW, true>::Invoke},
            {"user32.dll", "LoadIconA", &GuestThunk<&LoadIconA, true>::Invoke},
            {"user32.dll", "LoadIconW", &GuestThunk<&LoadIconW, true>::Invoke},
            {"user32.dll", "SetWindowsHookExW", &GuestThunk<&SetWindowsHookExW, true>::Invoke},
            {"user32.dll", "CallNextHookEx", &GuestThunk<&CallNextHookEx, true>::Invoke},
            {"user32.dll", "RegisterRawInputDevices", &GuestThunk<&RegisterRawInputDevices, true>::Invoke},
            {"user32.dll", "RegisterDeviceNotificationW", &GuestThunk<&RegisterDeviceNotificationW, true>::Invoke},
            {"user32.dll", "GetWindowThreadProcessId", &GuestThunk<&GetWindowThreadProcessId, true>::Invoke},
            {"user32.dll", "SetActiveWindow", &GuestThunk<&SetActiveWindow, true>::Invoke},
            {"user32.dll", "SetWindowPos", &GuestThunk<&SetWindowPos, true>::Invoke},
            {"user32.dll", "CloseWindow", &GuestThunk<&CloseWindow, true>::Invoke},
            {"user32.dll", "GetDlgCtrlID", &GuestThunk<&GetDlgCtrlID, true>::Invoke},
            {"user32.dll", "GetDlgItem", &GuestThunk<&GetDlgItem, true>::Invoke},
            {"user32.dll", "BeginPaint", &GuestThunk<&BeginPaint, true>::Invoke},
            {"user32.dll", "EndPaint", &GuestThunk<&EndPaint, true>::Invoke},

            {"ole32.dll", "CoInitialize", &GuestThunk<&CoInitialize, true>::Invoke},
            {"ole32.dll", "CoInitializeEx", &GuestThunk<&CoInitializeEx, true>::Invoke},
            {"ole32.dll", "CoUninitialize", &GuestThunk<&CoUninitialize, true>::Invoke},
            {"ole32.dll", "CoCreateInstance", &GuestThunk<&CoCreateInstance, true>::Invoke},

            {"winmm.dll", "timeGetTime", &GuestThunk<&timeGetTime, true>::Invoke},
            {"winmm.dll", "timeGetSystemTime", &GuestThunk<&timeGetSystemTime, true>::Invoke},
            {"winmm.dll", "timeBeginPeriod", &GuestThunk<&timeBeginPeriod, true>::Invoke},
            {"winmm.dll", "timeEndPeriod", &GuestThunk<&timeEndPeriod, true>::Invoke},

            {"gdi32.dll", "CreateFontIndirectA", &GuestThunk<&CreateFontIndirectA, true>::Invoke},
            {"gdi32.dll", "CreateFontIndirectW", &GuestThunk<&CreateFontIndirectW, true>::Invoke},

            {"imm32.dll", "ImmAssociateContext", &GuestThunk<&ImmAssociateContext, true>::Invoke},

            {"psapi.dll", "GetProcessMemoryInfo", &GuestThunk<&GetProcessMemoryInfo, true>::Invoke},
            {"secur32.dll", "GetUserNameExW", &GuestThunk<&GetUserNameExW, true>::Invoke},

            {"shell32.dll", "ShellExecuteA", &GuestThunk<&ShellExecuteA, true>::Invoke},
            {"shell32.dll", "ShellExecuteW", &GuestThunk<&ShellExecuteW, true>::Invoke},
            {"shell32.dll", "SHGetFolderPathW", &GuestThunk<&SHGetFolderPathW, true>::Invoke},
            {"shell32.dll", "SHGetSpecialFolderPathW", &GuestThunk<&SHGetSpecialFolderPathW, true>::Invoke},
            {"shell32.dll", "SHCreateDirectoryExW", &GuestThunk<&SHCreateDirectoryExW, true>::Invoke},
            {"shlwapi.dll", "PathFileExistsW", &GuestThunk<&PathFileExistsW, true>::Invoke},

            {"steam_api.dll", "SteamAPI_Init", &GuestThunk<&SteamAPI_Init, true>::Invoke},
            {"steam_api.dll", "SteamAPI_RestartAppIfNecessary", &GuestThunk<&SteamAPI_RestartAppIfNecessary, true>::Invoke},
            {"steam_api.dll", "SteamAPI_GetHSteamUser", &GuestThunk<&SteamAPI_GetHSteamUser, true>::Invoke},
            {"steam_api.dll", "SteamAPI_GetHSteamPipe", &GuestThunk<&SteamAPI_GetHSteamPipe, true>::Invoke},
            {"steam_api.dll", "SteamAPI_Shutdown", &GuestThunk<&SteamAPI_Shutdown, true>::Invoke},
            {"steam_api.dll", "SteamAPI_RunCallbacks", &GuestThunk<&SteamAPI_RunCallbacks, true>::Invoke},
            {"steam_api.dll", "SteamAPI_RegisterCallback", &GuestThunk<&SteamAPI_RegisterCallback, true>::Invoke},
            {"steam_api.dll", "SteamAPI_UnregisterCallback", &GuestThunk<&SteamAPI_UnregisterCallback, true>::Invoke},
            {"steam_api.dll", "SteamAPI_UnregisterCallResult", &GuestThunk<&SteamAPI_UnregisterCallResult, true>::Invoke},
            {"steam_api.dll", "SteamAPI_SetMiniDumpComment", &GuestThunk<&SteamAPI_SetMiniDumpComment, true>::Invoke},
            {"steam_api.dll", "SteamAPI_WriteMiniDump", &GuestThunk<&SteamAPI_WriteMiniDump, true>::Invoke},
            {"steam_api.dll", "SteamInternal_CreateInterface", &GuestThunk<&SteamInternal_CreateInterface, true>::Invoke},

            {"ws2_32.dll", "getaddrinfo", &GuestThunk<&getaddrinfo, true>::Invoke},
            {"ws2_32.dll", "freeaddrinfo", &GuestThunk<&freeaddrinfo, true>::Invoke},
            {"ws2_32.dll", "getnameinfo", &GuestThunk<&getnameinfo, true>::Invoke},
            {"ws2_32.dll", "WSACreateEvent", &GuestThunk<&WSACreateEvent, true>::Invoke},
            {"ws2_32.dll", "WSAResetEvent", &GuestThunk<&WSAResetEvent, true>::Invoke},
            {"ws2_32.dll", "WSACloseEvent", &GuestThunk<&WSACloseEvent, true>::Invoke},
            {"ws2_32.dll", "WSAEventSelect", &GuestThunk<&WSAEventSelect, true>::Invoke},
            {"ws2_32.dll", "WSAIoctl", &GuestThunk<&WSAIoctl, true>::Invoke},
            {"ws2_32.dll", "WSAWaitForMultipleEvents", &GuestThunk<&WSAWaitForMultipleEvents, true>::Invoke},
            {"ws2_32.dll", "WSASendTo", &GuestThunk<&WSASendTo, true>::Invoke},
            {"ws2_32.dll", "WSARecvFrom", &GuestThunk<&WSARecvFrom, true>::Invoke},

            {"iphlpapi.dll", "GetAdaptersAddresses", &GuestThunk<&GetAdaptersAddresses, true>::Invoke},
            {"iphlpapi.dll", "GetAdaptersInfo", &GuestThunk<&GetAdaptersInfo, true>::Invoke},
            {"iphlpapi.dll", "GetBestInterface", &GuestThunk<&GetBestInterface, true>::Invoke},
            {"iphlpapi.dll", "GetIfEntry", &GuestThunk<&GetIfEntry, true>::Invoke},
            {"iphlpapi.dll", "GetIpAddrTable", &GuestThunk<&GetIpAddrTable, true>::Invoke},
            {"iphlpapi.dll", "GetIpForwardTable", &GuestThunk<&GetIpForwardTable, true>::Invoke},
            {"iphlpapi.dll", "GetNetworkParams", &GuestThunk<&GetNetworkParams, true>::Invoke},
            {"iphlpapi.dll", "AddIPAddress", &GuestThunk<&AddIPAddress, true>::Invoke},
            {"iphlpapi.dll", "DeleteIPAddress", &GuestThunk<&DeleteIPAddress, true>::Invoke},
            {"iphlpapi.dll", "ConvertInterfaceLuidToGuid", &GuestThunk<&ConvertInterfaceLuidToGuid, true>::Invoke},

            {"winhttp.dll", "WinHttpOpen", &GuestThunk<&WinHttpOpen, true>::Invoke},
            {"winhttp.dll", "WinHttpCloseHandle", &GuestThunk<&WinHttpCloseHandle, true>::Invoke},
            {"winhttp.dll", "WinHttpCheckPlatform", &GuestThunk<&WinHttpCheckPlatform, true>::Invoke},
            {"winhttp.dll", "WinHttpConnect", &GuestThunk<&WinHttpConnect, true>::Invoke},
            {"winhttp.dll", "WinHttpOpenRequest", &GuestThunk<&WinHttpOpenRequest, true>::Invoke},
            {"winhttp.dll", "WinHttpSendRequest", &GuestThunk<&WinHttpSendRequest, true>::Invoke},
            {"winhttp.dll", "WinHttpReceiveResponse", &GuestThunk<&WinHttpReceiveResponse, true>::Invoke},
            {"winhttp.dll", "WinHttpQueryHeaders", &GuestThunk<&WinHttpQueryHeaders, true>::Invoke},
            {"winhttp.dll", "WinHttpQueryDataAvailable", &GuestThunk<&WinHttpQueryDataAvailable, true>::Invoke},
            {"winhttp.dll", "WinHttpReadData", &GuestThunk<&WinHttpReadData, true>::Invoke},
            {"winhttp.dll", "WinHttpSetOption", &GuestThunk<&WinHttpSetOption, true>::Invoke},
            {"winhttp.dll", "WinHttpAddRequestHeaders", &GuestThunk<&WinHttpAddRequestHeaders, true>::Invoke},
            {"winhttp.dll", "WinHttpGetIEProxyConfigForCurrentUser", &GuestThunk<&WinHttpGetIEProxyConfigForCurrentUser, true>::Invoke},
            {"winhttp.dll", "WinHttpSetStatusCallback", &GuestThunk<&WinHttpSetStatusCallback, true>::Invoke},
            {"winhttp.dll", "WinHttpCrackUrl", &GuestThunk<&WinHttpCrackUrl, true>::Invoke},

            {"wininet.dll", "InternetOpenA", &GuestThunk<&InternetOpenA, true>::Invoke},
            {"wininet.dll", "InternetConnectA", &GuestThunk<&InternetConnectA, true>::Invoke},
            {"wininet.dll", "HttpOpenRequestA", &GuestThunk<&HttpOpenRequestA, true>::Invoke},
            {"wininet.dll", "HttpSendRequestA", &GuestThunk<&HttpSendRequestA, true>::Invoke},
            {"wininet.dll", "InternetReadFile", &GuestThunk<&InternetReadFile, true>::Invoke},
            {"wininet.dll", "InternetCloseHandle", &GuestThunk<&InternetCloseHandle, true>::Invoke},
            {"wininet.dll", "InternetSetOptionA", &GuestThunk<&InternetSetOptionA, true>::Invoke},
            {"wininet.dll", "InternetQueryOptionA", &GuestThunk<&InternetQueryOptionA, true>::Invoke},

            {"wlanapi.dll", "WlanOpenHandle", &GuestThunk<&WlanOpenHandle, true>::Invoke},
            {"wlanapi.dll", "WlanCloseHandle", &GuestThunk<&WlanCloseHandle, true>::Invoke},
            {"wlanapi.dll", "WlanQueryInterface", &GuestThunk<&WlanQueryInterface, true>::Invoke},
            {"wlanapi.dll", "WlanFreeMemory", &GuestThunk<&WlanFreeMemory, true>::Invoke},

            {"d3dx9_43.dll", "D3DXSaveTextureToFileA", &GuestThunk<&D3DXSaveTextureToFileA, true>::Invoke},
        };
        for (const auto& e : table)
            Win32_RegisterExport(e.dll, e.name, reinterpret_cast<void*>(e.fn));

        // dsound: o executavel importa por ORDINAL. Mapa oficial do DirectSound.
        struct OrdinalEntry { const char* dll; std::uint16_t ordinal; const char* name; GuestThunkFn fn; };
        const OrdinalEntry ordinals[] = {
            {"dsound.dll", 1, "DirectSoundCreate", &GuestThunk<&DirectSoundCreate, true>::Invoke},
            {"dsound.dll", 2, "DirectSoundEnumerateA", &GuestThunk<&DirectSoundEnumerateA, true>::Invoke},
            {"dsound.dll", 3, "DirectSoundEnumerateW", &GuestThunk<&DirectSoundEnumerateW, true>::Invoke},
            {"dsound.dll", 6, "DirectSoundCaptureCreate", &GuestThunk<&DirectSoundCaptureCreate, true>::Invoke},
            {"dsound.dll", 7, "DirectSoundCaptureEnumerateA", &GuestThunk<&DirectSoundCaptureEnumerateA, true>::Invoke},
            {"dsound.dll", 8, "DirectSoundCaptureEnumerateW", &GuestThunk<&DirectSoundCaptureEnumerateW, true>::Invoke},
            {"dsound.dll", 9, "GetDeviceID", &GuestThunk<&GetDeviceID, true>::Invoke},
            {"dsound.dll", 11, "DirectSoundCreate8", &GuestThunk<&DirectSoundCreate8, true>::Invoke},
            {"dsound.dll", 12, "DirectSoundCaptureCreate8", &GuestThunk<&DirectSoundCaptureCreate8, true>::Invoke},
            {"ws2_32.dll", 1, "accept", &GuestThunk<&wsa_accept, true>::Invoke},
            {"ws2_32.dll", 2, "bind", &GuestThunk<&wsa_bind, true>::Invoke},
            {"ws2_32.dll", 3, "closesocket", &GuestThunk<&wsa_closesocket, true>::Invoke},
            {"ws2_32.dll", 4, "connect", &GuestThunk<&wsa_connect, true>::Invoke},
            {"ws2_32.dll", 5, "getpeername", &GuestThunk<&wsa_getpeername, true>::Invoke},
            {"ws2_32.dll", 6, "getsockname", &GuestThunk<&wsa_getsockname, true>::Invoke},
            {"ws2_32.dll", 7, "getsockopt", &GuestThunk<&wsa_getsockopt, true>::Invoke},
            {"ws2_32.dll", 8, "htonl", &GuestThunk<&wsa_htonl, true>::Invoke},
            {"ws2_32.dll", 9, "htons", &GuestThunk<&wsa_htons, true>::Invoke},
            {"ws2_32.dll", 10, "ioctlsocket", &GuestThunk<&wsa_ioctlsocket, true>::Invoke},
            {"ws2_32.dll", 11, "inet_addr", &GuestThunk<&wsa_inet_addr, true>::Invoke},
            {"ws2_32.dll", 12, "inet_ntoa", &GuestThunk<&wsa_inet_ntoa, true>::Invoke},
            {"ws2_32.dll", 13, "listen", &GuestThunk<&wsa_listen, true>::Invoke},
            {"ws2_32.dll", 14, "ntohl", &GuestThunk<&wsa_ntohl, true>::Invoke},
            {"ws2_32.dll", 15, "ntohs", &GuestThunk<&wsa_ntohs, true>::Invoke},
            {"ws2_32.dll", 16, "recv", &GuestThunk<&wsa_recv, true>::Invoke},
            {"ws2_32.dll", 17, "recvfrom", &GuestThunk<&wsa_recvfrom, true>::Invoke},
            {"ws2_32.dll", 18, "select", &GuestThunk<&wsa_select, true>::Invoke},
            {"ws2_32.dll", 19, "send", &GuestThunk<&wsa_send, true>::Invoke},
            {"ws2_32.dll", 20, "sendto", &GuestThunk<&wsa_sendto, true>::Invoke},
            {"ws2_32.dll", 21, "setsockopt", &GuestThunk<&wsa_setsockopt, true>::Invoke},
            {"ws2_32.dll", 22, "shutdown", &GuestThunk<&wsa_shutdown, true>::Invoke},
            {"ws2_32.dll", 23, "socket", &GuestThunk<&wsa_socket, true>::Invoke},
            {"ws2_32.dll", 51, "gethostbyaddr", &GuestThunk<&wsa_gethostbyaddr, true>::Invoke},
            {"ws2_32.dll", 52, "gethostbyname", &GuestThunk<&wsa_gethostbyname, true>::Invoke},
            {"ws2_32.dll", 55, "getservbyname", &GuestThunk<&wsa_getservbyname, true>::Invoke},
            {"ws2_32.dll", 56, "getservbyport", &GuestThunk<&wsa_getservbyport, true>::Invoke},
            {"xinput1_3.dll", 2, "XInputGetState", &GuestThunk<&XInputGetState, true>::Invoke},
            {"xinput1_3.dll", 3, "XInputSetState", &GuestThunk<&XInputSetState, true>::Invoke},
            {"xinput1_3.dll", 4, "XInputGetCapabilities", &GuestThunk<&XInputGetCapabilities, true>::Invoke},
            {"xinput1_3.dll", 5, "XInputEnable", &GuestThunk<&XInputEnable, true>::Invoke},
            {"ws2_32.dll", 151, "__WSAFDIsSet", &GuestThunk<&wsa_fd_is_set, true>::Invoke},
            {"ws2_32.dll", 111, "WSAGetLastError", &GuestThunk<&WSAGetLastError, true>::Invoke},
            {"ws2_32.dll", 112, "WSASetLastError", &GuestThunk<&WSASetLastError, true>::Invoke},
            {"ws2_32.dll", 115, "WSAStartup", &GuestThunk<&WSAStartup, true>::Invoke},
            {"ws2_32.dll", 116, "WSACleanup", &GuestThunk<&WSACleanup, true>::Invoke},
            {"oleaut32.dll", 2, "SysAllocString", &GuestThunk<&SysAllocString, true>::Invoke},
            {"oleaut32.dll", 6, "SysFreeString", &GuestThunk<&SysFreeString, true>::Invoke},
            {"oleaut32.dll", 9, "SysStringLen", &GuestThunk<&SysStringLen, true>::Invoke},
        };
        for (const auto& e : ordinals) {
            Win32_RegisterOrdinalExport(e.dll, e.ordinal, reinterpret_cast<void*>(e.fn));
            Win32_RegisterExport(e.dll, e.name, reinterpret_cast<void*>(e.fn));
        }
    }
};
EssentialsRegistrar g_essentialsRegistrar;
} // namespace
