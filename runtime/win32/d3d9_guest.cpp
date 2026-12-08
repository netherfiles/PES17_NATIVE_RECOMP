// ============================================================================
// d3d9_guest.cpp - Direct3D 9 sobre a ponte COM guest (etapas 1..5)
//
// Implementado de verdade:
//   * Direct3DCreate9/Ex devolve um IDirect3D9 real;
//   * consultas do adaptador (contagem, identificador, modos, display mode);
//   * CheckDeviceType/Format/MultiSampleType/DepthStencilMatch/FormatConversion
//     com uma tabela explicita de formatos que o host declara suportar;
//   * GetDeviceCaps vem do backend registrado (nunca inventado aqui);
//   * CreateDevice cria um IDirect3DDevice9 somente se houver backend;
//   * swapchain + backbuffer com LockRect real em memoria guest e Present que
//     chama o backend;
//   * estado de dispositivo (transform/viewport/render state/sampler/texturas).
//
// Nao implementado (thunk que devolve E_NOTIMPL e registra no log): criacao de
// recursos (texturas, buffers, shaders), desenho, state blocks, queries e
// GetNPatchMode (retorno FLOAT em st0 nao suportado pela ponte).
// ============================================================================

#include "d3d9_guest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "d3d9_guest_methods.inc"
#include "d3d9_shader.h"

extern "C" bool Win32_InGuestRange(std::uint32_t address);

// ---------------------------------------------------------------------------
// Constantes
// ---------------------------------------------------------------------------
namespace {

constexpr std::uint32_t D3D_OK_ = 0u;
constexpr std::uint32_t D3DERR_INVALIDCALL_ = 0x8876086Cu;
constexpr std::uint32_t D3DERR_NOTAVAILABLE_ = 0x8876086Au;
constexpr std::uint32_t D3DERR_NOTFOUND_ = 0x88760866u;
constexpr std::uint32_t E_NOINTERFACE_ = 0x80004002u;
constexpr std::uint32_t E_INVALIDARG_ = 0x80070057u;
constexpr std::uint32_t D3DDEVTYPE_HAL_ = 1u;
constexpr std::uint32_t D3DERR_WASSTILLDRAWING_ = 0x8876021Cu;
constexpr std::uint32_t D3DERR_OUTOFVIDEOMEMORY_LOCAL = 0x8876017Cu;

// D3DFORMAT
constexpr std::uint32_t D3DFMT_A8R8G8B8_ = 21;
constexpr std::uint32_t D3DFMT_X8R8G8B8_ = 22;
constexpr std::uint32_t D3DFMT_R5G6B5_ = 23;
constexpr std::uint32_t D3DFMT_A1R5G5B5_ = 25;
constexpr std::uint32_t D3DFMT_A4R4G4B4_ = 26;
constexpr std::uint32_t D3DFMT_A8_ = 28;
constexpr std::uint32_t D3DFMT_L8_ = 50;
constexpr std::uint32_t D3DFMT_A8L8_ = 51;
constexpr std::uint32_t D3DFMT_V8U8_ = 60;
constexpr std::uint32_t D3DFMT_D16_ = 80;
constexpr std::uint32_t D3DFMT_D24X8_ = 77;
constexpr std::uint32_t D3DFMT_D24S8_ = 75;
constexpr std::uint32_t D3DFMT_D32_ = 71;
constexpr std::uint32_t D3DFMT_DXT1_ = 0x31545844u;
constexpr std::uint32_t D3DFMT_DXT3_ = 0x33545844u;
constexpr std::uint32_t D3DFMT_DXT5_ = 0x35545844u;

constexpr std::uint32_t D3DUSAGE_RENDERTARGET_ = 0x1u;
constexpr std::uint32_t D3DUSAGE_DEPTHSTENCIL_ = 0x2u;
constexpr std::uint32_t D3DUSAGE_DYNAMIC_ = 0x200u;
constexpr std::uint32_t D3DUSAGE_AUTOGENMIPMAP_ = 0x400u;

constexpr std::uint32_t D3DSWAPEFFECT_DISCARD_ = 1u;
constexpr std::uint32_t D3DSWAPEFFECT_FLIP_ = 2u;
constexpr std::uint32_t D3DSWAPEFFECT_COPY_ = 3u;

constexpr std::uint32_t D3DCLEAR_TARGET_ = 0x1u;
constexpr std::uint32_t D3DCLEAR_ZBUFFER_ = 0x2u;
constexpr std::uint32_t D3DCLEAR_STENCIL_ = 0x4u;

constexpr std::uint32_t D3DMULTISAMPLE_NONE_ = 0u;

constexpr std::uint32_t D3DSTT_UNKNOWN_ = 0u;

// ---------------------------------------------------------------------------
// Acesso a memoria guest
// ---------------------------------------------------------------------------
bool GuestWritable(std::uint32_t address, std::uint32_t size) {
    if (!address || !size) return false;
    if (!Win32_InGuestRange(address)) return false;
    return Win32_InGuestRange(address + size - 1u);
}

bool GuestReadable(std::uint32_t address, std::uint32_t size) { return GuestWritable(address, size); }

bool WriteGuest(std::uint32_t address, const void* src, std::uint32_t size) {
    if (!GuestWritable(address, size)) return false;
    std::memcpy(Win32_GuestToHost(address), src, size);
    return true;
}

bool ReadGuest(std::uint32_t address, void* dst, std::uint32_t size) {
    if (!GuestReadable(address, size)) return false;
    std::memcpy(dst, Win32_GuestToHost(address), size);
    return true;
}

bool WriteGuest32(std::uint32_t address, std::uint32_t value) {
    return WriteGuest(address, &value, 4);
}

bool GuidEqual(std::uint32_t guestGuid, const std::uint8_t guid[16]) {
    std::uint8_t buf[16];
    if (!ReadGuest(guestGuid, buf, 16)) return false;
    return std::memcmp(buf, guid, 16) == 0;
}

// ---------------------------------------------------------------------------
// Backend
// ---------------------------------------------------------------------------
std::mutex g_backendMutex;
const Win32D3D9Backend* g_backend = nullptr;
std::uint32_t g_frames = 0;

const Win32D3D9Backend* Backend() {
    std::lock_guard<std::mutex> lock(g_backendMutex);
    return g_backend;
}

// Formatos que o host declara conhecer, com a finalidade permitida.
struct FormatInfo { std::uint32_t format; bool texture; bool renderTarget; bool depthStencil; };

const FormatInfo kFormats[] = {
    {D3DFMT_A8R8G8B8_, true, true, false},
    {D3DFMT_X8R8G8B8_, true, true, false},
    {D3DFMT_R5G6B5_, true, true, false},
    {D3DFMT_A1R5G5B5_, true, true, false},
    {D3DFMT_A4R4G4B4_, true, true, false},
    {D3DFMT_A8_, true, false, false},
    {D3DFMT_L8_, true, false, false},
    {D3DFMT_A8L8_, true, false, false},
    {D3DFMT_V8U8_, true, false, false},
    {D3DFMT_DXT1_, true, false, false},
    {D3DFMT_DXT3_, true, false, false},
    {D3DFMT_DXT5_, true, false, false},
    {D3DFMT_D16_, true, false, true},
    {D3DFMT_D24X8_, true, false, true},
    {D3DFMT_D24S8_, true, false, true},
    {D3DFMT_D32_, true, false, true},
};

const FormatInfo* FindFormat(std::uint32_t format) {
    for (const FormatInfo& info : kFormats) if (info.format == format) return &info;
    return nullptr;
}

bool FormatIsBackBuffer(std::uint32_t format) {
    return format == D3DFMT_A8R8G8B8_ || format == D3DFMT_X8R8G8B8_ || format == D3DFMT_R5G6B5_;
}

// Modos oferecidos: os do host mais os classicos 4:3/16:9.
struct Mode { std::uint32_t width, height, refresh; };
Mode DisplayModeOf(const Win32D3D9Backend* backend) {
    if (backend && backend->displayWidth && backend->displayHeight)
        return Mode{backend->displayWidth, backend->displayHeight, backend->refreshRate ? backend->refreshRate : 60u};
    return Mode{1920, 1080, 60};
}

Mode AdapterMode(std::uint32_t backend_index) {
    const Win32D3D9Backend* backend = Backend();
    const Mode display = DisplayModeOf(backend);
    const Mode modes[] = {
        {640, 480, 60}, {800, 600, 60}, {1024, 768, 60}, {1152, 864, 60},
        {1280, 720, 60}, {1280, 800, 60}, {1280, 1024, 60}, {1366, 768, 60},
        {1440, 900, 60}, {1600, 900, 60}, {1920, 1080, 60},
        {display.width, display.height, display.refresh},
    };
    const std::uint32_t count = static_cast<std::uint32_t>(sizeof modes / sizeof modes[0]);
    return backend_index < count ? modes[backend_index] : modes[count - 1];
}

std::uint32_t AdapterModeCount() {
    const Win32D3D9Backend* backend = Backend();
    const Mode display = DisplayModeOf(backend);
    std::uint32_t count = 11;
    if (display.width != 1920 || display.height != 1080) ++count;
    return count;
}

// ---------------------------------------------------------------------------
// Estruturas host
// ---------------------------------------------------------------------------
struct D3D9Object : Win32ComObject {};
struct D3D9Device;
struct D3D9SwapChain;
struct D3D9Surface;

struct D3D9Device : Win32ComObject {
    std::uint32_t parent = 0;
    std::uint32_t hwnd = 0;
    std::uint32_t behavior = 0;
    D3DPRESENT_PARAMETERS9 pp{};
    const Win32D3D9Backend* backend = nullptr;
    void* ctx = nullptr;
    std::uint32_t swapchain = 0;
    std::uint32_t backbuffer = 0;
    bool inScene = false;
    std::uint32_t renderStates[256] = {};
    std::uint32_t samplerStates[20][32] = {};
    std::uint32_t textureStageStates[8][32] = {};
    std::uint32_t textures[20] = {};
    float transforms[260][16] = {};   // D3DTS_WORLD..WORLD3 = 256..259
    D3DVIEWPORT9 viewport{0, 0, 0, 0, 0.0f, 1.0f};
    D3DRECT9 scissor{0, 0, 0, 0};
    std::uint32_t streams[16][4] = {};   // {buffer, offset, stride, inUse}
    std::uint32_t indices[2] = {};       // {buffer, inUse}
    std::uint32_t vertexShader = 0;
    std::uint32_t pixelShader = 0;
    std::uint32_t vertexDeclaration = 0;
    std::uint32_t renderTarget = 0;
    std::uint32_t depthStencil = 0;
    std::uint32_t fvf = 0;
    std::int32_t softwareVertexProcessing = 0;
    std::uint32_t npatchMode = 0;
    // Constantes de shader reais (512 registradores = 128 vec4 cada estagio).
    float vertexConstants[256][4] = {};
    float pixelConstants[256][4] = {};
    std::uint32_t vertexConstantUsed = 0;
    std::uint32_t pixelConstantUsed = 0;
    // Cache de programas VS/PS por (vertex shader, pixel shader, declaracao).
    struct ShaderProgramEntry {
        std::uint32_t vs = 0;
        std::uint32_t ps = 0;
        std::uint32_t decl = 0;
        void* program = nullptr;
    };
    ShaderProgramEntry shaderPrograms[16] = {};
    std::uint32_t shaderProgramCount = 0;

