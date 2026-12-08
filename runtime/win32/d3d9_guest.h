#pragma once
// ============================================================================
// d3d9_guest.h - IDirect3D9 / IDirect3DDevice9 reais sobre a ponte COM guest
//
// O objeto IDirect3D9 e real (consultas de adaptador/formato/caps vem do host).
// CreateDevice so cria um dispositivo se existir um backend grafico registrado:
// um backend e o que possui a swapchain/renderizador. Sem backend,
// CreateDevice devolve D3DERR_NOTAVAILABLE e nada e fingido.
// ============================================================================

#include "win32_types.h"
#include "win32_com.h"

#include <cstdint>

// Layouts x86 (32 bits) usados pelo guest.
struct D3DPRESENT_PARAMETERS9 {
    std::uint32_t BackBufferWidth;
    std::uint32_t BackBufferHeight;
    std::uint32_t BackBufferFormat;
    std::uint32_t BackBufferCount;
    std::uint32_t MultiSampleType;
    std::uint32_t MultiSampleQuality;
    std::uint32_t SwapEffect;
    std::uint32_t hDeviceWindow;
    std::int32_t  Windowed;
    std::int32_t  EnableAutoDepthStencil;
    std::uint32_t AutoDepthStencilFormat;
    std::uint32_t Flags;
    std::uint32_t FullScreen_RefreshRateInHz;
    std::uint32_t PresentationInterval;
};
static_assert(sizeof(D3DPRESENT_PARAMETERS9) == 56, "D3DPRESENT_PARAMETERS x86");

struct D3DDISPLAYMODE9 {
    std::uint32_t Width;
    std::uint32_t Height;
    std::uint32_t RefreshRate;
    std::uint32_t Format;
};

struct D3DVIEWPORT9 {
    std::uint32_t X, Y, Width, Height;
    float MinZ, MaxZ;
};

struct D3DRECT9 { std::int32_t x1, y1, x2, y2; };

struct D3DDEVICE_CREATION_PARAMETERS9 {
    std::uint32_t AdapterOrdinal;
    std::uint32_t DeviceType;
    std::uint32_t hFocusWindow;
    std::uint32_t BehaviorFlags;
};

struct D3DRASTER_STATUS9 { std::int32_t InVBlank; std::uint32_t ScanLine; };
struct D3DLOCKED_RECT9 { std::int32_t Pitch; std::uint32_t pBits; };

struct D3DSURFACE_DESC9 {
    std::uint32_t Format, Type, Usage, Pool;
    std::uint32_t MultiSampleType, MultiSampleQuality;
    std::uint32_t Width, Height;
};

struct D3DADAPTER_IDENTIFIER9 {
    char Driver[512];
    char Description[512];
    char DeviceName[32];
    std::int64_t DriverVersion;
    std::uint32_t VendorId, DeviceId, SubSysId, Revision;
    std::uint32_t DeviceIdentifier, WHQLLevel;
};
static_assert(sizeof(D3DADAPTER_IDENTIFIER9) == 1088, "D3DADAPTER_IDENTIFIER9");

// ---------------------------------------------------------------------------
// Vertice canonico: o FVF do D3D9 e decodificado no runtime e o backend
// recebe sempre posicao/cor/uv, sem precisar conhecer os codigos FVF.
// ---------------------------------------------------------------------------
struct Win32D3D9Vertex {
    float x, y, z, w;
    float r, g, b, a;
    float u, v;
};

struct Win32D3D9TextureDesc {
    std::uint32_t width = 0, height = 0, levels = 1;
    std::uint32_t format = 0, usage = 0, pool = 0;
};

struct Win32D3D9DrawPacket {
    const Win32D3D9Vertex* vertices = nullptr;
    std::uint32_t vertexCount = 0;
    const std::uint32_t* indices = nullptr;   // nullptr => nao indexado
    std::uint32_t indexCount = 0;
    std::uint32_t primitiveType = 4;          // D3DPT_TRIANGLELIST
    const float* worldViewProj = nullptr;     // 16 floats, row-major (v * M)
    void* texture = nullptr;                  // handle opaco do backend
    std::uint32_t alphaBlend = 0, srcBlend = 5, dstBlend = 6, cullMode = 3;
    std::uint32_t zEnable = 1, zWrite = 1, lighting = 1;
    float minZ = 0.0f, maxZ = 1.0f;
};

// ---------------------------------------------------------------------------
// Shaders: um programa e o par VS/PS traduzido + a ligacao entre as entradas
// do VS (v#) e os elementos da declaracao de vertice.
// ---------------------------------------------------------------------------
struct Win32D3D9ShaderAttribute {
    std::uint32_t location = 0;   // registro v# do vertex shader
    std::uint32_t stream = 0;
    std::uint32_t offset = 0;     // offset do elemento + offset do stream
    std::uint32_t stride = 0;
    std::uint32_t type = 2;       // D3DDECLTYPE (2 = FLOAT3)
    std::uint32_t method = 0;     // D3DDECLMETHOD
};

