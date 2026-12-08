// ============================================================================
// win32_com.cpp - Ponte COM guest 32-bit <-> host 64-bit
//
// Protocolo (o mesmo do host Batman, adaptado a memoria do MachineState):
//   header guest de 16 bytes: [vtable VA][indice][ponteiro host 8 bytes]
//   vtable guest: N dwords com VAs de thunk (registrados no loader Win32)
//   chamada: o codigo recompilado le a vtable, chama o VA do thunk, e o
//   dispatcher entrega a GuestCPU; o thunk stdcall le os argumentos da pilha
//   guest e limpa os argumentos (callee-pops), como no x86.
//
// AddRef/Release sao reais (atomicos). Um objeto liberado tem o header zerado
// e o indice removido da tabela: qualquer chamada posterior e rejeitada.
// ============================================================================

#include "win32_com.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

extern "C" bool Win32_InGuestRange(std::uint32_t address);

namespace {

// ---------------------------------------------------------------------------
// Heap guest (bump + free list)
// ---------------------------------------------------------------------------
std::mutex g_heapMutex;
std::uint32_t g_heapBase = 0;
std::uint32_t g_heapSize = 0;
std::uint32_t g_heapCursor = 0;
std::uint32_t g_heapUsed = 0;
std::vector<std::pair<std::uint32_t, std::uint32_t>> g_freeBlocks;   // {addr, size}

constexpr std::uint32_t kAlign = 8u;

std::uint32_t AlignUp(std::uint32_t v) { return (v + kAlign - 1u) & ~(kAlign - 1u); }

bool HeapRangeOk(std::uint32_t base, std::uint32_t size) {
    if (size == 0) return false;
    if (!Win32_InGuestRange(base)) return false;
    return Win32_InGuestRange(base + size - 1u);
}

extern "C" void Win32_GuestHeapConfigure(std::uint32_t base, std::uint32_t size) {
    std::lock_guard<std::mutex> lock(g_heapMutex);
    if (!HeapRangeOk(base, size)) {
        Win32_Log("[com] heap guest recusado: 0x%08X+0x%X fora da memoria guest", base, size);
        g_heapBase = g_heapSize = g_heapCursor = 0;
        g_freeBlocks.clear();
        return;
    }
    g_heapBase = base;
    g_heapSize = size;
    g_heapCursor = 0;
    g_heapUsed = 0;
    g_freeBlocks.clear();
    Win32_Log("[com] heap guest 0x%08X..0x%08X (%u KiB)", base, base + size,
              static_cast<unsigned>(size / 1024u));
}

extern "C" bool Win32_GuestHeapConfigured() {
    std::lock_guard<std::mutex> lock(g_heapMutex);
    return g_heapBase != 0 && g_heapSize != 0;
}

extern "C" std::uint32_t Win32_GuestAlloc(std::uint32_t bytes) {
    if (bytes == 0) bytes = 1;
    const std::uint32_t need = AlignUp(bytes);
    std::lock_guard<std::mutex> lock(g_heapMutex);
    if (!g_heapBase) return 0;

    // first-fit na lista de blocos liberados
    for (std::size_t i = 0; i < g_freeBlocks.size(); ++i) {
        auto& block = g_freeBlocks[i];
        if (block.second < need) continue;
        const std::uint32_t addr = block.first;
        if (block.second == need) g_freeBlocks.erase(g_freeBlocks.begin() + static_cast<long>(i));
        else { block.first += need; block.second -= need; }
        std::memset(Win32_GuestToHost(addr), 0, need);
        g_heapUsed += need;
        return addr;
    }

    if (g_heapCursor + need > g_heapSize) {
        Win32_Log("[com] heap guest esgotado (pedido %u, usado %u de %u)", need, g_heapUsed, g_heapSize);
        return 0;
    }
    const std::uint32_t addr = g_heapBase + g_heapCursor;
    g_heapCursor += need;
    g_heapUsed += need;
    std::memset(Win32_GuestToHost(addr), 0, need);
    return addr;
}

extern "C" void Win32_GuestFree(std::uint32_t address, std::uint32_t bytes) {
    if (!address || !bytes) return;
    const std::uint32_t size = AlignUp(bytes);
    std::lock_guard<std::mutex> lock(g_heapMutex);
    if (!g_heapBase || address < g_heapBase || address >= g_heapBase + g_heapSize) return;
    std::memset(Win32_GuestToHost(address), 0, size);
    g_freeBlocks.emplace_back(address, size);
    g_heapUsed -= (g_heapUsed >= size) ? size : g_heapUsed;
}

extern "C" std::uint32_t Win32_GuestHeapUsed() {
    std::lock_guard<std::mutex> lock(g_heapMutex);
    return g_heapUsed;
}

extern "C" void Win32_GuestHeapReset() {
    std::lock_guard<std::mutex> lock(g_heapMutex);
    g_heapCursor = 0;
    g_heapUsed = 0;
    g_freeBlocks.clear();
}

// ---------------------------------------------------------------------------
// Tabela de objetos host
// ---------------------------------------------------------------------------
constexpr std::uint32_t kMaxObjects = 4096u;
constexpr std::uint32_t kGuestHeader = 16u;
constexpr std::uint32_t kGuestHostPointer = 8u;

std::mutex g_comMutex;
Win32ComObject* g_objects[kMaxObjects] = {};
std::uint32_t g_objectHint = 1;

std::uint32_t g_trapSlots[128] = {};   // VA do thunk de "nao implementado" por slot
std::uint32_t g_trapArgs[128] = {};
const char* g_trapNames[128] = {};

std::uint32_t GuestThunkFor(const char* cls, std::uint32_t slot, GuestThunkFn fn) {
    char name[160];
    std::snprintf(name, sizeof name, "%s#%u", cls, slot);
    const std::uint32_t va = Win32_RegisterExport("__guestcom__", name,
                                                  reinterpret_cast<void*>(fn));
    if (!va) Win32_Log("[com] thunk nao registrado: %s", name);
    return va;
}

// ---------------------------------------------------------------------------
// Thunk de slot sem implementacao. Precisa do indice do slot para saber
// quantos dwords limpar e qual metodo reportar; `this` da o objeto/classe.
// ---------------------------------------------------------------------------
template <std::uint32_t Slot>
void TrapSlot(GuestCPU& cpu) {
    std::uint32_t obj = 0;
    if (Win32_InGuestRange(cpu.esp + 4u)) obj = win32abi::ReadU32(cpu.esp + 4u);
    Win32ComObject* host = Win32Com_Host(obj);
    const std::uint32_t nargs = host ? host->cls->argCounts[Slot] : 1u;
    if (host)
        Win32_Log("[com] %s::%s nao implementado (this=%08X)", host->cls->name,
                  host->cls->methodNames[Slot], obj);
    else
        Win32_Log("[com] slot %u chamado com this invalido (%08X)", Slot, obj);
    cpu.eax = 0x80004001u;   // E_NOTIMPL
    cpu.esp += 4u + 4u * nargs;
}

using TrapFn = void (*)(GuestCPU&);

template <std::size_t... I>
constexpr std::array<TrapFn, sizeof...(I)> MakeTraps(std::index_sequence<I...>) {
    return { &TrapSlot<static_cast<std::uint32_t>(I)>... };
}

const std::array<TrapFn, 128> kTraps = MakeTraps(std::make_index_sequence<128>{});

Win32GuestCallFn g_guestCall = nullptr;
Win32GuestResultFn g_guestResult = nullptr;

std::uint32_t TrapThunkVa(std::uint32_t slot, const char* name) {
    if (slot >= kTraps.size()) return 0;
    if (g_trapSlots[slot]) return g_trapSlots[slot];
    g_trapNames[slot] = name;
    g_trapArgs[slot] = 1;
    g_trapSlots[slot] = GuestThunkFor("__notimpl__", slot, kTraps[slot]);
    return g_trapSlots[slot];
}

} // namespace