    D3D9Device() {
        for (std::uint32_t state = 0; state < 256; ++state) renderStates[state] = 0;
        renderStates[7] = 1;     // D3DRS_ZENABLE
        renderStates[14] = 1;    // D3DRS_ZWRITEENABLE
        renderStates[19] = 5;    // D3DRS_SRCBLEND = D3DBLEND_SRCALPHA
        renderStates[20] = 6;    // D3DRS_DSTBLEND = D3DBLEND_INVSRCALPHA
        renderStates[22] = 3;    // D3DRS_CULLMODE = D3DCULL_CCW
        renderStates[137] = 1;   // D3DRS_LIGHTING
        for (std::uint32_t state = 0; state < 260; ++state)
            transforms[state][0] = transforms[state][5] = transforms[state][10] = transforms[state][15] = 1.0f;
        for (std::uint32_t i = 0; i < 20; ++i) samplerStates[i][0] = 3;   // D3DSAMP_ADDRESSU = WRAP
    }
};

struct D3D9SwapChain : Win32ComObject {
    std::uint32_t device = 0;              // guest device
    D3DPRESENT_PARAMETERS9 pp{};
};

struct D3D9Surface : Win32ComObject {
    std::uint32_t device = 0;
    std::uint32_t width = 0, height = 0, format = 0;
    std::uint32_t pitch = 0;
    std::uint32_t buffer = 0;   // guest VA dos pixels (heap guest)
    std::uint32_t bytes = 0;
    bool ownsBuffer = true;     // false: nivel de textura (a textura libera)
    bool locked = false;
    D3DLOCKED_RECT9 lock{};
};

// ---------------------------------------------------------------------------
// Metodos: IDirect3D9
// ---------------------------------------------------------------------------
std::uint32_t d3d9_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IDirect3D9) || GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t d3d9_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t d3d9_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t d3d9_RegisterSoftwareDevice(std::uint32_t, std::uint32_t) {
    return D3DERR_NOTAVAILABLE_;
}

std::uint32_t d3d9_GetAdapterCount(std::uint32_t) { return 1; }

std::uint32_t d3d9_GetAdapterIdentifier(std::uint32_t self, std::uint32_t adapter, std::uint32_t flags,
                                        std::uint32_t out) {
    (void)self;
    if (adapter != 0 || !GuestWritable(out, sizeof(D3DADAPTER_IDENTIFIER9))) return D3DERR_INVALIDCALL_;
    D3DADAPTER_IDENTIFIER9 id{};
    const Win32D3D9Backend* backend = Backend();
    std::snprintf(id.Driver, sizeof id.Driver, "pes17-host.dll");
    std::snprintf(id.Description, sizeof id.Description, "%s",
                  (backend && flags == 0) ? backend->name : "no graphics backend");
    std::snprintf(id.DeviceName, sizeof id.DeviceName, "\\\\.\\DISPLAY1");
    id.DriverVersion = 0;
    id.WHQLLevel = 0;
    return WriteGuest(out, &id, sizeof id) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t d3d9_GetAdapterModeCount(std::uint32_t self, std::uint32_t adapter, std::uint32_t format) {
    (void)self;
    if (adapter != 0) return 0;
    if (!FormatIsBackBuffer(format)) return 0;
    return AdapterModeCount();
}

std::uint32_t d3d9_EnumAdapterModes(std::uint32_t self, std::uint32_t adapter, std::uint32_t format,
                                    std::uint32_t index, std::uint32_t out) {
    (void)self;
    if (adapter != 0 || !FormatIsBackBuffer(format)) return D3DERR_INVALIDCALL_;
    if (index >= AdapterModeCount()) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, sizeof(D3DDISPLAYMODE9))) return D3DERR_INVALIDCALL_;
    const Mode mode = AdapterMode(index);
    D3DDISPLAYMODE9 dm{mode.width, mode.height, mode.refresh, format};
    return WriteGuest(out, &dm, sizeof dm) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t d3d9_GetAdapterDisplayMode(std::uint32_t self, std::uint32_t adapter, std::uint32_t out) {
    (void)self;
    if (adapter != 0) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, sizeof(D3DDISPLAYMODE9))) return D3DERR_INVALIDCALL_;
    const Win32D3D9Backend* backend = Backend();
    const Mode mode = DisplayModeOf(backend);
    D3DDISPLAYMODE9 dm{mode.width, mode.height, mode.refresh,
                       backend && backend->displayFormat ? backend->displayFormat : D3DFMT_X8R8G8B8_};
    return WriteGuest(out, &dm, sizeof dm) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t d3d9_CheckDeviceType(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                   std::uint32_t displayFormat, std::uint32_t backBufferFormat,
                                   std::uint32_t windowed) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_NOTAVAILABLE_;
    if (!FormatIsBackBuffer(displayFormat) || !FormatIsBackBuffer(backBufferFormat)) return D3DERR_NOTAVAILABLE_;
    if (windowed > 1) return D3DERR_INVALIDCALL_;
    if (!Backend()) return D3DERR_NOTAVAILABLE_;
    return D3D_OK_;
}

std::uint32_t d3d9_CheckDeviceFormat(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                     std::uint32_t adapterFormat, std::uint32_t usage, std::uint32_t rtype,
                                     std::uint32_t checkFormat) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_NOTAVAILABLE_;
    if (!FormatIsBackBuffer(adapterFormat)) return D3DERR_NOTAVAILABLE_;
    if (rtype < 2 || rtype > 7) return D3DERR_INVALIDCALL_;
    if (usage & ~(D3DUSAGE_RENDERTARGET_ | D3DUSAGE_DEPTHSTENCIL_ | D3DUSAGE_DYNAMIC_ | D3DUSAGE_AUTOGENMIPMAP_))
        return D3DERR_INVALIDCALL_;
    const FormatInfo* info = FindFormat(checkFormat);
    if (!info) return D3DERR_NOTAVAILABLE_;
    if ((usage & D3DUSAGE_RENDERTARGET_) && !info->renderTarget) return D3DERR_NOTAVAILABLE_;
    if ((usage & D3DUSAGE_DEPTHSTENCIL_) && !info->depthStencil) return D3DERR_NOTAVAILABLE_;
    if ((usage & (D3DUSAGE_RENDERTARGET_ | D3DUSAGE_DEPTHSTENCIL_)) == 0 && !info->texture)
        return D3DERR_NOTAVAILABLE_;
    if ((usage & (D3DUSAGE_RENDERTARGET_ | D3DUSAGE_DEPTHSTENCIL_)) && !Backend()) return D3DERR_NOTAVAILABLE_;
    return D3D_OK_;
}

