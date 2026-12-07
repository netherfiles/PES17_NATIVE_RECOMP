// Testes da ponte COM guest 32-bit -> host 64-bit (win32_com).
//
// Cobre: vtable guest com thunks, despacho host, convencao stdcall (callee
// pops), AddRef/Release, Release duplo, ponteiros invalidos/desalinhados/fora
// do range, objeto liberado, slot sem implementacao (E_NOTIMPL) e heap guest.
#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int failures = 0;
static int passes = 0;
#define CHECK(cond, msg) do { if (cond) { ++passes; std::printf("PASS: %s\n", msg); } \
    else { ++failures; std::printf("FAIL: %s\n", msg); } } while (0)

extern "C" bool Win32_InGuestRange(std::uint32_t address);

static constexpr std::uint32_t kBase = 0x00010000u;
static constexpr std::uint32_t kSize = 0x00200000u;

static void WriteU32(std::uint32_t address, std::uint32_t value) {
    std::memcpy(Win32_GuestToHost(address), &value, 4);
}
static std::uint32_t ReadU32(std::uint32_t address) {
    std::uint32_t value = 0;
    std::memcpy(&value, Win32_GuestToHost(address), 4);
    return value;
}

// ---------------------------------------------------------------------------
// Classe de teste: 4 metodos, o ultimo sem implementacao (trap).
// ---------------------------------------------------------------------------
static std::uint32_t Test_This(std::uint32_t self) { return self; }

static std::uint32_t Test_Add(std::uint32_t self, std::uint32_t a, std::uint32_t b) {
    return (self != 0) ? a + b : 0u;
}

static std::uint32_t Test_Touch(std::uint32_t self, std::uint32_t address, std::uint32_t value) {
    if (!self || !Win32_InGuestRange(address)) return 0x80070057u;
    WriteU32(address, value);
    return 0u;
}

static GuestThunkFn g_methods[4];
static Win32ComClass g_class;

static const char* const kNames[4] = {"This", "Add", "Touch", "NotImplemented"};
static const std::uint8_t kArgs[4] = {1, 3, 3, 1};

static struct TestClassInit {
    TestClassInit() {
        g_methods[0] = WIN32_COM_THUNK(Test_This);
        g_methods[1] = WIN32_COM_THUNK(Test_Add);
        g_methods[2] = WIN32_COM_THUNK(Test_Touch);
        g_methods[3] = nullptr;
        g_class.name = "TestObject";
        g_class.count = 4;
        g_class.methodNames = kNames;
        g_class.argCounts = kArgs;
        g_class.methods = g_methods;
    }
} g_init;

// Chama um thunk com a pilha guest montada como o codigo recompilado monta:
// [retaddr][arg0][arg1]... e ESP apontando para o retorno.
struct CallOutcome { bool dispatched; std::uint32_t eax; std::uint32_t esp; };

static CallOutcome Invoke(std::uint32_t thunk, const std::vector<std::uint32_t>& args) {
    const std::uint32_t top = kBase + kSize - 0x100u;
    std::uint32_t esp = top;
    // x86: o caller empilha os argumentos (ultimo primeiro) e o `call` empilha o
    // endereco de retorno por ultimo; ESP aponta para o retorno.
    for (auto it = args.rbegin(); it != args.rend(); ++it) { esp -= 4; WriteU32(esp, *it); }
    esp -= 4; WriteU32(esp, 0x00400000u);
    GuestCPU cpu;
    cpu.eax = 0;
    cpu.edx = 0;
    cpu.esp = esp;
    const bool dispatched = Win32_DispatchThunk(cpu, thunk);
    return CallOutcome{dispatched, cpu.eax, cpu.esp};
}

static std::uint32_t MethodThunk(std::uint32_t object, std::uint32_t slot) {
    const std::uint32_t vtable = ReadU32(object);
    return ReadU32(vtable + 4u * slot);
}

