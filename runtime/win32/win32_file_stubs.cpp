// ============================================================================
// win32_file_stubs.cpp - Tradução de ponteiros guest <-> host
//
// O runtime recompilado guarda endereços de 32 bits, enquanto a camada Win32
// recebe ponteiros do host. Estas funções aplicam o deslocamento configurado
// por BindWin32Memory() para que buffers e strings na memória do guest sejam
// acessíveis pelas funções Win32.
// ============================================================================
#include "win32_types.h"

#include <cstdint>

namespace {

std::uintptr_t g_hostBase = 0;    // host = g_hostBase + guest
std::uint32_t  g_guestLo = 0;
std::uint64_t  g_guestHi = 0;
bool           g_mapped = false;

bool InGuestRange(std::uint32_t address) {
    return g_mapped &&
        static_cast<std::uint64_t>(address) >= g_guestLo &&
        static_cast<std::uint64_t>(address) < g_guestHi;
}

} // namespace

extern "C" void Win32_ConfigureGuestMemory(
    void* host_base,
    std::uint32_t guest_lo,
    std::uint64_t guest_hi) {

    g_hostBase = reinterpret_cast<std::uintptr_t>(host_base);
    g_guestLo = guest_lo;
    g_guestHi = guest_hi;
    g_mapped = guest_hi > guest_lo;
    Win32_Log("Win32 guest memory: host base %p, guest 0x%x..0x%llx",
              host_base, guest_lo, static_cast<unsigned long long>(guest_hi));
}

extern "C" void* Win32_GuestToHost(std::uint32_t guestAddress) {
    if (guestAddress == 0) return nullptr;
    if (!InGuestRange(guestAddress))
        return reinterpret_cast<void*>(static_cast<std::uintptr_t>(guestAddress));
    return reinterpret_cast<void*>(g_hostBase + (guestAddress - g_guestLo));
}

extern "C" std::uint32_t Win32_HostToGuest(const void* hostPointer) {
    const std::uintptr_t host = reinterpret_cast<std::uintptr_t>(hostPointer);
    if (!host) return 0;
    if (g_mapped && host >= g_hostBase && host - g_hostBase < (g_guestHi - g_guestLo))
        return static_cast<std::uint32_t>(g_guestLo + (host - g_hostBase));
    return static_cast<std::uint32_t>(host);
}