// ---------------------------------------------------------------------------
// Gancho de chamada guest (instalado por BindWin32Memory)
// ---------------------------------------------------------------------------
extern "C" void Win32_SetGuestCallHook(Win32GuestCallFn fn) { g_guestCall = fn; }

// Resultado (EAX) da ultima chamada guest: usado por SendMessage/WndProc para
// devolver ao guest o valor que o codigo recompilado retornou.
extern "C" void Win32_SetGuestResultHook(Win32GuestResultFn fn) { g_guestResult = fn; }

extern "C" std::uint32_t Win32_CallGuestEax(std::uint32_t target, const std::uint32_t* args,
                                            std::uint32_t nargs) {
    if (!Win32_CallGuest(target, args, nargs)) return 0;
    Win32GuestResultFn fn = g_guestResult;
    return fn ? fn() : 0;
}

extern "C" bool Win32_CallGuest(std::uint32_t target, const std::uint32_t* args, std::uint32_t nargs) {
    Win32GuestCallFn fn = g_guestCall;
    if (!fn || !target) return false;
    return fn(target, args, nargs);
}

// ---------------------------------------------------------------------------
// Vtable
// ---------------------------------------------------------------------------
extern "C" std::uint32_t Win32Com_Vtable(Win32ComClass* cls) {
    if (!cls || cls->count == 0) return 0;
    if (cls->count > 128u) {
        Win32_Log("[com] classe %s tem %u metodos (maximo 128)", cls->name, cls->count);
        return 0;
    }
    std::lock_guard<std::mutex> lock(g_comMutex);
    if (cls->vtable) return cls->vtable;

    const std::uint32_t vtable = Win32_GuestAlloc(4u * cls->count);
    if (!vtable) {
        Win32_Log("[com] sem memoria guest para a vtable de %s", cls->name);
        return 0;
    }
    std::uint32_t* slots = static_cast<std::uint32_t*>(Win32_GuestToHost(vtable));
    for (std::uint32_t i = 0; i < cls->count; ++i) {
        GuestThunkFn fn = cls->methods ? cls->methods[i] : nullptr;
        slots[i] = fn ? GuestThunkFor(cls->name, i, fn) : TrapThunkVa(i, cls->methodNames ? cls->methodNames[i] : "?");
        if (!slots[i]) {
            Win32_Log("[com] vtable de %s incompleta no slot %u", cls->name, i);
            Win32_GuestFree(vtable, 4u * cls->count);
            return 0;
        }
    }
    cls->vtable = vtable;
    Win32_Log("[com] vtable %s (%u metodos) em 0x%08X", cls->name, cls->count, vtable);
    return vtable;
}