int main() {
    void* memory = std::calloc(1, kSize);
    if (!memory) { std::printf("FAIL: sem memoria para o teste\n"); return 1; }
    Win32_ConfigureGuestMemory(memory, kBase, kBase + kSize);
    Win32_GuestHeapConfigure(kBase + 0x1000u, 0x00100000u);
    CHECK(Win32_GuestHeapConfigured(), "heap guest configurado dentro da memoria guest");

    auto* object = new Win32ComObject();
    const std::uint32_t guest = Win32Com_Wrap(object, &g_class, 8);
    CHECK(guest != 0, "Win32Com_Wrap cria o objeto guest");
    CHECK(guest >= kBase + 0x1000u, "objeto guest dentro do heap configurado");
    CHECK((guest & 7u) == 0, "objeto guest alinhado em 8 bytes");
    CHECK(Win32Com_Host(guest) == object, "Win32Com_Host traduz de volta o objeto host");
    CHECK(Win32Com_GuestOf(object) == guest, "Win32Com_GuestOf devolve o VA guest");
    CHECK(Win32Com_LiveObjects() == 1, "um objeto vivo na tabela");

    const std::uint32_t vtable = ReadU32(guest);
    CHECK(vtable != 0 && vtable != guest, "header guest aponta para uma vtable separada");
    bool allThunks = true;
    for (std::uint32_t slot = 0; slot < 4; ++slot) {
        const std::uint32_t thunk = ReadU32(vtable + 4u * slot);
        allThunks = allThunks && thunk != 0 && Win32_IsThunkAddress(thunk) && Win32_ResolveThunk(thunk) != nullptr;
    }
    CHECK(allThunks, "todos os slots da vtable apontam para thunks resolviveis");
    CHECK(ReadU32(vtable + 4u * 0) != ReadU32(vtable + 4u * 1), "slots usam thunks distintos");

    // Despacho e convencao stdcall: 3 argumentos + retorno = 16 bytes.
    const CallOutcome add = Invoke(MethodThunk(guest, 1), {guest, 20u, 22u});
    CHECK(add.dispatched, "thunk do metodo Add despachado");
    CHECK(add.eax == 42u, "Add devolve o resultado host (42) em EAX");
    CHECK(add.esp == kBase + kSize - 0x100u, "thunk stdcall limpa retorno+3 argumentos (ESP balanceado)");

    const CallOutcome self = Invoke(MethodThunk(guest, 0), {guest});
    CHECK(self.eax == guest, "ARG(0) e o `this` guest");

    const std::uint32_t scratch = kBase + 0x8000u;
    const CallOutcome touch = Invoke(MethodThunk(guest, 2), {guest, scratch, 0xCAFEBABEu});
    CHECK(touch.eax == 0u && ReadU32(scratch) == 0xCAFEBABEu, "argumentos guest chegam a implementacao host");

    // Slot sem implementacao: E_NOTIMPL, sem tocar a pilha errado.
    const CallOutcome todo = Invoke(MethodThunk(guest, 3), {guest});
    CHECK(todo.dispatched, "thunk de slot nao implementado existe");
    CHECK(todo.eax == 0x80004001u, "slot nao implementado devolve E_NOTIMPL");
    CHECK(todo.esp == kBase + kSize - 0x100u, "slot nao implementado limpa retorno+1 argumento");

    // AddRef/Release reais.
    CHECK(Win32Com_AddRef(object) == 2u, "AddRef leva a contagem a 2");
    CHECK(Win32Com_Release(object) == 1u, "Release leva a contagem a 1 sem destruir");
    CHECK(Win32Com_Host(guest) == object, "objeto continua valido com 1 referencia");

    // Ponteiros invalidos.
    CHECK(Win32Com_Host(0) == nullptr, "this = 0 rejeitado");
    CHECK(Win32Com_Host(guest + 4u) == nullptr, "this desalinhado rejeitado");
    CHECK(Win32Com_Host(kBase + kSize - 4u) == nullptr, "this fora do heap/objeto rejeitado");
    CHECK(Win32Com_Host(0xFFFFFFF0u) == nullptr, "this fora do range guest rejeitado");

    // Ultima referencia: objeto liberado e header zerado.
    CHECK(Win32Com_Release(object) == 0u, "Release final destroi o objeto");
    CHECK(Win32Com_LiveObjects() == 0, "tabela de objetos vazia apos destruicao");
    CHECK(Win32Com_Host(guest) == nullptr, "objeto liberado nao e mais traduzivel");
    CHECK(ReadU32(guest) == 0, "header guest zerado no Release final");
    const std::uint32_t addThunk = ReadU32(vtable + 4u * 1);
    const CallOutcome stale = Invoke(addThunk, {guest, 1u, 2u});
    CHECK(stale.dispatched, "metodo em objeto liberado ainda despacha e nao derruba o host");

    // Release sem referencia nao libera duas vezes.
    auto* doubleRelease = new Win32ComObject();
    const std::uint32_t guest2 = Win32Com_Wrap(doubleRelease, &g_class, 0);
    CHECK(guest2 != 0, "segundo objeto criado");
    Win32Com_Release(doubleRelease);
    CHECK(Win32Com_LiveObjects() == 0, "Release duplo nao corrompe a tabela");

    // Heap guest reutiliza blocos liberados.
    const std::uint32_t usedBefore = Win32_GuestHeapUsed();
    const std::uint32_t block = Win32_GuestAlloc(64);
    CHECK(block != 0, "Win32_GuestAlloc devolve VA guest");
    CHECK(Win32_GuestHeapUsed() > usedBefore, "uso do heap contabilizado");
    Win32_GuestFree(block, 64);
    CHECK(Win32_GuestAlloc(64) == block, "bloco liberado e reutilizado (first-fit)");

    Win32Com_ResetAll();
    std::free(memory);
    std::printf("\nRESULTADO: %d PASS, %d FAIL\n", passes, failures);
    return failures ? 1 : 0;
}