std::uint32_t d3d9_CheckDeviceMultiSampleType(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                             std::uint32_t surfaceFormat, std::uint32_t windowed,
                                             std::uint32_t multiSampleType, std::uint32_t qualityLevels) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_NOTAVAILABLE_;
    if (!FindFormat(surfaceFormat)) return D3DERR_NOTAVAILABLE_;
    if (windowed > 1 || qualityLevels == 0) return D3DERR_INVALIDCALL_;
    // Sem backend de GPU, apenas "sem multisample" e verdade.
    if (multiSampleType != D3DMULTISAMPLE_NONE_) return D3DERR_NOTAVAILABLE_;
    if (!GuestWritable(qualityLevels, 4)) return D3DERR_INVALIDCALL_;
    return WriteGuest32(qualityLevels, 1) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t d3d9_CheckDepthStencilMatch(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                          std::uint32_t adapterFormat, std::uint32_t renderTargetFormat,
                                          std::uint32_t depthStencilFormat) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_NOTAVAILABLE_;
    if (!FormatIsBackBuffer(adapterFormat) || !FormatIsBackBuffer(renderTargetFormat)) return D3DERR_NOTAVAILABLE_;
    const FormatInfo* depth = FindFormat(depthStencilFormat);
    if (!depth || !depth->depthStencil) return D3DERR_NOTAVAILABLE_;
    return D3D_OK_;
}

std::uint32_t d3d9_CheckDeviceFormatConversion(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                               std::uint32_t sourceFormat, std::uint32_t targetFormat) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_NOTAVAILABLE_;
    if (!FormatIsBackBuffer(sourceFormat) || !FormatIsBackBuffer(targetFormat)) return D3DERR_NOTAVAILABLE_;
    return D3D_OK_;
}

std::uint32_t d3d9_GetDeviceCaps(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                 std::uint32_t out) {
    (void)self;
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) return D3DERR_INVALIDCALL_;
    const Win32D3D9Backend* backend = Backend();
    if (!backend || !backend->caps || backend->capsBytes < 304) return D3DERR_NOTAVAILABLE_;
    if (!GuestWritable(out, backend->capsBytes)) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, backend->caps, backend->capsBytes) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t d3d9_GetAdapterMonitor(std::uint32_t self, std::uint32_t adapter) {
    (void)self;
    if (adapter != 0) return 0;
    return 1;   // monitor virtual unico do host
}

// ---------------------------------------------------------------------------
// Metodos: IDirect3DDevice9
// ---------------------------------------------------------------------------
D3D9Device* DeviceOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9Device*>(object) : nullptr;
}

D3D9SwapChain* SwapChainOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9SwapChain*>(object) : nullptr;
}

D3D9Surface* SurfaceOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9Surface*>(object) : nullptr;
}

std::uint32_t device_PresentFromDevice(D3D9Device* dev, const D3DRECT9* src, const D3DRECT9* dst,
                                       std::uint32_t hwnd, const void* dirty) {
    if (!dev || !dev->backend || !dev->ctx) return D3DERR_INVALIDCALL_;
    if (!dev->backend->present) return D3DERR_NOTAVAILABLE_;
    const std::int32_t hr = dev->backend->present(dev->ctx, src, dst, hwnd, dirty);
    if (hr == static_cast<std::int32_t>(D3D_OK_)) {
        std::lock_guard<std::mutex> lock(g_backendMutex);
        ++g_frames;
    }
    return static_cast<std::uint32_t>(hr);
}

std::uint32_t device_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IDirect3DDevice9) || GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t device_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t device_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t device_TestCooperativeLevel(std::uint32_t self) {
    return DeviceOf(self) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetAvailableTextureMem(std::uint32_t self) {
    (void)self;
    return 64u * 1024u * 1024u;   // orcamento declarado; nao e medicao de VRAM
}

std::uint32_t device_EvictManagedResources(std::uint32_t self) {
    return DeviceOf(self) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetDirect3D(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    Win32ComObject* parent = Win32Com_Host(dev->parent);
    if (!parent) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(parent);
    return WriteGuest32(out, dev->parent) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetDeviceCaps(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || !dev->backend || !dev->backend->caps) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, dev->backend->capsBytes)) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, dev->backend->caps, dev->backend->capsBytes) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetDisplayMode(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, sizeof(D3DDISPLAYMODE9))) return D3DERR_INVALIDCALL_;
    const Mode mode = DisplayModeOf(dev->backend);
    D3DDISPLAYMODE9 dm{mode.width, mode.height, mode.refresh, dev->pp.BackBufferFormat};
    return WriteGuest(out, &dm, sizeof dm) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetCreationParameters(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, sizeof(D3DDEVICE_CREATION_PARAMETERS9))) return D3DERR_INVALIDCALL_;
    D3DDEVICE_CREATION_PARAMETERS9 params{0, D3DDEVTYPE_HAL_, dev->hwnd, dev->behavior};
    return WriteGuest(out, &params, sizeof params) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_ShowCursor(std::uint32_t self, std::uint32_t show) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return 0;
    (void)show;
    return 0;   // BOOL: sem cursor do sistema no swapchain
}

std::uint32_t device_GetSwapChain(std::uint32_t self, std::uint32_t index, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (index != 0) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* chain = Win32Com_Host(dev->swapchain);
    if (!chain) return D3DERR_NOTFOUND_;
    Win32Com_AddRef(chain);
    return WriteGuest32(out, dev->swapchain) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetNumberOfSwapChains(std::uint32_t self) {
    return DeviceOf(self) ? 1u : 0u;
}

std::uint32_t device_Reset(std::uint32_t self, std::uint32_t ppAddress) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    D3DPRESENT_PARAMETERS9 pp{};
    if (!ReadGuest(ppAddress, &pp, sizeof pp)) return D3DERR_INVALIDCALL_;
    if (!dev->backend || !dev->backend->reset) return D3DERR_NOTAVAILABLE_;
    const std::int32_t hr = dev->backend->reset(dev->ctx, &pp);
    if (hr != static_cast<std::int32_t>(D3D_OK_)) return static_cast<std::uint32_t>(hr);
    dev->pp = pp;
    dev->inScene = false;
    // redimensiona o backbuffer real
    if (Win32ComObject* surface = Win32Com_Host(dev->backbuffer)) {
        auto* bb = static_cast<D3D9Surface*>(surface);
        const std::uint32_t bytes = pp.BackBufferWidth * pp.BackBufferHeight * 4u;
        if (bytes != bb->bytes) {
            Win32_GuestFree(bb->buffer, bb->bytes);
            bb->buffer = Win32_GuestAlloc(bytes);
            bb->bytes = bb->buffer ? bytes : 0;
        }
        bb->width = pp.BackBufferWidth;
        bb->height = pp.BackBufferHeight;
        bb->pitch = static_cast<std::uint32_t>(pp.BackBufferWidth * 4u);
        bb->format = pp.BackBufferFormat;
    }
    return D3D_OK_;
}

std::uint32_t device_Present(std::uint32_t self, std::uint32_t src, std::uint32_t dst, std::uint32_t hwnd,
                             std::uint32_t dirty) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    D3DRECT9 srcRect{}, dstRect{};
    const D3DRECT9* srcPtr = nullptr;
    const D3DRECT9* dstPtr = nullptr;
    if (src) { if (!ReadGuest(src, &srcRect, sizeof srcRect)) return D3DERR_INVALIDCALL_; srcPtr = &srcRect; }
    if (dst) { if (!ReadGuest(dst, &dstRect, sizeof dstRect)) return D3DERR_INVALIDCALL_; dstPtr = &dstRect; }
    void* dirtyPtr = nullptr;
    if (dirty) dirtyPtr = Win32_GuestToHost(dirty);
    return device_PresentFromDevice(dev, srcPtr, dstPtr, hwnd, dirtyPtr);
}