struct Win32D3D9ShaderProgramDesc {
    const char* vertexGlsl = nullptr;
    const char* fragmentGlsl = nullptr;
    const Win32D3D9ShaderAttribute* attributes = nullptr;
    std::uint32_t attributeCount = 0;
};

struct Win32D3D9ShaderDrawPacket {
    const std::uint8_t* const* streams = nullptr;    // dados host de cada stream
    const std::uint32_t* streamBytes = nullptr;
    std::uint32_t streamCount = 0;
    const std::uint32_t* indices = nullptr;          // ja com BaseVertexIndex aplicado
    std::uint32_t indexCount = 0;
    std::uint32_t primitiveType = 4;
    std::uint32_t startVertex = 0;
    std::uint32_t vertexCount = 0;
    const float* vertexConstants = nullptr;
    std::uint32_t vertexConstantCount = 0;
    const float* pixelConstants = nullptr;
    std::uint32_t pixelConstantCount = 0;
    void* textures[8] = {};
    std::uint32_t textureCount = 0;
    std::uint32_t alphaBlend = 0, srcBlend = 5, dstBlend = 6, cullMode = 3;
    std::uint32_t zEnable = 1, zWrite = 1;
    float minZ = 0.0f, maxZ = 1.0f;
};

// ---------------------------------------------------------------------------
// Backend grafico. Um backend implementa a swapchain e a apresentacao.
// ---------------------------------------------------------------------------
struct Win32D3D9Backend {
    const char* name = "none";
    // Blob D3DCAPS9 (304 bytes) exatamente como o backend responderia.
    const std::uint8_t* caps = nullptr;
    std::uint32_t capsBytes = 0;
    // Modo de display que o host oferece.
    std::uint32_t displayWidth = 0, displayHeight = 0, refreshRate = 0, displayFormat = 22;
    // Ciclo de vida do dispositivo.
    void* (*createDevice)(const D3DPRESENT_PARAMETERS9* pp, std::int32_t* outHr) = nullptr;
    void (*destroyDevice)(void* device) = nullptr;
    std::int32_t (*reset)(void* device, const D3DPRESENT_PARAMETERS9* pp) = nullptr;
    std::int32_t (*beginScene)(void* device) = nullptr;
    std::int32_t (*endScene)(void* device) = nullptr;
    std::int32_t (*clear)(void* device, std::uint32_t flags, std::uint32_t color, float z,
                          std::uint32_t stencil, const D3DRECT9* rects, std::uint32_t count) = nullptr;
    std::int32_t (*present)(void* device, const D3DRECT9* src, const D3DRECT9* dst,
                            std::uint32_t hwnd, const void* dirty) = nullptr;
    // Recursos e desenho. Opcionais: sem eles o device devolve
    // D3DERR_NOTAVAILABLE em CreateTexture/CreateVertexBuffer/Draw*.
    // desc->levels recebe de volta quantos niveis o backend realmente alocou.
    void* (*createTexture)(void* device, Win32D3D9TextureDesc* desc, std::int32_t* outHr) = nullptr;
    std::int32_t (*uploadTexture)(void* device, void* texture, std::uint32_t level, const void* pixels,
                                  std::uint32_t pitch, std::uint32_t width, std::uint32_t height,
                                  std::uint32_t format) = nullptr;
    void (*destroyTexture)(void* device, void* texture) = nullptr;
    std::int32_t (*draw)(void* device, const Win32D3D9DrawPacket* packet) = nullptr;
    // Caminho de shader: programa compilado a partir do GLSL traduzido e
    // desenho com streams crus + constantes. Sem essas entradas o device
    // devolve D3DERR_NOTAVAILABLE em desenho com vertex shader.
    void* (*createShaderProgram)(void* device, const Win32D3D9ShaderProgramDesc* desc,
                                 std::int32_t* outHr) = nullptr;
    void (*destroyShaderProgram)(void* device, void* program) = nullptr;
    std::int32_t (*drawShader)(void* device, void* program,
                               const Win32D3D9ShaderDrawPacket* packet) = nullptr;
};

extern "C" void Win32D3D9_RegisterBackend(const Win32D3D9Backend* backend);
extern "C" const Win32D3D9Backend* Win32D3D9_Backend();
// Contadores reais do caminho de apresentacao (para testes e relatorio).
extern "C" std::uint32_t Win32D3D9_FrameCount();
// Contadores reais do caminho de desenho (provam que comandos chegaram ao backend).
extern "C" std::uint32_t Win32D3D9_DrawCalls();
extern "C" std::uint32_t Win32D3D9_DrawnVertices();
extern "C" void Win32D3D9_ResetCounters();

// IIDs (d3d9.h)
extern const std::uint8_t kIID_IUnknown[16];
extern const std::uint8_t kIID_IDirect3D9[16];
extern const std::uint8_t kIID_IDirect3DDevice9[16];
extern const std::uint8_t kIID_IDirect3DSwapChain9[16];
extern const std::uint8_t kIID_IDirect3DSurface9[16];
