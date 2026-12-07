// Testes do Direct3D 9 sobre a ponte COM guest.
//
// Um backend de teste implementa createDevice/destroyDevice/reset/beginScene/
// endScene/clear/present e conta chamadas: assim a cadeia
// Direct3DCreate9 -> IDirect3D9 -> CreateDevice -> IDirect3DDevice9 ->
// swapchain -> backbuffer (LockRect real) -> Present e exercitada de ponta a
// ponta, sem GPU e sem fingir frames.
#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"
#include "d3d9_guest.h"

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
static constexpr std::uint32_t kSize = 0x00600000u;
static constexpr std::uint32_t kD3D_OK = 0u;
static constexpr std::uint32_t kD3DERR_INVALIDCALL = 0x8876086Cu;
static constexpr std::uint32_t kD3DERR_NOTAVAILABLE = 0x8876086Au;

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
    const std::uint32_t top = kBase + 0x2000u;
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
    args.insert(args.begin(), object);   // `this`
    return InvokeThunk(MethodThunk(object, slot), args);
}

// ---------------------------------------------------------------------------
// Backend de teste
// ---------------------------------------------------------------------------
struct BackendCounters {
    int created = 0, destroyed = 0, resets = 0, begins = 0, ends = 0, clears = 0, presents = 0;
    std::uint32_t lastWidth = 0, lastHeight = 0, lastClearColor = 0;
};
static BackendCounters g_counters;
static std::uint8_t g_caps[304];

static void* BackendCreate(const D3DPRESENT_PARAMETERS9* pp, std::int32_t* outHr) {
    ++g_counters.created;
    g_counters.lastWidth = pp->BackBufferWidth;
    g_counters.lastHeight = pp->BackBufferHeight;
    *outHr = 0;
    return &g_counters;
}
static void BackendDestroy(void* device) {
    if (device == &g_counters) ++g_counters.destroyed;
}
static std::int32_t BackendReset(void* device, const D3DPRESENT_PARAMETERS9* pp) {
    if (device != &g_counters) return -1;
    ++g_counters.resets;
    g_counters.lastWidth = pp->BackBufferWidth;
    g_counters.lastHeight = pp->BackBufferHeight;
    return 0;
}
static std::int32_t BackendBegin(void* device) { if (device != &g_counters) return -1; ++g_counters.begins; return 0; }
static std::int32_t BackendEnd(void* device) { if (device != &g_counters) return -1; ++g_counters.ends; return 0; }
static std::int32_t BackendClear(void* device, std::uint32_t, std::uint32_t color, float, std::uint32_t,
                                 const D3DRECT9*, std::uint32_t) {
    if (device != &g_counters) return -1;
    ++g_counters.clears;
    g_counters.lastClearColor = color;
    return 0;
}
static std::int32_t BackendPresent(void* device, const D3DRECT9*, const D3DRECT9*, std::uint32_t, const void*) {
    if (device != &g_counters) return -1;
    ++g_counters.presents;
    return 0;
}