std::uint32_t device_GetBackBuffer(std::uint32_t self, std::uint32_t swapchain, std::uint32_t index,
                                   std::uint32_t type, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (swapchain != 0 || index != 0) return D3DERR_INVALIDCALL_;
    (void)type;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* surface = Win32Com_Host(dev->backbuffer);
    if (!surface) return D3DERR_NOTFOUND_;
    Win32Com_AddRef(surface);
    return WriteGuest32(out, dev->backbuffer) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetRasterStatus(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, sizeof(D3DRASTER_STATUS9))) return D3DERR_INVALIDCALL_;
    D3DRASTER_STATUS9 status{0, 0};
    return WriteGuest(out, &status, sizeof status) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_BeginScene(std::uint32_t self) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (dev->inScene) return D3DERR_INVALIDCALL_;
    if (dev->backend && dev->backend->beginScene) {
        const std::int32_t hr = dev->backend->beginScene(dev->ctx);
        if (hr != static_cast<std::int32_t>(D3D_OK_)) return static_cast<std::uint32_t>(hr);
    }
    dev->inScene = true;
    return D3D_OK_;
}

std::uint32_t device_EndScene(std::uint32_t self) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!dev->inScene) return D3DERR_INVALIDCALL_;
    if (dev->backend && dev->backend->endScene) {
        const std::int32_t hr = dev->backend->endScene(dev->ctx);
        if (hr != static_cast<std::int32_t>(D3D_OK_)) return static_cast<std::uint32_t>(hr);
    }
    dev->inScene = false;
    return D3D_OK_;
}

std::uint32_t device_Clear(std::uint32_t self, std::uint32_t count, std::uint32_t rects, std::uint32_t flags,
                           std::uint32_t color, float z, std::uint32_t stencil) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (count && !GuestReadable(rects, count * static_cast<std::uint32_t>(sizeof(D3DRECT9)))) return D3DERR_INVALIDCALL_;
    if (!dev->backend || !dev->backend->clear) return D3DERR_NOTAVAILABLE_;
    const D3DRECT9* rectPtr = count ? static_cast<const D3DRECT9*>(Win32_GuestToHost(rects)) : nullptr;
    const std::int32_t hr = dev->backend->clear(dev->ctx, flags, color, z, stencil, rectPtr, count);
    return static_cast<std::uint32_t>(hr);
}

std::uint32_t device_SetTransform(std::uint32_t self, std::uint32_t state, std::uint32_t matrix) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || state >= 260) return D3DERR_INVALIDCALL_;
    if (!ReadGuest(matrix, dev->transforms[state], 64)) return D3DERR_INVALIDCALL_;
    return D3D_OK_;
}

std::uint32_t device_GetTransform(std::uint32_t self, std::uint32_t state, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || state >= 260) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, dev->transforms[state], 64) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_MultiplyTransform(std::uint32_t self, std::uint32_t state, std::uint32_t matrix) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || state >= 260) return D3DERR_INVALIDCALL_;
    float m[16];
    if (!ReadGuest(matrix, m, 64)) return D3DERR_INVALIDCALL_;
    float result[16];
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += dev->transforms[state][row * 4 + k] * m[k * 4 + col];
            result[row * 4 + col] = sum;
        }
    std::memcpy(dev->transforms[state], result, sizeof result);
    return D3D_OK_;
}

std::uint32_t device_SetViewport(std::uint32_t self, std::uint32_t address) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    D3DVIEWPORT9 vp{};
    if (!ReadGuest(address, &vp, sizeof vp)) return D3DERR_INVALIDCALL_;
    dev->viewport = vp;
    return D3D_OK_;
}

std::uint32_t device_GetViewport(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, &dev->viewport, sizeof dev->viewport) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetRenderState(std::uint32_t self, std::uint32_t state, std::uint32_t value) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || state >= 256) return D3DERR_INVALIDCALL_;
    dev->renderStates[state] = value;
    return D3D_OK_;
}

std::uint32_t device_GetRenderState(std::uint32_t self, std::uint32_t state, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || state >= 256) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->renderStates[state]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetTexture(std::uint32_t self, std::uint32_t stage, std::uint32_t texture) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 20) return D3DERR_INVALIDCALL_;
    if (texture && !Win32Com_IsObject(texture)) return D3DERR_INVALIDCALL_;
    dev->textures[stage] = texture;
    return D3D_OK_;
}

std::uint32_t device_GetTexture(std::uint32_t self, std::uint32_t stage, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 20) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->textures[stage]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetSamplerState(std::uint32_t self, std::uint32_t stage, std::uint32_t type,
                                     std::uint32_t value) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 20 || type >= 32) return D3DERR_INVALIDCALL_;
    dev->samplerStates[stage][type] = value;
    return D3D_OK_;
}

std::uint32_t device_GetSamplerState(std::uint32_t self, std::uint32_t stage, std::uint32_t type,
                                     std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 20 || type >= 32) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->samplerStates[stage][type]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetTextureStageState(std::uint32_t self, std::uint32_t stage, std::uint32_t type,
                                          std::uint32_t value) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 8 || type >= 32 || type == D3DSTT_UNKNOWN_) return D3DERR_INVALIDCALL_;
    dev->textureStageStates[stage][type] = value;
    return D3D_OK_;
}

std::uint32_t device_GetTextureStageState(std::uint32_t self, std::uint32_t stage, std::uint32_t type,
                                          std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stage >= 8 || type >= 32) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->textureStageStates[stage][type]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetScissorRect(std::uint32_t self, std::uint32_t address) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    D3DRECT9 rect{};
    if (!ReadGuest(address, &rect, sizeof rect)) return D3DERR_INVALIDCALL_;
    if (rect.x2 < rect.x1 || rect.y2 < rect.y1) return D3DERR_INVALIDCALL_;
    dev->scissor = rect;
    return D3D_OK_;
}

std::uint32_t device_GetScissorRect(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, &dev->scissor, sizeof dev->scissor) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetFVF(std::uint32_t self, std::uint32_t fvf) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    dev->fvf = fvf;
    return D3D_OK_;
}

std::uint32_t device_GetFVF(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->fvf) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetStreamSource(std::uint32_t self, std::uint32_t stream, std::uint32_t buffer,
                                     std::uint32_t offset, std::uint32_t stride) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stream >= 16) return D3DERR_INVALIDCALL_;
    if (buffer && !Win32Com_IsObject(buffer)) return D3DERR_INVALIDCALL_;
    dev->streams[stream][0] = buffer;
    dev->streams[stream][1] = offset;
    dev->streams[stream][2] = stride;
    dev->streams[stream][3] = buffer ? 1u : 0u;
    return D3D_OK_;
}

std::uint32_t device_GetStreamSource(std::uint32_t self, std::uint32_t stream, std::uint32_t outBuffer,
                                     std::uint32_t outOffset, std::uint32_t outStride) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || stream >= 16) return D3DERR_INVALIDCALL_;
    if (!WriteGuest32(outBuffer, dev->streams[stream][0])) return D3DERR_INVALIDCALL_;
    if (outOffset && !WriteGuest32(outOffset, dev->streams[stream][1])) return D3DERR_INVALIDCALL_;
    if (outStride && !WriteGuest32(outStride, dev->streams[stream][2])) return D3DERR_INVALIDCALL_;
    return D3D_OK_;
}

std::uint32_t device_SetIndices(std::uint32_t self, std::uint32_t buffer) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (buffer && !Win32Com_IsObject(buffer)) return D3DERR_INVALIDCALL_;
    dev->indices[0] = buffer;
    dev->indices[1] = buffer ? 1u : 0u;
    return D3D_OK_;
}

std::uint32_t device_GetIndices(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->indices[0]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetVertexShader(std::uint32_t self, std::uint32_t shader) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (shader && !Win32Com_IsObject(shader)) return D3DERR_INVALIDCALL_;
    dev->vertexShader = shader;
    return D3D_OK_;
}

std::uint32_t device_GetVertexShader(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->vertexShader) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetPixelShader(std::uint32_t self, std::uint32_t shader) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (shader && !Win32Com_IsObject(shader)) return D3DERR_INVALIDCALL_;
    dev->pixelShader = shader;
    return D3D_OK_;
}

std::uint32_t device_GetPixelShader(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->pixelShader) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetVertexDeclaration(std::uint32_t self, std::uint32_t decl) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (decl && !Win32Com_IsObject(decl)) return D3DERR_INVALIDCALL_;
    dev->vertexDeclaration = decl;
    return D3D_OK_;
}

std::uint32_t device_GetVertexDeclaration(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    return WriteGuest32(out, dev->vertexDeclaration) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetRenderTarget(std::uint32_t self, std::uint32_t index, std::uint32_t surface) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev || index >= 4) return D3DERR_INVALIDCALL_;
    if (surface && !Win32Com_IsObject(surface)) return D3DERR_INVALIDCALL_;
    if (index == 0) dev->renderTarget = surface;
    return D3D_OK_;
}

