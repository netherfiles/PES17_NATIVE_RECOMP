#pragma once
// ============================================================================
// win32_com.h - Ponte COM guest 32-bit -> objetos host 64-bit
//
// Modelo (adaptado do host Batman, compat/batman/host/com.{h,c}):
//
//   guest object VA -> [ vtable VA ][ table index ][ host pointer (8 bytes) ]
//   guest vtable VA -> N dwords, cada um o VA de um "thunk" (0x7F000000+)
//   thunk VA        -> despachado por DispatchCall/DispatchWin32Thunk para uma
//                      função C++ stdcall que le os argumentos da pilha guest.
//
// A diferenca para o Batman: a memoria guest e a do MachineState (vetor plano),
// nao a janela fixa 0x2000000000, e o heap de objetos COM e configurado por
// BindWin32Memory (Win32_GuestHeapConfigure). Nada de estruturas Batman e
// usada sem traducao: apenas o protocolo (vtable de thunks + header de 16
// bytes) e reimplementado aqui.
// ============================================================================

#include "win32_types.h"
#include "win32_abi.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// ---------------------------------------------------------------------------
// Heap guest para objetos COM (dentro da memoria do MachineState)
// ---------------------------------------------------------------------------
extern "C" void Win32_GuestHeapConfigure(std::uint32_t base, std::uint32_t size);
extern "C" bool Win32_GuestHeapConfigured();
extern "C" std::uint32_t Win32_GuestAlloc(std::uint32_t bytes);          // 8-byte aligned, zerado
extern "C" void Win32_GuestFree(std::uint32_t address, std::uint32_t bytes);
extern "C" std::uint32_t Win32_GuestHeapUsed();
extern "C" void Win32_GuestHeapReset();                                  // apenas testes

// ---------------------------------------------------------------------------
// Chamada de codigo guest a partir do host (callbacks de enumeracao)
// ---------------------------------------------------------------------------
// Instalado por BindWin32Memory(); testes podem instalar o seu.
using Win32GuestCallFn = bool (*)(std::uint32_t target, const std::uint32_t* args, std::uint32_t nargs);
extern "C" void Win32_SetGuestCallHook(Win32GuestCallFn fn);
extern "C" bool Win32_CallGuest(std::uint32_t target, const std::uint32_t* args, std::uint32_t nargs);

// Leitura do EAX do guest depois de Win32_CallGuest (retorno de WndProc).
using Win32GuestResultFn = std::uint32_t (*)(void);
extern "C" void Win32_SetGuestResultHook(Win32GuestResultFn fn);
extern "C" std::uint32_t Win32_CallGuestEax(std::uint32_t target, const std::uint32_t* args,
                                            std::uint32_t nargs);

// ---------------------------------------------------------------------------
// Objetos COM
// ---------------------------------------------------------------------------
struct Win32ComClass;

struct Win32ComObject {
    virtual ~Win32ComObject() = default;

    Win32ComClass* cls = nullptr;
    std::uint32_t guest = 0;   // VA guest do header
    std::uint32_t index = 0;   // indice na tabela host
    std::atomic<int> refs{1};
    void (*destroy)(Win32ComObject*) = nullptr;   // nullptr => delete
};

struct Win32ComClass {
    const char* name = "";
    std::uint32_t count = 0;
    const char* const* methodNames = nullptr;
    const std::uint8_t* argCounts = nullptr;   // dwords incluindo `this`
    const GuestThunkFn* methods = nullptr;     // count entradas (stdcall)
    std::uint32_t vtable = 0;                  // construida no primeiro wrap
};

// Cria o objeto guest (header 16 bytes + extraGuestBytes) e o registra.
// Retorna 0 em falha (heap nao configurado/cheio, tabela cheia).
extern "C" std::uint32_t Win32Com_Wrap(Win32ComObject* object, Win32ComClass* cls,
                                      std::uint32_t extraGuestBytes);

// Traduz o `this` guest para o objeto host. Retorna nullptr para endereco
// invalido, alinhamento invalido, objeto ja liberado ou indice fora da tabela.
extern "C" Win32ComObject* Win32Com_Host(std::uint32_t guestThis);
extern "C" std::uint32_t Win32Com_AddRef(Win32ComObject* object);
extern "C" std::uint32_t Win32Com_Release(Win32ComObject* object);
extern "C" std::uint32_t Win32Com_GuestOf(const Win32ComObject* object);
extern "C" bool Win32Com_IsObject(std::uint32_t guestThis);
extern "C" std::uint32_t Win32Com_LiveObjects();
extern "C" void Win32Com_ResetAll();   // apenas testes: libera todos os objetos

// Vtable guest da classe (construida uma vez; thunks registrados no loader).
extern "C" std::uint32_t Win32Com_Vtable(Win32ComClass* cls);

// Slot sem implementacao real: registra no log, devolve E_NOTIMPL e limpa a
// pilha com o numero de argumentos da classe. Nunca finge sucesso.
extern "C" void Win32Com_NotImplementedThunk(GuestCPU& cpu, std::uint32_t slot);

// Um slot cujo metodo nao existe tem o thunk de "nao implementado" daquele
// indice (ver Win32Com_NotImplementedThunk).
#define WIN32_COM_THUNK(fn) reinterpret_cast<GuestThunkFn>(&GuestThunk<&fn, true>::Invoke)