extern "C" std::uint32_t Win32Com_Wrap(Win32ComObject* object, Win32ComClass* cls,
                                      std::uint32_t extraGuestBytes) {
    if (!object || !cls) return 0;
    const std::uint32_t vtable = Win32Com_Vtable(cls);
    if (!vtable) return 0;

    std::uint32_t index = 0;
    {
        std::lock_guard<std::mutex> lock(g_comMutex);
        for (std::uint32_t n = 0; n < kMaxObjects; ++n) {
            const std::uint32_t i = (g_objectHint + n) % kMaxObjects;
            if (i && !g_objects[i]) { index = i; break; }
        }
        if (!index) {
            Win32_Log("[com] tabela de objetos cheia");
            return 0;
        }
    }

    const std::uint32_t guest = Win32_GuestAlloc(kGuestHeader + extraGuestBytes);
    if (!guest) return 0;

    {
        std::lock_guard<std::mutex> lock(g_comMutex);
        g_objects[index] = object;
        g_objectHint = (index + 1u) % kMaxObjects;
    }

    object->cls = cls;
    object->guest = guest;
    object->index = index;
    object->refs.store(1, std::memory_order_relaxed);

    std::uint8_t* header = static_cast<std::uint8_t*>(Win32_GuestToHost(guest));
    std::uint32_t vt = vtable;
    std::uint32_t idx = index;
    std::memcpy(header, &vt, 4);
    std::memcpy(header + 4, &idx, 4);
    Win32ComObject* self = object;   // ponteiro host de 64 bits no header guest
    std::memcpy(header + kGuestHostPointer, &self, sizeof self);
    return guest;
}