std::uint32_t device_GetRenderTarget(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!dev->renderTarget) { if (GuestWritable(out, 4)) WriteGuest32(out, 0); return D3DERR_NOTFOUND_; }
    return WriteGuest32(out, dev->renderTarget) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetDepthStencilSurface(std::uint32_t self, std::uint32_t surface) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (surface && !Win32Com_IsObject(surface)) return D3DERR_INVALIDCALL_;
    dev->depthStencil = surface;
    return D3D_OK_;
}

std::uint32_t device_GetDepthStencilSurface(std::uint32_t self, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!dev->depthStencil) { if (GuestWritable(out, 4)) WriteGuest32(out, 0); return D3DERR_NOTFOUND_; }
    return WriteGuest32(out, dev->depthStencil) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetSoftwareVertexProcessing(std::uint32_t self, std::uint32_t software) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    dev->softwareVertexProcessing = software ? 1 : 0;
    return D3D_OK_;
}

std::uint32_t device_GetSoftwareVertexProcessing(std::uint32_t self) {
    D3D9Device* dev = DeviceOf(self);
    return dev ? static_cast<std::uint32_t>(dev->softwareVertexProcessing) : 0u;
}

std::uint32_t device_SetNPatchMode(std::uint32_t self, std::uint32_t segments) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (segments > 8 && segments != 0) return D3DERR_INVALIDCALL_;
    dev->npatchMode = segments;
    return D3D_OK_;
}