static Win32D3D9Backend MakeBackend() {
    Win32D3D9Backend backend{};
    backend.name = "test-backend";
    backend.caps = g_caps;
    backend.capsBytes = sizeof g_caps;
    backend.displayWidth = 1280;
    backend.displayHeight = 720;
    backend.refreshRate = 60;
    backend.displayFormat = 22;
    backend.createDevice = &BackendCreate;
    backend.destroyDevice = &BackendDestroy;
    backend.reset = &BackendReset;
    backend.beginScene = &BackendBegin;
    backend.endScene = &BackendEnd;
    backend.clear = &BackendClear;
    backend.present = &BackendPresent;
    return backend;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    void* memory = std::calloc(1, kSize);
    if (!memory) { std::printf("FAIL: sem memoria para o teste\n"); return 1; }
    Win32_ConfigureGuestMemory(memory, kBase, kBase + kSize);
    Win32_GuestHeapConfigure(kBase + 0x00200000u, 0x00400000u);

    const std::uint32_t create9 = Win32_ResolveImport("d3d9.dll", "Direct3DCreate9");
    CHECK(create9 != 0 && Win32_IsThunkAddress(create9), "d3d9.dll!Direct3DCreate9 registrado como thunk");

    const CallOutcome created = InvokeThunk(create9, {32u});
    const std::uint32_t d3d9 = created.eax;
    CHECK(created.dispatched && d3d9 != 0, "Direct3DCreate9(32) devolve um objeto guest real");
    CHECK(Win32Com_IsObject(d3d9), "objeto devolvido e um objeto COM guest registrado");
    CHECK(created.esp == kBase + 0x2000u, "Direct3DCreate9 limpa 1 argumento + retorno");

    const CallOutcome badSdk = InvokeThunk(create9, {33u});
    CHECK(badSdk.eax == 0, "Direct3DCreate9 recusa versao de SDK invalida");

    // ---- Sem backend registrado: nada de dispositivo falso ----
    const std::uint32_t adapterCount = Call(d3d9, 4, {}).eax;
    CHECK(adapterCount == 1, "IDirect3D9::GetAdapterCount = 1");

    const std::uint32_t identifier = kBase + 0x10000u;
    std::memset(Win32_GuestToHost(identifier), 0, sizeof(D3DADAPTER_IDENTIFIER9));
    CHECK(Call(d3d9, 5, {0u, 0u, identifier}).eax == kD3D_OK, "GetAdapterIdentifier preenche o identificador");
    {
        const auto* id = static_cast<const D3DADAPTER_IDENTIFIER9*>(Win32_GuestToHost(identifier));
        CHECK(std::strstr(id->Driver, "pes17-host.dll") != nullptr, "identificador traz o driver do host");
        CHECK(std::strstr(id->Description, "no graphics backend") != nullptr,
              "identificador confessa que nao ha backend registrado");
    }
    CHECK(Call(d3d9, 5, {3u, 0u, identifier}).eax == kD3DERR_INVALIDCALL, "adaptador inexistente e rejeitado");

    const std::uint32_t displayMode = kBase + 0x11000u;
    CHECK(Call(d3d9, 8, {0u, displayMode}).eax == kD3D_OK, "GetAdapterDisplayMode responde");
    CHECK(ReadU32(displayMode) >= 640u && ReadU32(displayMode + 8) == 60u, "display mode tem largura e 60 Hz");
    CHECK(Call(d3d9, 6, {0u, 22u}).eax > 0u, "GetAdapterModeCount(22) enumera modos");
    CHECK(Call(d3d9, 6, {0u, 99u}).eax == 0u, "GetAdapterModeCount recusa formato desconhecido");
    CHECK(Call(d3d9, 7, {0u, 22u, 0u, displayMode}).eax == kD3D_OK, "EnumAdapterModes preenche o modo 0");
    CHECK(Call(d3d9, 7, {0u, 22u, 0xFFFFu, displayMode}).eax == kD3DERR_INVALIDCALL, "EnumAdapterModes recusa indice invalido");

    const std::uint32_t caps = kBase + 0x20000u;
    CHECK(Call(d3d9, 14, {0u, 1u, caps}).eax == kD3DERR_NOTAVAILABLE,
          "GetDeviceCaps sem backend = D3DERR_NOTAVAILABLE (nao inventa caps)");
    CHECK(Call(d3d9, 9, {0u, 1u, 22u, 22u, 1u}).eax == kD3DERR_NOTAVAILABLE,
          "CheckDeviceType sem backend = D3DERR_NOTAVAILABLE");

    D3DPRESENT_PARAMETERS9 pp{};
    pp.BackBufferWidth = 1280;
    pp.BackBufferHeight = 720;
    pp.BackBufferFormat = 22;
    pp.BackBufferCount = 1;
    pp.SwapEffect = 1;
    pp.Windowed = 1;
    pp.PresentationInterval = 0x80000000u;
    const std::uint32_t ppAddress = kBase + 0x12000u;
    WriteBytes(ppAddress, &pp, sizeof pp);
    const std::uint32_t outDevice = kBase + 0x13000u;
    CHECK(Call(d3d9, 16, {0u, 1u, 0u, 0x50u, ppAddress, outDevice}).eax == kD3DERR_NOTAVAILABLE,
          "CreateDevice sem backend = D3DERR_NOTAVAILABLE");
    CHECK(ReadU32(outDevice) == 0, "CreateDevice falho nao devolve objeto");

    // ---- Com backend registrado: cadeia real ----
    Win32D3D9Backend backend = MakeBackend();
    std::memset(g_caps, 0xAB, sizeof g_caps);
    Win32D3D9_RegisterBackend(&backend);
    CHECK(Win32D3D9_Backend() == &backend, "backend registrado no host");

    CHECK(Call(d3d9, 9, {0u, 1u, 22u, 22u, 1u}).eax == kD3D_OK, "CheckDeviceType HAL/22 janela = D3D_OK");
    CHECK(Call(d3d9, 9, {0u, 2u, 22u, 22u, 1u}).eax == kD3DERR_NOTAVAILABLE, "CheckDeviceType de dispositivo REF recusado");
    CHECK(Call(d3d9, 10, {0u, 1u, 22u, 0u, 3u, 21u}).eax == kD3D_OK, "CheckDeviceFormat textura A8R8G8B8 aceita");
    CHECK(Call(d3d9, 10, {0u, 1u, 22u, 0x2u, 3u, 21u}).eax == kD3DERR_NOTAVAILABLE,
          "CheckDeviceFormat depth-stencil com formato de cor recusado");
    CHECK(Call(d3d9, 10, {0u, 1u, 22u, 0x1u, 3u, 75u}).eax == kD3DERR_NOTAVAILABLE,
          "CheckDeviceFormat render target D24S8 recusado");
    CHECK(Call(d3d9, 14, {0u, 1u, caps}).eax == kD3D_OK, "GetDeviceCaps entrega o blob do backend");
    CHECK(std::memcmp(Win32_GuestToHost(caps), g_caps, sizeof g_caps) == 0, "caps copiadas exatamente do backend");

    const CallOutcome makeDevice = Call(d3d9, 16, {0u, 1u, 0u, 0x50u, ppAddress, outDevice});
    const std::uint32_t device = ReadU32(outDevice);
    CHECK(makeDevice.eax == kD3D_OK && device != 0, "CreateDevice cria IDirect3DDevice9 com backend");
    CHECK(g_counters.created == 1, "backend recebeu createDevice uma vez");
    CHECK(Win32Com_IsObject(device), "dispositivo e um objeto COM guest");

    D3DPRESENT_PARAMETERS9 badPp = pp;
    badPp.BackBufferFormat = 99;
    WriteBytes(ppAddress, &badPp, sizeof badPp);
    CHECK(Call(d3d9, 16, {0u, 1u, 0u, 0x50u, ppAddress, outDevice}).eax == kD3DERR_INVALIDCALL,
          "CreateDevice recusa formato de backbuffer invalido");
    CHECK(g_counters.created == 1, "formato invalido nao chega ao backend");
    WriteBytes(ppAddress, &pp, sizeof pp);

    CHECK(Call(device, 3, {}).eax == kD3D_OK, "TestCooperativeLevel = D3D_OK");
    CHECK(Call(device, 15, {}).eax == 1u, "GetNumberOfSwapChains = 1");

    const std::uint32_t capsOut = kBase + 0x20200u;
    CHECK(Call(device, 7, {capsOut}).eax == kD3D_OK, "Device::GetDeviceCaps responde");
    CHECK(std::memcmp(Win32_GuestToHost(capsOut), g_caps, sizeof g_caps) == 0, "caps do dispositivo = caps do backend");

    const std::uint32_t creation = kBase + 0x13100u;
    CHECK(Call(device, 9, {creation}).eax == kD3D_OK, "GetCreationParameters responde");
    CHECK(ReadU32(creation + 4) == 1u && ReadU32(creation + 12) == 0x50u, "creation params guardam device type e behavior");

    const std::uint32_t swapOut = kBase + 0x13200u;
    CHECK(Call(device, 14, {0u, swapOut}).eax == kD3D_OK && ReadU32(swapOut) != 0, "GetSwapChain(0) devolve swapchain");
    const std::uint32_t swapchain = ReadU32(swapOut);
    CHECK(Call(swapchain, 8, {swapOut}).eax == kD3D_OK, "SwapChain::GetDevice devolve o dispositivo");

    const std::uint32_t bufferOut = kBase + 0x13300u;
    CHECK(Call(device, 18, {0u, 0u, 1u, bufferOut}).eax == kD3D_OK && ReadU32(bufferOut) != 0,
          "GetBackBuffer devolve uma surface real");
    const std::uint32_t backbuffer = ReadU32(bufferOut);
    CHECK(Call(backbuffer, 3, {bufferOut}).eax == kD3D_OK, "Surface::GetDevice devolve o dispositivo");

    const std::uint32_t desc = kBase + 0x13400u;
    CHECK(Call(backbuffer, 5, {desc}).eax == kD3D_OK, "Surface::GetDesc responde");
    CHECK(ReadU32(desc + 24) == 1280u && ReadU32(desc + 28) == 720u, "surface tem o tamanho do backbuffer");

    const std::uint32_t locked = kBase + 0x13500u;
    CHECK(Call(backbuffer, 6, {locked, 0u}).eax == kD3D_OK, "Surface::LockRect trava o backbuffer");
    const std::int32_t pitch = static_cast<std::int32_t>(ReadU32(locked));
    const std::uint32_t bits = ReadU32(locked + 4);
    CHECK(pitch == 1280 * 4, "pitch do backbuffer = largura * 4");
    CHECK(Win32_InGuestRange(bits), "ponteiro de pixels aponta para memoria guest real");
    WriteU32(bits, 0x00FF00FFu);
    WriteU32(bits + 4, 0x0000FFFFu);
    CHECK(Call(backbuffer, 6, {locked, 0u}).eax == kD3DERR_INVALIDCALL, "LockRect duplo e recusado");
    CHECK(Call(backbuffer, 7, {}).eax == kD3D_OK, "Surface::UnlockRect destrava");
    CHECK(ReadU32(bits) == 0x00FF00FFu, "pixels escritos pelo guest permanecem no backbuffer");

    const std::uint32_t viewport = kBase + 0x13600u;
    for (std::uint32_t i = 0; i < 6; ++i) WriteU32(viewport + 4u * i, i < 4 ? 100u * (i + 1) : 0u);
    CHECK(Call(device, 47, {viewport}).eax == kD3D_OK, "SetViewport aceita viewport valido");
    CHECK(Call(device, 48, {viewport}).eax == kD3D_OK && ReadU32(viewport) == 100u, "GetViewport devolve o que foi setado");

    const std::uint32_t matrix = kBase + 0x13700u;
    float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    WriteBytes(matrix, identity, sizeof identity);
    CHECK(Call(device, 44, {2u, matrix}).eax == kD3D_OK, "SetTransform aceita matriz 4x4");
    const std::uint32_t matrixOut = kBase + 0x13800u;
    CHECK(Call(device, 45, {2u, matrixOut}).eax == kD3D_OK &&
          std::memcmp(Win32_GuestToHost(matrixOut), identity, sizeof identity) == 0,
          "GetTransform devolve a mesma matriz");
    CHECK(Call(device, 44, {256u, matrix}).eax == kD3D_OK, "SetTransform aceita D3DTS_WORLD (256)");
    CHECK(Call(device, 44, {259u, matrix}).eax == kD3D_OK, "SetTransform aceita D3DTS_WORLD3 (259)");
    CHECK(Call(device, 44, {260u, matrix}).eax == kD3DERR_INVALIDCALL,
          "SetTransform recusa estado fora de 0..259");

    CHECK(Call(device, 57, {7u, 1u}).eax == kD3D_OK, "SetRenderState guarda ZENABLE");
    const std::uint32_t stateOut = kBase + 0x13900u;
    CHECK(Call(device, 58, {7u, stateOut}).eax == kD3D_OK && ReadU32(stateOut) == 1u, "GetRenderState devolve o valor");

    // Cadeia de apresentacao
    CHECK(Call(device, 42, {}).eax == kD3DERR_INVALIDCALL, "EndScene sem BeginScene e recusado");
    CHECK(Call(device, 41, {}).eax == kD3D_OK, "BeginScene chega ao backend");
    CHECK(Call(device, 41, {}).eax == kD3DERR_INVALIDCALL, "BeginScene aninhado e recusado");
    const std::uint32_t rect = kBase + 0x13A00u;
    const std::int32_t rectData[4] = {0, 0, 1280, 720};
    WriteBytes(rect, rectData, sizeof rectData);
    CHECK(Call(device, 43, {1u, rect, 1u, 0x00112233u, 1u, 0u}).eax == kD3D_OK, "Clear chega ao backend");
    CHECK(g_counters.clears == 1 && g_counters.lastClearColor == 0x00112233u, "backend recebeu cor de clear");
    CHECK(Call(device, 42, {}).eax == kD3D_OK, "EndScene chega ao backend");

    const std::uint32_t framesBefore = Win32D3D9_FrameCount();
    CHECK(Call(device, 17, {0u, 0u, 0u, 0u}).eax == kD3D_OK, "Present chega ao backend");
    CHECK(g_counters.presents == 1, "backend apresentou um frame de verdade");
    CHECK(Win32D3D9_FrameCount() == framesBefore + 1u, "contador de frames avancou");
    CHECK(Call(swapchain, 3, {0u, 0u, 0u, 0u, 0u}).eax == kD3D_OK, "SwapChain::Present tambem apresenta");
    CHECK(g_counters.presents == 2, "segundo Present contabilizado no backend");

    // Reset redimensiona o backbuffer real
    pp.BackBufferWidth = 800;
    pp.BackBufferHeight = 600;
    WriteBytes(ppAddress, &pp, sizeof pp);
    CHECK(Call(device, 16, {ppAddress}).eax == kD3D_OK, "Reset chega ao backend");
    CHECK(g_counters.resets == 1 && g_counters.lastWidth == 800, "backend recebeu as novas dimensoes");
    CHECK(Call(backbuffer, 6, {locked, 0u}).eax == kD3D_OK && ReadU32(locked) == 800 * 4,
          "backbuffer foi redimensionado apos Reset");
    Call(backbuffer, 7, {});

    // Backend sem recursos: CreateTexture recusa honestamente (nunca objeto falso)
    CHECK(Call(device, 23, {64u, 64u, 1u, 0u, 22u, 0u, outDevice}).eax == 0x8876086Au,
          "CreateTexture sem suporte de recursos devolve D3DERR_NOTAVAILABLE");

    // Ciclo de vida. O teste devolve antes as referencias que obteve dos filhos
    // (GetSwapChain/GetBackBuffer), como faria o jogo.
    CHECK(Call(backbuffer, 2, {}).eax >= 1u, "Release da referencia extra do backbuffer");
    CHECK(Win32Com_Host(backbuffer) != nullptr, "backbuffer continua vivo: o dispositivo segura uma referencia");
    CHECK(Call(swapchain, 2, {}).eax >= 1u, "Release da referencia extra da swapchain");
    CHECK(Call(device, 2, {}).eax == 2u, "Device::Release: sobram 2 (base + duas refs de GetDevice)");
    CHECK(Call(device, 2, {}).eax == 1u, "Device::Release: sobra a referencia base");
    const std::uint32_t presentThunk = MethodThunk(device, 17);
    CHECK(Call(device, 2, {}).eax == 0u, "Release final destroi o dispositivo");
    CHECK(g_counters.destroyed == 1, "backend recebeu destroyDevice");
    CHECK(Win32Com_Host(backbuffer) == nullptr, "backbuffer liberado junto com o dispositivo");
    CHECK(InvokeThunk(presentThunk, {device, 0u, 0u, 0u, 0u}).eax == kD3DERR_INVALIDCALL,
          "Present em dispositivo liberado e recusado");

    CHECK(Call(d3d9, 2, {}).eax == 0u, "IDirect3D9 liberado no fim");
    CHECK(Win32Com_LiveObjects() == 0, "nenhum objeto COM vazado no fim do teste");

    Win32Com_ResetAll();
    std::free(memory);
    std::printf("\nRESULTADO: %d PASS, %d FAIL\n", passes, failures);
    return failures ? 1 : 0;
}
