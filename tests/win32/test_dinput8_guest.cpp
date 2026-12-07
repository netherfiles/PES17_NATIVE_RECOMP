// Testes do DirectInput 8 sobre a ponte COM guest.
//
// Cobre: DirectInput8Create com IID A/W, IID invalido, vtable de 11 metodos,
// AddRef/Release, GetDeviceStatus/FindDevice com GUIDs reais, EnumDevices com
// callback guest de verdade (hook), registro de dispositivos da plataforma e
// CreateDevice recusado honestamente (interface de leitura nao implementada).
#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"
#include "dinput8_guest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" bool Win32_InGuestRange(std::uint32_t address);

static int failures = 0;
static int passes = 0;
#define CHECK(cond, msg) do { if (cond) { ++passes; std::printf("PASS: %s\n", msg); } \
    else { ++failures; std::printf("FAIL: %s\n", msg); } } while (0)

static constexpr std::uint32_t kBase = 0x00010000u;
static constexpr std::uint32_t kSize = 0x00200000u;
static constexpr std::uint32_t kDI_OK = 0u;
static constexpr std::uint32_t kDIERR_DEVICENOTREG = 0x80040154u;
static constexpr std::uint32_t kDIERR_UNSUPPORTED = 0x80004001u;
static constexpr std::uint32_t kE_NOINTERFACE = 0x80004002u;

static const std::uint8_t kIID_IDirectInput8A[16] = {0x30,0x80,0x79,0xBF,0x3A,0x48,0xA2,0x4D,0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00};
static const std::uint8_t kIID_IDirectInput8W[16] = {0x31,0x80,0x79,0xBF,0x3A,0x48,0xA2,0x4D,0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00};
static const std::uint8_t kIID_Bogus[16] = {0xAA,0xBB,0xCC,0xDD,0,0,0,0,0,0,0,0,0,0,0,0};
static const std::uint8_t kGUID_SysKeyboard[16] = {0x61,0x2B,0x1D,0x6F,0xA0,0xD5,0xCF,0x11,0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00};

static void WriteU32(std::uint32_t address, std::uint32_t value) {
    std::memcpy(Win32_GuestToHost(address), &value, 4);
}
static std::uint32_t ReadU32(std::uint32_t address) {
    std::uint32_t value = 0;
    std::memcpy(&value, Win32_GuestToHost(address), 4);
    return value;
}
static void WriteBytes(std::uint32_t address, const void* data, std::size_t size) {
    std::memcpy(Win32_GuestToHost(address), data, size);
}

struct CallOutcome { bool dispatched; std::uint32_t eax; std::uint32_t esp; };

static std::uint32_t MethodThunk(std::uint32_t object, std::uint32_t slot) {
    return ReadU32(ReadU32(object) + 4u * slot);
}