std::uint32_t device_CreateAdditionalSwapChain(std::uint32_t self, std::uint32_t, std::uint32_t) {
    D3D9Device* dev = DeviceOf(self);
    return dev ? D3DERR_NOTAVAILABLE_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetDialogBoxMode(std::uint32_t self, std::uint32_t enable) {
    D3D9Device* dev = DeviceOf(self);
    (void)enable;
    return dev ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_SetGammaRamp(std::uint32_t self, std::uint32_t, std::uint32_t, std::uint32_t) {
    D3D9Device* dev = DeviceOf(self);
    return dev ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetGammaRamp(std::uint32_t self, std::uint32_t, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    std::uint16_t identity[3][256];
    for (std::uint32_t channel = 0; channel < 3; ++channel)
        for (std::uint32_t i = 0; i < 256; ++i) identity[channel][i] = static_cast<std::uint16_t>(i * 257u);
    if (!GuestWritable(out, sizeof identity)) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, identity, sizeof identity) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetRenderTargetData(std::uint32_t self, std::uint32_t, std::uint32_t) {
    D3D9Device* dev = DeviceOf(self);
    return dev ? D3DERR_NOTAVAILABLE_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_GetFrontBufferData(std::uint32_t self, std::uint32_t, std::uint32_t) {
    D3D9Device* dev = DeviceOf(self);
    return dev ? D3DERR_NOTAVAILABLE_ : D3DERR_INVALIDCALL_;
}

std::uint32_t device_DeletePatch(std::uint32_t self, std::uint32_t) {
    D3D9Device* dev = DeviceOf(self);
    (void)dev;
    return D3DERR_INVALIDCALL_;
}

// (metodos de swapchain/surface/classes seguem no fim do arquivo)

// ---------------------------------------------------------------------------
// Metodos: IDirect3DSwapChain9 (10)
// ---------------------------------------------------------------------------
std::uint32_t sc_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IDirect3DSwapChain9) || GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t sc_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t sc_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t sc_Present(std::uint32_t self, std::uint32_t src, std::uint32_t dst, std::uint32_t hwnd,
                         std::uint32_t flags, std::uint32_t dirty) {
    (void)flags;
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    D3D9Device* dev = DeviceOf(chain->device);
    if (!dev) return D3DERR_INVALIDCALL_;
    D3DRECT9 srcRect{}, dstRect{};
    const D3DRECT9* srcPtr = nullptr;
    const D3DRECT9* dstPtr = nullptr;
    if (src) { if (!ReadGuest(src, &srcRect, sizeof srcRect)) return D3DERR_INVALIDCALL_; srcPtr = &srcRect; }
    if (dst) { if (!ReadGuest(dst, &dstRect, sizeof dstRect)) return D3DERR_INVALIDCALL_; dstPtr = &dstRect; }
    void* dirtyPtr = dirty ? Win32_GuestToHost(dirty) : nullptr;
    return device_PresentFromDevice(dev, srcPtr, dstPtr, hwnd, dirtyPtr);
}

std::uint32_t sc_GetFrontBufferData(std::uint32_t self, std::uint32_t) {
    return SwapChainOf(self) ? D3DERR_NOTAVAILABLE_ : D3DERR_INVALIDCALL_;
}

std::uint32_t sc_GetBackBuffer(std::uint32_t self, std::uint32_t index, std::uint32_t type, std::uint32_t out) {
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    return device_GetBackBuffer(chain->device, 0, index, type, out);
}

std::uint32_t sc_GetRasterStatus(std::uint32_t self, std::uint32_t out) {
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    return device_GetRasterStatus(chain->device, out);
}

std::uint32_t sc_GetDisplayMode(std::uint32_t self, std::uint32_t out) {
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    return device_GetDisplayMode(chain->device, out);
}

std::uint32_t sc_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(chain->device);
    if (!dev || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, chain->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t sc_GetPresentParameters(std::uint32_t self, std::uint32_t out) {
    D3D9SwapChain* chain = SwapChainOf(self);
    if (!chain) return D3DERR_INVALIDCALL_;
    return WriteGuest(out, &chain->pp, sizeof chain->pp) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

// ---------------------------------------------------------------------------
// Metodos: IDirect3DSurface9 (13)
// ---------------------------------------------------------------------------
std::uint32_t surf_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IDirect3DSurface9) || GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t surf_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t surf_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t surf_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(surface->device);
    if (!dev || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, surface->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t surf_GetContainer(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    (void)riid;
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;   // backbuffer nao pertence a uma textura
}

std::uint32_t surf_GetDesc(std::uint32_t self, std::uint32_t out) {
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface) return D3DERR_INVALIDCALL_;
    D3DSURFACE_DESC9 desc{};
    desc.Format = surface->format;
    desc.Type = 1;                 // D3DRTYPE_SURFACE
    desc.Usage = 0;
    desc.Pool = 0;                 // D3DPOOL_DEFAULT
    desc.MultiSampleType = 0;
    desc.MultiSampleQuality = 0;
    desc.Width = surface->width;
    desc.Height = surface->height;
    return WriteGuest(out, &desc, sizeof desc) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t surf_LockRect(std::uint32_t self, std::uint32_t outRect, std::uint32_t flags) {
    (void)flags;
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface) return D3DERR_INVALIDCALL_;
    if (surface->locked) return D3DERR_INVALIDCALL_;
    if (!surface->buffer || !GuestWritable(outRect, sizeof(D3DLOCKED_RECT9))) return D3DERR_INVALIDCALL_;
    surface->lock.Pitch = static_cast<std::int32_t>(surface->pitch);
    surface->lock.pBits = surface->buffer;
    if (!WriteGuest(outRect, &surface->lock, sizeof surface->lock)) return D3DERR_INVALIDCALL_;
    surface->locked = true;
    return D3D_OK_;
}

std::uint32_t surf_UnlockRect(std::uint32_t self) {
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface) return D3DERR_INVALIDCALL_;
    if (!surface->locked) return D3DERR_INVALIDCALL_;
    surface->locked = false;
    return D3D_OK_;
}

std::uint32_t surf_GetDC(std::uint32_t self, std::uint32_t out) {
    D3D9Surface* surface = SurfaceOf(self);
    if (!surface || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    WriteGuest32(out, 0);
    return D3DERR_NOTAVAILABLE_;
}

std::uint32_t surf_ReleaseDC(std::uint32_t self, std::uint32_t) {
    return SurfaceOf(self) ? D3DERR_INVALIDCALL_ : D3DERR_INVALIDCALL_;
}

// ---------------------------------------------------------------------------
// Tabelas e classes
// ---------------------------------------------------------------------------
GuestThunkFn g_deviceMethods[119];
GuestThunkFn g_swapChainMethods[10];
GuestThunkFn g_surfaceMethods[13];
Win32ComClass g_deviceClass;
Win32ComClass g_swapChainClass;
Win32ComClass g_surfaceClass;
Win32ComClass g_vertexShaderClass;
Win32ComClass g_pixelShaderClass;
Win32ComClass g_vertexDeclClass;

void InitClasses();   // definida abaixo; as classes de recurso a chamam

// Os objetos de shader/declaracao vem antes do caminho de desenho porque o
// desenho usa o bytecode ja traduzido (D3D9Shader) para montar o programa.
#include "d3d9_shader_objects.inc"
#include "d3d9_draw.inc"

const char* const kSwapChainNames[10] = {
    "QueryInterface", "AddRef", "Release", "Present", "GetFrontBufferData",
    "GetBackBuffer", "GetRasterStatus", "GetDisplayMode", "GetDevice", "GetPresentParameters"};
const std::uint8_t kSwapChainArgs[10] = {3, 1, 1, 6, 2, 4, 2, 2, 2, 2};

const char* const kSurfaceNames[13] = {
    "QueryInterface", "AddRef", "Release", "GetDevice", "GetContainer", "GetDesc",
    "LockRect", "UnlockRect", "GetDC", "ReleaseDC", "SetPrivateData", "GetPrivateData", "FreePrivateData"};
const std::uint8_t kSurfaceArgs[13] = {3, 1, 1, 2, 3, 2, 3, 1, 2, 2, 4, 4, 2};

void surface_Destroy(Win32ComObject* object) {
    auto* surface = static_cast<D3D9Surface*>(object);
    if (surface->buffer && surface->ownsBuffer) Win32_GuestFree(surface->buffer, surface->bytes);
    delete surface;
}

void device_Destroy(Win32ComObject* object) {
    auto* dev = static_cast<D3D9Device*>(object);
    if (dev->swapchain) {
        if (Win32ComObject* chain = Win32Com_Host(dev->swapchain)) Win32Com_Release(chain);
        dev->swapchain = 0;
    }
    if (dev->backbuffer) {
        if (Win32ComObject* surface = Win32Com_Host(dev->backbuffer)) Win32Com_Release(surface);
        dev->backbuffer = 0;
    }
    if (dev->ctx && dev->backend && dev->backend->destroyDevice) dev->backend->destroyDevice(dev->ctx);
    dev->ctx = nullptr;
    if (dev->parent) {
        if (Win32ComObject* parent = Win32Com_Host(dev->parent)) Win32Com_Release(parent);
        dev->parent = 0;
    }
    delete dev;
}

void InitClasses() {
    static bool initialized = [] {
        for (auto& method : g_deviceMethods) method = nullptr;
        g_deviceMethods[0] = WIN32_COM_THUNK(device_QueryInterface);
        g_deviceMethods[1] = WIN32_COM_THUNK(device_AddRef);
        g_deviceMethods[2] = WIN32_COM_THUNK(device_Release);
        g_deviceMethods[3] = WIN32_COM_THUNK(device_TestCooperativeLevel);
        g_deviceMethods[4] = WIN32_COM_THUNK(device_GetAvailableTextureMem);
        g_deviceMethods[5] = WIN32_COM_THUNK(device_EvictManagedResources);
        g_deviceMethods[6] = WIN32_COM_THUNK(device_GetDirect3D);
        g_deviceMethods[7] = WIN32_COM_THUNK(device_GetDeviceCaps);
        g_deviceMethods[8] = WIN32_COM_THUNK(device_GetDisplayMode);
        g_deviceMethods[9] = WIN32_COM_THUNK(device_GetCreationParameters);
        g_deviceMethods[12] = WIN32_COM_THUNK(device_ShowCursor);
        g_deviceMethods[13] = WIN32_COM_THUNK(device_CreateAdditionalSwapChain);
        g_deviceMethods[14] = WIN32_COM_THUNK(device_GetSwapChain);
        g_deviceMethods[15] = WIN32_COM_THUNK(device_GetNumberOfSwapChains);
        g_deviceMethods[16] = WIN32_COM_THUNK(device_Reset);
        g_deviceMethods[17] = WIN32_COM_THUNK(device_Present);
        g_deviceMethods[18] = WIN32_COM_THUNK(device_GetBackBuffer);
        g_deviceMethods[19] = WIN32_COM_THUNK(device_GetRasterStatus);
        g_deviceMethods[20] = WIN32_COM_THUNK(device_SetDialogBoxMode);
        g_deviceMethods[21] = WIN32_COM_THUNK(device_SetGammaRamp);
        g_deviceMethods[22] = WIN32_COM_THUNK(device_GetGammaRamp);
        g_deviceMethods[32] = WIN32_COM_THUNK(device_GetRenderTargetData);
        g_deviceMethods[33] = WIN32_COM_THUNK(device_GetFrontBufferData);
        g_deviceMethods[37] = WIN32_COM_THUNK(device_SetRenderTarget);
        g_deviceMethods[38] = WIN32_COM_THUNK(device_GetRenderTarget);
        g_deviceMethods[39] = WIN32_COM_THUNK(device_SetDepthStencilSurface);
        g_deviceMethods[40] = WIN32_COM_THUNK(device_GetDepthStencilSurface);
        g_deviceMethods[41] = WIN32_COM_THUNK(device_BeginScene);
        g_deviceMethods[42] = WIN32_COM_THUNK(device_EndScene);
        g_deviceMethods[43] = WIN32_COM_THUNK(device_Clear);
        g_deviceMethods[44] = WIN32_COM_THUNK(device_SetTransform);
        g_deviceMethods[45] = WIN32_COM_THUNK(device_GetTransform);
        g_deviceMethods[46] = WIN32_COM_THUNK(device_MultiplyTransform);
        g_deviceMethods[47] = WIN32_COM_THUNK(device_SetViewport);
        g_deviceMethods[48] = WIN32_COM_THUNK(device_GetViewport);
        g_deviceMethods[57] = WIN32_COM_THUNK(device_SetRenderState);
        g_deviceMethods[58] = WIN32_COM_THUNK(device_GetRenderState);
        g_deviceMethods[64] = WIN32_COM_THUNK(device_GetTexture);
        g_deviceMethods[65] = WIN32_COM_THUNK(device_SetTexture);
        g_deviceMethods[66] = WIN32_COM_THUNK(device_GetTextureStageState);
        g_deviceMethods[67] = WIN32_COM_THUNK(device_SetTextureStageState);
        g_deviceMethods[68] = WIN32_COM_THUNK(device_GetSamplerState);
        g_deviceMethods[69] = WIN32_COM_THUNK(device_SetSamplerState);
        g_deviceMethods[75] = WIN32_COM_THUNK(device_SetScissorRect);
        g_deviceMethods[76] = WIN32_COM_THUNK(device_GetScissorRect);
        g_deviceMethods[77] = WIN32_COM_THUNK(device_SetSoftwareVertexProcessing);
        g_deviceMethods[78] = WIN32_COM_THUNK(device_GetSoftwareVertexProcessing);
        g_deviceMethods[79] = WIN32_COM_THUNK(device_SetNPatchMode);
        // Indices exatos de d3d9.h (QI = 0). Estavam deslocados em 86..89, o
        // que fazia SetVertexDeclaration/SetFVF escreverem em enderecos que o
        // jogo passava como objetos.
        g_deviceMethods[86] = WIN32_COM_THUNK(device_CreateVertexDeclaration);
        g_deviceMethods[87] = WIN32_COM_THUNK(device_SetVertexDeclaration);
        g_deviceMethods[88] = WIN32_COM_THUNK(device_GetVertexDeclaration);
        g_deviceMethods[89] = WIN32_COM_THUNK(device_SetFVF);
        g_deviceMethods[90] = WIN32_COM_THUNK(device_GetFVF);
        g_deviceMethods[91] = WIN32_COM_THUNK(device_CreateVertexShader);
        g_deviceMethods[92] = WIN32_COM_THUNK(device_SetVertexShader);
        g_deviceMethods[93] = WIN32_COM_THUNK(device_GetVertexShader);
        g_deviceMethods[94] = WIN32_COM_THUNK(device_SetVertexShaderConstantF);
        g_deviceMethods[95] = WIN32_COM_THUNK(device_GetVertexShaderConstantF);
        g_deviceMethods[106] = WIN32_COM_THUNK(device_CreatePixelShader);
        g_deviceMethods[109] = WIN32_COM_THUNK(device_SetPixelShaderConstantF);
        g_deviceMethods[110] = WIN32_COM_THUNK(device_GetPixelShaderConstantF);
        g_deviceMethods[100] = WIN32_COM_THUNK(device_SetStreamSource);
        g_deviceMethods[101] = WIN32_COM_THUNK(device_GetStreamSource);
        g_deviceMethods[104] = WIN32_COM_THUNK(device_SetIndices);
        g_deviceMethods[105] = WIN32_COM_THUNK(device_GetIndices);
        g_deviceMethods[107] = WIN32_COM_THUNK(device_SetPixelShader);
        g_deviceMethods[108] = WIN32_COM_THUNK(device_GetPixelShader);
        g_deviceMethods[23] = WIN32_COM_THUNK(device_CreateTexture);
        g_deviceMethods[26] = WIN32_COM_THUNK(device_CreateVertexBuffer);
        g_deviceMethods[27] = WIN32_COM_THUNK(device_CreateIndexBuffer);
        g_deviceMethods[81] = WIN32_COM_THUNK(device_DrawPrimitive);
        g_deviceMethods[82] = WIN32_COM_THUNK(device_DrawIndexedPrimitive);
        g_deviceMethods[83] = WIN32_COM_THUNK(device_DrawPrimitiveUP);
        g_deviceMethods[84] = WIN32_COM_THUNK(device_DrawIndexedPrimitiveUP);
        g_deviceMethods[117] = WIN32_COM_THUNK(device_DeletePatch);

        g_deviceClass.name = "IDirect3DDevice9";
        g_deviceClass.count = 119;
        g_deviceClass.methodNames = kDeviceMethodNames;
        g_deviceClass.argCounts = kDeviceMethodArgs;
        g_deviceClass.methods = g_deviceMethods;

        g_swapChainMethods[0] = WIN32_COM_THUNK(sc_QueryInterface);
        g_swapChainMethods[1] = WIN32_COM_THUNK(sc_AddRef);
        g_swapChainMethods[2] = WIN32_COM_THUNK(sc_Release);
        g_swapChainMethods[3] = WIN32_COM_THUNK(sc_Present);
        g_swapChainMethods[4] = WIN32_COM_THUNK(sc_GetFrontBufferData);
        g_swapChainMethods[5] = WIN32_COM_THUNK(sc_GetBackBuffer);
        g_swapChainMethods[6] = WIN32_COM_THUNK(sc_GetRasterStatus);
        g_swapChainMethods[7] = WIN32_COM_THUNK(sc_GetDisplayMode);
        g_swapChainMethods[8] = WIN32_COM_THUNK(sc_GetDevice);
        g_swapChainMethods[9] = WIN32_COM_THUNK(sc_GetPresentParameters);
        g_swapChainClass.name = "IDirect3DSwapChain9";
        g_swapChainClass.count = 10;
        g_swapChainClass.methodNames = kSwapChainNames;
        g_swapChainClass.argCounts = kSwapChainArgs;
        g_swapChainClass.methods = g_swapChainMethods;

        g_surfaceMethods[0] = WIN32_COM_THUNK(surf_QueryInterface);
        g_surfaceMethods[1] = WIN32_COM_THUNK(surf_AddRef);
        g_surfaceMethods[2] = WIN32_COM_THUNK(surf_Release);
        g_surfaceMethods[3] = WIN32_COM_THUNK(surf_GetDevice);
        g_surfaceMethods[4] = WIN32_COM_THUNK(surf_GetContainer);
        g_surfaceMethods[5] = WIN32_COM_THUNK(surf_GetDesc);
        g_surfaceMethods[6] = WIN32_COM_THUNK(surf_LockRect);
        g_surfaceMethods[7] = WIN32_COM_THUNK(surf_UnlockRect);
        g_surfaceMethods[8] = WIN32_COM_THUNK(surf_GetDC);
        g_surfaceMethods[9] = WIN32_COM_THUNK(surf_ReleaseDC);
        g_surfaceClass.name = "IDirect3DSurface9";
        g_surfaceClass.count = 13;
        g_surfaceClass.methodNames = kSurfaceNames;
        g_surfaceClass.argCounts = kSurfaceArgs;
        g_surfaceClass.methods = g_surfaceMethods;

        InitResourceClasses();
        InitShaderClasses();
        return true;
    }();
    (void)initialized;
}

// Cria swapchain + backbuffer do dispositivo (memoria guest real).
bool DeviceCreateChildren(D3D9Device* dev) {
    auto* chain = new D3D9SwapChain();
    chain->device = dev->guest;
    chain->pp = dev->pp;
    chain->destroy = nullptr;
    const std::uint32_t chainGuest = Win32Com_Wrap(chain, &g_swapChainClass, 0);
    if (!chainGuest) { delete chain; return false; }
    dev->swapchain = chainGuest;

    auto* surface = new D3D9Surface();
    surface->device = dev->guest;
    surface->width = dev->pp.BackBufferWidth;
    surface->height = dev->pp.BackBufferHeight;
    surface->format = dev->pp.BackBufferFormat;
    surface->pitch = dev->pp.BackBufferWidth * 4u;
    surface->bytes = surface->pitch * dev->pp.BackBufferHeight;
    surface->buffer = Win32_GuestAlloc(surface->bytes);
    surface->destroy = surface_Destroy;
    if (!surface->buffer) { delete surface; return false; }
    const std::uint32_t surfaceGuest = Win32Com_Wrap(surface, &g_surfaceClass, 0);
    if (!surfaceGuest) { delete surface; return false; }
    dev->backbuffer = surfaceGuest;
    dev->viewport = D3DVIEWPORT9{0, 0, dev->pp.BackBufferWidth, dev->pp.BackBufferHeight, 0.0f, 1.0f};
    return true;
}

// ---------------------------------------------------------------------------
// CreateDevice (16) / Direct3DCreate9
// ---------------------------------------------------------------------------
std::uint32_t d3d9_CreateDevice(std::uint32_t self, std::uint32_t adapter, std::uint32_t deviceType,
                                std::uint32_t hFocusWindow, std::uint32_t behaviorFlags,
                                std::uint32_t ppAddress, std::uint32_t out) {
    if (!Win32Com_Host(self)) { Win32_Log("[d3d9] CreateDevice: this invalido"); return D3DERR_INVALIDCALL_; }
    if (adapter != 0 || deviceType != D3DDEVTYPE_HAL_) {
        Win32_Log("[d3d9] CreateDevice: adapter/deviceType invalido (%u/%u)", adapter, deviceType);
        return D3DERR_INVALIDCALL_;
    }
    if (!GuestWritable(out, 4)) { Win32_Log("[d3d9] CreateDevice: ponteiro de saida invalido"); return D3DERR_INVALIDCALL_; }
    D3DPRESENT_PARAMETERS9 pp{};
    if (!ReadGuest(ppAddress, &pp, sizeof pp)) {
        Win32_Log("[d3d9] CreateDevice: D3DPRESENT_PARAMETERS invalido (%08X)", ppAddress);
        return D3DERR_INVALIDCALL_;
    }
    if (pp.BackBufferWidth == 0 || pp.BackBufferHeight == 0) {
        Win32_Log("[d3d9] CreateDevice: backbuffer %ux%u invalido", pp.BackBufferWidth, pp.BackBufferHeight);
        return D3DERR_INVALIDCALL_;
    }
    if (!FormatIsBackBuffer(pp.BackBufferFormat)) {
        Win32_Log("[d3d9] CreateDevice: formato de backbuffer %u nao suportado", pp.BackBufferFormat);
        return D3DERR_INVALIDCALL_;
    }
    if (pp.Windowed > 1) { Win32_Log("[d3d9] CreateDevice: Windowed=%d invalido", pp.Windowed); return D3DERR_INVALIDCALL_; }
    if (pp.SwapEffect < D3DSWAPEFFECT_DISCARD_ || pp.SwapEffect > D3DSWAPEFFECT_COPY_) {
        Win32_Log("[d3d9] CreateDevice: SwapEffect=%u invalido", pp.SwapEffect);
        return D3DERR_INVALIDCALL_;
    }
    const Win32D3D9Backend* backend = Backend();
    if (!backend || !backend->createDevice) {
        Win32_Log("[d3d9] CreateDevice recusado: nenhum backend grafico registrado");
        WriteGuest32(out, 0);
        return D3DERR_NOTAVAILABLE_;
    }
    std::int32_t hr = 0;
    void* ctx = backend->createDevice(&pp, &hr);
    if (!ctx || hr != static_cast<std::int32_t>(D3D_OK_)) {
        Win32_Log("[d3d9] backend %s recusou o dispositivo (hr=%08X)", backend->name, static_cast<std::uint32_t>(hr));
        WriteGuest32(out, 0);
        return static_cast<std::uint32_t>(hr ? hr : D3DERR_NOTAVAILABLE_);
    }
    auto* dev = new D3D9Device();
    dev->parent = self;
    dev->hwnd = hFocusWindow;
    dev->behavior = behaviorFlags;
    dev->pp = pp;
    dev->backend = backend;
    dev->ctx = ctx;
    dev->destroy = device_Destroy;
    const std::uint32_t guest = Win32Com_Wrap(dev, &g_deviceClass, 0);
    if (!guest) {
        if (backend->destroyDevice) backend->destroyDevice(ctx);
        delete dev;
        WriteGuest32(out, 0);
        return D3DERR_NOTAVAILABLE_;
    }
    if (Win32ComObject* parent = Win32Com_Host(self)) Win32Com_AddRef(parent);
    if (!DeviceCreateChildren(dev)) {
        Win32_Log("[d3d9] sem memoria guest para swapchain/backbuffer");
        Win32Com_Release(dev);
        WriteGuest32(out, 0);
        return D3DERR_OUTOFVIDEOMEMORY_LOCAL;
    }
    WriteGuest32(out, guest);
    Win32_Log("[d3d9] dispositivo %08X criado (%s, %ux%u, formato %u)", guest, backend->name,
              pp.BackBufferWidth, pp.BackBufferHeight, pp.BackBufferFormat);
    return D3D_OK_;
}

} // namespace

// ---------------------------------------------------------------------------
// IDirect3D9 (17 metodos)
// ---------------------------------------------------------------------------
namespace {

const char* const kD3D9Names[17] = {
    "QueryInterface", "AddRef", "Release", "RegisterSoftwareDevice", "GetAdapterCount",
    "GetAdapterIdentifier", "GetAdapterModeCount", "EnumAdapterModes", "GetAdapterDisplayMode",
    "CheckDeviceType", "CheckDeviceFormat", "CheckDeviceMultiSampleType", "CheckDepthStencilMatch",
    "CheckDeviceFormatConversion", "GetDeviceCaps", "GetAdapterMonitor", "CreateDevice"};
const std::uint8_t kD3D9Args[17] = {3, 1, 1, 2, 1, 4, 3, 5, 3, 6, 7, 7, 6, 5, 4, 2, 7};

GuestThunkFn g_d3d9Methods[17];
Win32ComClass g_d3d9Class;

void InitD3D9Class() {
    static bool initialized = [] {
        for (auto& method : g_d3d9Methods) method = nullptr;
        g_d3d9Methods[0] = WIN32_COM_THUNK(d3d9_QueryInterface);
        g_d3d9Methods[1] = WIN32_COM_THUNK(d3d9_AddRef);
        g_d3d9Methods[2] = WIN32_COM_THUNK(d3d9_Release);
        g_d3d9Methods[3] = WIN32_COM_THUNK(d3d9_RegisterSoftwareDevice);
        g_d3d9Methods[4] = WIN32_COM_THUNK(d3d9_GetAdapterCount);
        g_d3d9Methods[5] = WIN32_COM_THUNK(d3d9_GetAdapterIdentifier);
        g_d3d9Methods[6] = WIN32_COM_THUNK(d3d9_GetAdapterModeCount);
        g_d3d9Methods[7] = WIN32_COM_THUNK(d3d9_EnumAdapterModes);
        g_d3d9Methods[8] = WIN32_COM_THUNK(d3d9_GetAdapterDisplayMode);
        g_d3d9Methods[9] = WIN32_COM_THUNK(d3d9_CheckDeviceType);
        g_d3d9Methods[10] = WIN32_COM_THUNK(d3d9_CheckDeviceFormat);
        g_d3d9Methods[11] = WIN32_COM_THUNK(d3d9_CheckDeviceMultiSampleType);
        g_d3d9Methods[12] = WIN32_COM_THUNK(d3d9_CheckDepthStencilMatch);
        g_d3d9Methods[13] = WIN32_COM_THUNK(d3d9_CheckDeviceFormatConversion);
        g_d3d9Methods[14] = WIN32_COM_THUNK(d3d9_GetDeviceCaps);
        g_d3d9Methods[15] = WIN32_COM_THUNK(d3d9_GetAdapterMonitor);
        g_d3d9Methods[16] = WIN32_COM_THUNK(d3d9_CreateDevice);
        g_d3d9Class.name = "IDirect3D9";
        g_d3d9Class.count = 17;
        g_d3d9Class.methodNames = kD3D9Names;
        g_d3d9Class.argCounts = kD3D9Args;
        g_d3d9Class.methods = g_d3d9Methods;
        return true;
    }();
    (void)initialized;
}

} // namespace

extern const std::uint8_t kIID_IUnknown[16] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46};
extern const std::uint8_t kIID_IDirect3D9[16] = {0xCA,0xCB,0xBD,0x81,0xD4,0x64,0x6D,0x42,0xAE,0x8D,0xAD,0x01,0x47,0xF4,0x27,0x5C};
extern const std::uint8_t kIID_IDirect3DDevice9[16] = {0x96,0x3B,0x22,0xD0,0x7A,0xBF,0xFD,0x43,0x92,0xBD,0xA4,0x3B,0x0D,0x82,0xB9,0xEB};
extern const std::uint8_t kIID_IDirect3DSwapChain9[16] = {0xF2,0x50,0x49,0x79,0xFC,0xAD,0x8A,0x45,0x90,0x5E,0x10,0xA1,0x0B,0x0B,0x50,0x3B};
extern const std::uint8_t kIID_IDirect3DSurface9[16] = {0x3A,0xAF,0xFB,0x0C,0xF6,0x9F,0x9A,0x42,0x99,0xB3,0xA2,0x79,0x6A,0xF8,0xB8,0x9B};

extern "C" void Win32D3D9_RegisterBackend(const Win32D3D9Backend* backend) {
    std::lock_guard<std::mutex> lock(g_backendMutex);
    g_backend = backend;
    g_frames = 0;
    Win32_Log("[d3d9] backend registrado: %s", backend ? backend->name : "(nenhum)");
}

extern "C" const Win32D3D9Backend* Win32D3D9_Backend() { return Backend(); }

extern "C" std::uint32_t Win32D3D9_FrameCount() {
    std::lock_guard<std::mutex> lock(g_backendMutex);
    return g_frames;
}

extern "C" std::uint32_t Win32D3D9_DrawCalls() { return g_drawCalls; }
extern "C" std::uint32_t Win32D3D9_DrawnVertices() { return g_drawnVertices; }
extern "C" void Win32D3D9_ResetCounters() {
    std::lock_guard<std::mutex> lock(g_backendMutex);
    g_frames = 0;
    g_drawCalls = 0;
    g_drawnVertices = 0;
}

// ---------------------------------------------------------------------------
// Exports d3d9.dll
// ---------------------------------------------------------------------------
namespace {

std::uint32_t Direct3DCreate9(std::uint32_t sdkVersion) {
    if (sdkVersion != 32u) {   // D3D_SDK_VERSION
        Win32_Log("[d3d9] Direct3DCreate9: versao de SDK nao suportada (%u)", sdkVersion);
        return 0;
    }
    InitD3D9Class();
    InitClasses();
    auto* object = new D3D9Object();
    const std::uint32_t guest = Win32Com_Wrap(object, &g_d3d9Class, 0);
    if (!guest) { delete object; return 0; }
    Win32_Log("[d3d9] Direct3DCreate9(%u) = %08X (backend %s)", sdkVersion, guest,
              g_backend ? g_backend->name : "nao registrado");
    return guest;
}

std::uint32_t Direct3DCreate9Ex(std::uint32_t sdkVersion, std::uint32_t out) {
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    const std::uint32_t guest = Direct3DCreate9(sdkVersion);
    if (!guest) { WriteGuest32(out, 0); return D3DERR_NOTAVAILABLE_; }
    WriteGuest32(out, guest);
    return D3D_OK_;
}

std::uint32_t D3DPERF_BeginEvent(std::uint32_t, std::uint32_t) { return 0; }
std::uint32_t D3DPERF_EndEvent() { return 0; }
std::uint32_t D3DPERF_GetStatus() { return 0; }
void D3DPERF_SetOptions(std::uint32_t) {}
std::uint32_t D3DPERF_QueryRepeatFrame() { return 0; }
void D3DPERF_SetMarker(std::uint32_t, std::uint32_t) {}
void D3DPERF_SetRegion(std::uint32_t, std::uint32_t) {}

struct D3D9Registrar {
    D3D9Registrar() {
        Win32_RegisterExport("d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(WIN32_COM_THUNK(Direct3DCreate9)));
        Win32_RegisterExport("d3d9.dll", "Direct3DCreate9Ex", reinterpret_cast<void*>(WIN32_COM_THUNK(Direct3DCreate9Ex)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_BeginEvent", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_BeginEvent)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_EndEvent", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_EndEvent)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_GetStatus", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_GetStatus)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_SetOptions", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_SetOptions)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_QueryRepeatFrame", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_QueryRepeatFrame)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_SetMarker", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_SetMarker)));
        Win32_RegisterExport("d3d9.dll", "D3DPERF_SetRegion", reinterpret_cast<void*>(WIN32_COM_THUNK(D3DPERF_SetRegion)));
    }
};

D3D9Registrar g_d3d9Registrar;

} // namespace