extern "C" Win32ComObject* Win32Com_Host(std::uint32_t guestThis) {
    // Rejeita o endereco nulo, fora do heap e desalinhado sem tocar memoria.
    if (!guestThis || (guestThis & (kAlign - 1u))) return nullptr;
    if (!Win32_InGuestRange(guestThis)) return nullptr;
    const std::uint8_t* header = static_cast<const std::uint8_t*>(Win32_GuestToHost(guestThis));
    if (!header) return nullptr;

    std::uint32_t index = 0;
    std::memcpy(&index, header + 4, 4);
    if (index == 0 || index >= kMaxObjects) return nullptr;

    Win32ComObject* object = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_comMutex);
        object = g_objects[index];
    }
    if (!object) return nullptr;

    Win32ComObject* recorded = nullptr;
    std::memcpy(&recorded, header + kGuestHostPointer, sizeof recorded);
    if (recorded != object || object->guest != guestThis) return nullptr;
    return object;
}

extern "C" std::uint32_t Win32Com_AddRef(Win32ComObject* object) {
    if (!object) return 0;
    return static_cast<std::uint32_t>(object->refs.fetch_add(1, std::memory_order_relaxed) + 1);
}

extern "C" std::uint32_t Win32Com_Release(Win32ComObject* object) {
    if (!object) return 0;
    const int refs = object->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (refs > 0) return static_cast<std::uint32_t>(refs);
    if (refs < 0) {
        // Release sem AddRef correspondente: nao libera duas vezes.
        object->refs.store(1, std::memory_order_relaxed);
        Win32_Log("[com] Release em objeto com refs=0 (%s)", object->cls ? object->cls->name : "?");
        return 0;
    }

    const std::uint32_t guest = object->guest;
    const std::uint32_t index = object->index;
    {
        std::lock_guard<std::mutex> lock(g_comMutex);
        if (index < kMaxObjects && g_objects[index] == object) g_objects[index] = nullptr;
    }
    if (guest) {
        std::memset(Win32_GuestToHost(guest), 0, kGuestHeader);
        Win32_GuestFree(guest, kGuestHeader);
    }
    object->guest = 0;
    object->index = 0;
    if (object->destroy) object->destroy(object);
    else delete object;
    return 0;
}

extern "C" std::uint32_t Win32Com_GuestOf(const Win32ComObject* object) {
    return object ? object->guest : 0;
}

extern "C" bool Win32Com_IsObject(std::uint32_t guestThis) {
    return Win32Com_Host(guestThis) != nullptr;
}

extern "C" std::uint32_t Win32Com_LiveObjects() {
    std::lock_guard<std::mutex> lock(g_comMutex);
    std::uint32_t live = 0;
    for (std::uint32_t i = 1; i < kMaxObjects; ++i) if (g_objects[i]) ++live;
    return live;
}

extern "C" void Win32Com_ResetAll() {
    std::vector<Win32ComObject*> all;
    {
        std::lock_guard<std::mutex> lock(g_comMutex);
        for (std::uint32_t i = 1; i < kMaxObjects; ++i) {
            if (g_objects[i]) { all.push_back(g_objects[i]); g_objects[i] = nullptr; }
        }
        g_objectHint = 1;
    }
    for (Win32ComObject* object : all) {
        if (object->guest) {
            std::memset(Win32_GuestToHost(object->guest), 0, kGuestHeader);
            Win32_GuestFree(object->guest, kGuestHeader);
        }
        object->guest = 0;
        object->index = 0;
        if (object->destroy) object->destroy(object);
        else delete object;
    }
    Win32_GuestHeapReset();
}