static CallOutcome InvokeThunk(std::uint32_t thunk, const std::vector<std::uint32_t>& args) {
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

static CallOutcome Call(std::uint32_t object, std::uint32_t slot, std::vector<std::uint32_t> args) {
    args.insert(args.begin(), object);
    return InvokeThunk(MethodThunk(object, slot), args);
}

// Hook de chamada guest: registra o que o EnumDevices entregou ao callback.
static std::vector<std::uint32_t> g_callbackInstances;
static std::vector<std::uint32_t> g_callbackRefs;
// O EnumDevices libera a instancia ao final: o teste copia o conteudo no hook.
static std::vector<std::array<std::uint8_t, 1100>> g_callbackBytes;
static bool GuestCallHook(std::uint32_t target, const std::uint32_t* args, std::uint32_t nargs) {
    (void)target;
    if (nargs != 2) return false;
    g_callbackInstances.push_back(args[0]);
    g_callbackRefs.push_back(args[1]);
    std::array<std::uint8_t, 1100> copy{};
    if (Win32_InGuestRange(args[0])) std::memcpy(copy.data(), Win32_GuestToHost(args[0]), copy.size());
    g_callbackBytes.push_back(copy);
    return true;
}

int main() {
    void* memory = std::calloc(1, kSize);
    if (!memory) { std::printf("FAIL: sem memoria para o teste\n"); return 1; }
    Win32_ConfigureGuestMemory(memory, kBase, kBase + kSize);
    Win32_GuestHeapConfigure(kBase + 0x2000u, 0x00100000u);
    Win32_SetGuestCallHook(&GuestCallHook);

    const std::uint32_t create = Win32_ResolveImport("dinput8.dll", "DirectInput8Create");
    CHECK(create != 0 && Win32_IsThunkAddress(create), "dinput8.dll!DirectInput8Create registrado");

    const std::uint32_t iidW = kBase + 0x10000u;
    const std::uint32_t iidA = kBase + 0x10020u;
    const std::uint32_t iidBad = kBase + 0x10040u;
    WriteBytes(iidW, kIID_IDirectInput8W, 16);
    WriteBytes(iidA, kIID_IDirectInput8A, 16);
    WriteBytes(iidBad, kIID_Bogus, 16);

    const std::uint32_t out = kBase + 0x10100u;
    const CallOutcome madeW = InvokeThunk(create, {0u, 0x0800u, iidW, out, 0u});
    const std::uint32_t inputW = ReadU32(out);
    CHECK(madeW.eax == kDI_OK && inputW != 0, "DirectInput8Create(IID_W) devolve IDirectInput8");
    CHECK(Win32Com_IsObject(inputW), "objeto devolvido e COM guest registrado");
    CHECK(madeW.esp == kBase + kSize - 0x100u, "DirectInput8Create limpa 5 argumentos + retorno");

    CHECK(InvokeThunk(create, {0u, 0x0800u, iidBad, out, 0u}).eax == kE_NOINTERFACE,
          "IID desconhecido = E_NOINTERFACE");
    CHECK(InvokeThunk(create, {0u, 0x0700u, iidW, out, 0u}).eax != kDI_OK, "versao errada e recusada");
    CHECK(InvokeThunk(create, {0u, 0x0800u, iidW, out, 1u}).eax != kDI_OK, "agregacao e recusada");

    // Vtable de 11 metodos, todos com thunk real.
    bool vtableOk = true;
    for (std::uint32_t slot = 0; slot < 11; ++slot) {
        const std::uint32_t thunk = ReadU32(ReadU32(inputW) + 4u * slot);
        vtableOk = vtableOk && Win32_IsThunkAddress(thunk) && Win32_ResolveThunk(thunk) != nullptr;
    }
    CHECK(vtableOk, "vtable do IDirectInput8 tem 11 thunks resolviveis");

    // QueryInterface
    const std::uint32_t out2 = kBase + 0x10200u;
    CHECK(Call(inputW, 0, {iidW, out2}).eax == kDI_OK && ReadU32(out2) == inputW,
          "QueryInterface(IID_W) devolve o mesmo objeto");
    CHECK(Call(inputW, 0, {iidW, out2}).eax == kDI_OK, "segundo QueryInterface tambem responde");
    CHECK(Call(inputW, 2, {}).eax == 2u, "Release baixa a contagem para 2 (uma das refs do QI)");
    CHECK(Call(inputW, 2, {}).eax == 1u, "Release baixa a contagem para 1 (outra ref do QI)");
    CHECK(Call(inputW, 0, {iidBad, out2}).eax == kE_NOINTERFACE && ReadU32(out2) == 0,
          "QueryInterface de IID desconhecido falha");

    // Dispositivos publicados pela plataforma (teclado/mouse + um gamepad)
    CHECK(Win32Input_DeviceCount() == 2u, "registro inicia com teclado e mouse do sistema");
    Win32InputDeviceDesc pad{};
    pad.type = DI8DEVTYPE_GAMEPAD;
    std::memset(pad.instance, 0x11, 16);
    std::memset(pad.product, 0x22, 16);
    pad.instanceName = "Android Gamepad";
    pad.productName = "Android Gamepad (test)";
    pad.usagePage = 0x01;
    pad.usage = 0x05;
    CHECK(Win32Input_RegisterDevice(&pad), "plataforma registra um gamepad real");
    CHECK(Win32Input_DeviceCount() == 3u, "registro passa a ter tres dispositivos");

    // GetDeviceStatus / FindDevice com GUID real
    const std::uint32_t keyboardGuid = kBase + 0x10300u;
    WriteBytes(keyboardGuid, kGUID_SysKeyboard, 16);
    CHECK(Call(inputW, 5, {keyboardGuid}).eax == kDI_OK, "GetDeviceStatus do teclado = DI_OK");
    CHECK(Call(inputW, 5, {iidBad}).eax == kDIERR_DEVICENOTREG, "GetDeviceStatus de GUID desconhecido falha");
    const std::uint32_t foundOut = kBase + 0x10400u;
    CHECK(Call(inputW, 8, {keyboardGuid, 0u, foundOut}).eax == kDI_OK, "FindDevice encontra o teclado");

    // EnumDevices chama o callback guest de verdade
    g_callbackInstances.clear();
    g_callbackRefs.clear();
    g_callbackBytes.clear();
    const std::uint32_t reference = 0xDEADBEEFu;
    CHECK(Call(inputW, 4, {0u, 0x00401234u, reference, 1u}).eax == kDI_OK, "EnumDevices(ALL) = DI_OK");
    CHECK(g_callbackInstances.size() == 3u, "callback guest recebeu os tres dispositivos");
    CHECK(!g_callbackRefs.empty() && g_callbackRefs[0] == reference, "pvRef do callback preservado");
    CHECK(Win32_InGuestRange(g_callbackInstances[0]), "DIDEVICEINSTANCEW entregue em memoria guest");
    {
        const std::uint8_t* instance = g_callbackBytes[0].data();
        std::uint32_t size = 0;
        std::memcpy(&size, instance, 4);
        CHECK(size == 1100u, "dwSize = sizeof(DIDEVICEINSTANCEW)");
        CHECK(std::memcmp(instance + 4, kGUID_SysKeyboard, 16) == 0, "guidInstance do teclado correto");
        const WCHAR* name = reinterpret_cast<const WCHAR*>(instance + 40);
        bool nameOk = name[0] == 'K';
        for (int i = 0; nameOk && i < 8; ++i) nameOk = (name[i] == static_cast<WCHAR>("Keyboard"[i]));
        CHECK(nameOk, "tszInstanceName traz 'Keyboard'");
    }

    g_callbackInstances.clear();
    g_callbackBytes.clear();
    CHECK(Call(inputW, 4, {0x15u, 0x00401234u, 0u, 1u}).eax == kDI_OK, "EnumDevices(GAMEPAD) = DI_OK");
    CHECK(g_callbackInstances.size() == 1u, "filtro por tipo entrega apenas o gamepad");

    // CreateDevice: GUID registrado, mas a interface de dispositivo nao existe ainda
    const std::uint32_t deviceOut = kBase + 0x10500u;
    CHECK(Call(inputW, 3, {keyboardGuid, deviceOut}).eax == kDIERR_UNSUPPORTED,
          "CreateDevice recusa honestamente (IDirectInputDevice8 nao implementado)");
    CHECK(ReadU32(deviceOut) == 0, "CreateDevice nao devolve objeto falso");
    CHECK(Call(inputW, 3, {iidBad, deviceOut}).eax == kDIERR_DEVICENOTREG, "CreateDevice de GUID desconhecido falha");

    CHECK(Call(inputW, 7, {0x00400000u, 0x0800u, 0u}).eax == kDI_OK, "Initialize com instancia valida");
    CHECK(Call(inputW, 7, {0x00400000u, 0x0800u, 1u}).eax != kDI_OK, "Initialize rejeita agregacao");

    CHECK(Call(inputW, 2, {}).eax == 0u, "Release final destroi o IDirectInput8");
    CHECK(Win32Com_LiveObjects() == 0, "nenhum objeto COM vazado");

    Win32Input_ClearDevices();
    Win32Com_ResetAll();
    std::free(memory);
    std::printf("\nRESULTADO: %d PASS, %d FAIL\n", passes, failures);
    return failures ? 1 : 0;
}
