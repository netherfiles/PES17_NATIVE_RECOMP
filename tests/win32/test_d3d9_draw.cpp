// Testes do caminho de desenho do IDirect3DDevice9 (Fase 3).
//
// Um backend de teste grava o Win32D3D9DrawPacket que recebe, para provar que
// o runtime: cria textura/vertex buffer/index buffer em memoria guest, decodifica
// o FVF (posicao, cor, uv), compoe World*View*Projection, resolve indices com
// BaseVertexIndex e entrega vertices/indices/textura ao backend. Sem backend,
// nada devolve sucesso falso.
#include "win32_types.h"
#include "win32_abi.h"
#include "win32_com.h"
#include "d3d9_guest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static int failures = 0;
static int passes = 0;
#define CHECK(cond, msg) do { if (cond) { ++passes; std::printf("PASS: %s\n", msg); } \
    else { ++failures; std::printf("FAIL: %s\n", msg); } } while (0)

static constexpr std::uint32_t kBase = 0x00010000u;
static constexpr std::uint32_t kSize = 0x01000000u;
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

// ---------------------------------------------------------------------------
// Backend de teste que grava o que recebeu
// ---------------------------------------------------------------------------
struct Recorder {
    int devicesCreated = 0;
    int devicesDestroyed = 0;
    int texturesCreated = 0;
    int texturesDestroyed = 0;
    int uploads = 0;
    std::uint32_t uploadFormat = 0;
    std::vector<std::uint8_t> lastUpload;
    std::uint32_t lastUploadPitch = 0;
    void* lastTexture = nullptr;

    bool hasDraw = false;
    Win32D3D9DrawPacket packet{};
    std::vector<Win32D3D9Vertex> vertices;
    std::vector<std::uint32_t> indices;
    float mvp[16] = {};
    void* texture = nullptr;
};
static Recorder g_rec;
static std::uint8_t g_caps[304];

// Backend de shader: grava o programa recebido e o draw packet cru.
struct ShaderRecorder {
    int programsCreated = 0;
    int programsDestroyed = 0;
    int shaderDraws = 0;
    std::string vsGlsl;
    std::string psGlsl;
    std::vector<Win32D3D9ShaderAttribute> attributes;
    void* lastProgram = nullptr;
    const std::uint8_t* stream0 = nullptr;
    std::uint32_t stream0Bytes = 0;
    std::vector<std::uint32_t> indices;
    std::uint32_t startVertex = 0;
    std::uint32_t vertexCount = 0;
    std::uint32_t vertexConstantsCount = 0;
    std::uint32_t pixelConstantsCount = 0;
    std::uint32_t textureCount = 0;
    void* texture0 = nullptr;
};
static ShaderRecorder g_shader;
static int g_shaderProgramToken = 0;

static void* RecCreateShaderProgram(void*, const Win32D3D9ShaderProgramDesc* desc,
                                    std::int32_t* outHr) {
    if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    if (!desc || !desc->vertexGlsl || !desc->fragmentGlsl || !desc->attributeCount ||
        !desc->attributes)
        return nullptr;
    ++g_shader.programsCreated;
    g_shader.vsGlsl = desc->vertexGlsl;
    g_shader.psGlsl = desc->fragmentGlsl;
    g_shader.attributes.assign(desc->attributes, desc->attributes + desc->attributeCount);
    if (outHr) *outHr = 0;
    return &g_shaderProgramToken;
}

static void RecDestroyShaderProgram(void*, void*) { ++g_shader.programsDestroyed; }

static std::int32_t RecDrawShader(void*, void* program, const Win32D3D9ShaderDrawPacket* packet) {
    if (!program || !packet || !packet->streams) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    ++g_shader.shaderDraws;
    g_shader.lastProgram = program;
    g_shader.stream0 = packet->streams[0];
    g_shader.stream0Bytes = packet->streamBytes ? packet->streamBytes[0] : 0;
    g_shader.indices.assign(packet->indices, packet->indices + packet->indexCount);
    g_shader.startVertex = packet->startVertex;
    g_shader.vertexCount = packet->vertexCount;
    g_shader.vertexConstantsCount = packet->vertexConstantCount;
    g_shader.pixelConstantsCount = packet->pixelConstantCount;
    g_shader.textureCount = packet->textureCount;
    g_shader.texture0 = packet->textures[0];
    return 0;
}

static void* RecCreateDevice(const D3DPRESENT_PARAMETERS9*, std::int32_t* outHr) {
    ++g_rec.devicesCreated;
    if (outHr) *outHr = 0;
    return &g_rec;
}
static void RecDestroyDevice(void*) { ++g_rec.devicesDestroyed; }
static std::int32_t RecReset(void*, const D3DPRESENT_PARAMETERS9*) { return 0; }
static std::int32_t RecOk(void*) { return 0; }
static std::int32_t RecClear(void*, std::uint32_t, std::uint32_t, float, std::uint32_t, const D3DRECT9*,
                             std::uint32_t) {
    return 0;
}
static std::int32_t RecPresent(void*, const D3DRECT9*, const D3DRECT9*, std::uint32_t, const void*) {
    return 0;
}
static void* RecCreateTexture(void*, Win32D3D9TextureDesc* desc, std::int32_t* outHr) {
    if (!desc) { if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_INVALIDCALL); return nullptr; }
    ++g_rec.texturesCreated;
    g_rec.lastTexture = reinterpret_cast<void*>(0x1000u + static_cast<std::uintptr_t>(g_rec.texturesCreated));
    desc->levels = 1;
    if (outHr) *outHr = 0;
    return g_rec.lastTexture;
}
static std::int32_t RecUpload(void*, void* texture, std::uint32_t level, const void* pixels,
                              std::uint32_t pitch, std::uint32_t width, std::uint32_t height,
                              std::uint32_t format) {
    if (!texture || !pixels || level != 0) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    ++g_rec.uploads;
    g_rec.lastUpload.assign(static_cast<const std::uint8_t*>(pixels),
                            static_cast<const std::uint8_t*>(pixels) + pitch * height);
    g_rec.lastUploadPitch = pitch;
    g_rec.uploadFormat = format;
    return 0;
}
static void RecDestroyTexture(void*, void*) { ++g_rec.texturesDestroyed; }
static std::int32_t RecDraw(void*, const Win32D3D9DrawPacket* packet) {
    if (!packet || !packet->vertices) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    g_rec.hasDraw = true;
    g_rec.packet = *packet;
    g_rec.vertices.assign(packet->vertices, packet->vertices + packet->vertexCount);
    g_rec.indices.clear();
    if (packet->indices) g_rec.indices.assign(packet->indices, packet->indices + packet->indexCount);
    if (packet->worldViewProj) std::memcpy(g_rec.mvp, packet->worldViewProj, sizeof g_rec.mvp);
    g_rec.texture = packet->texture;
    return 0;
}

static Win32D3D9Backend MakeBackend(bool withResources) {
    Win32D3D9Backend backend{};
    backend.name = "recording-backend";
    backend.caps = g_caps;
    backend.capsBytes = sizeof g_caps;
    backend.displayWidth = 1024;
    backend.displayHeight = 768;
    backend.displayFormat = 22;
    backend.createDevice = &RecCreateDevice;
    backend.destroyDevice = &RecDestroyDevice;
    backend.reset = &RecReset;
    backend.beginScene = &RecOk;
    backend.endScene = &RecOk;
    backend.clear = &RecClear;
    backend.present = &RecPresent;
    if (withResources) {
        backend.createTexture = &RecCreateTexture;
        backend.uploadTexture = &RecUpload;
        backend.destroyTexture = &RecDestroyTexture;
        backend.draw = &RecDraw;
        backend.createShaderProgram = &RecCreateShaderProgram;
        backend.destroyShaderProgram = &RecDestroyShaderProgram;
        backend.drawShader = &RecDrawShader;
    }
    return backend;
}

// FVF XYZ | DIFFUSE | TEX1 (D3DFVF_*)
static constexpr std::uint32_t kFvf = 0x002u | 0x040u | 0x100u;

struct FvfVertex {
    float x, y, z;
    std::uint32_t color;
    float u, v;
};
static_assert(sizeof(FvfVertex) == 24, "stride do FVF");

static void PushVertex(std::uint32_t address, float x, float y, float z, std::uint32_t color, float u,
                       float v) {
    FvfVertex vertex{x, y, z, color, u, v};
    WriteBytes(address, &vertex, sizeof vertex);
}

static void MakeIdentity(float m[16]) {
    std::memset(m, 0, 64);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    void* memory = std::calloc(1, kSize);
    if (!memory) { std::printf("FAIL: sem memoria\n"); return 1; }
    Win32_ConfigureGuestMemory(memory, kBase, kBase + kSize);
    Win32_GuestHeapConfigure(kBase + 0x00210000u, 0x00C00000u);

    const std::uint32_t create9 = Win32_ResolveImport("d3d9.dll", "Direct3DCreate9");
    CHECK(create9 != 0, "d3d9.dll!Direct3DCreate9 registrado");

    Win32D3D9Backend backend = MakeBackend(true);
    Win32D3D9_RegisterBackend(&backend);

    const std::uint32_t d3d9 = InvokeThunk(create9, {32u}).eax;
    CHECK(d3d9 != 0, "IDirect3D9 criado");

    const std::uint32_t ppAddress = kBase + 0x40000u;
    D3DPRESENT_PARAMETERS9 pp{};
    pp.BackBufferWidth = 1024;
    pp.BackBufferHeight = 768;
    pp.BackBufferFormat = 22;
    pp.BackBufferCount = 1;
    pp.SwapEffect = 1;
    pp.Windowed = 1;
    pp.EnableAutoDepthStencil = 1;
    pp.AutoDepthStencilFormat = 75;
    WriteBytes(ppAddress, &pp, sizeof pp);
    const std::uint32_t outDevice = kBase + 0x41000u;
    CHECK(Call(d3d9, 16, {0u, 1u, 0u, 0x50u, ppAddress, outDevice}).eax == kD3D_OK,
          "CreateDevice cria o dispositivo com backend");
    const std::uint32_t device = ReadU32(outDevice);
    CHECK(device != 0, "dispositivo guest devolvido");

    // ---- vertex buffer ----
    const std::uint32_t outVb = kBase + 0x42000u;
    CHECK(Call(device, 26, {3u * sizeof(FvfVertex), 0u, kFvf, 0u, outVb}).eax == kD3D_OK,
          "CreateVertexBuffer devolve buffer real");
    const std::uint32_t vb = ReadU32(outVb);
    CHECK(vb != 0, "vertex buffer e um objeto COM guest");

    const std::uint32_t outPtr = kBase + 0x42100u;
    CHECK(Call(vb, 11, {0u, 0u, outPtr, 0u}).eax == kD3D_OK, "VertexBuffer::Lock devolve ponteiro guest");
    const std::uint32_t vbData = ReadU32(outPtr);
    PushVertex(vbData + 0u, 0.0f, 0.0f, 0.5f, 0xFFFF0000u, 0.0f, 0.0f);
    PushVertex(vbData + 24u, 1.0f, 0.0f, 0.5f, 0xFF00FF00u, 1.0f, 0.0f);
    PushVertex(vbData + 48u, 0.0f, 1.0f, 0.5f, 0xFF0000FFu, 0.0f, 1.0f);
    CHECK(Call(vb, 12, {}).eax == kD3D_OK, "VertexBuffer::Unlock");

    // ---- index buffer ----
    const std::uint32_t outIb = kBase + 0x43000u;
    CHECK(Call(device, 27, {6u, 0u, 101u, 0u, outIb}).eax == kD3D_OK, "CreateIndexBuffer (INDEX16)");
    const std::uint32_t ib = ReadU32(outIb);
    CHECK(Call(ib, 11, {0u, 0u, outPtr, 0u}).eax == kD3D_OK, "IndexBuffer::Lock");
    {
        const std::uint16_t indices[3] = {0, 1, 2};
        WriteBytes(ReadU32(outPtr), indices, sizeof indices);
    }
    CHECK(Call(ib, 12, {}).eax == kD3D_OK, "IndexBuffer::Unlock");

    // ---- textura 4x4 A8R8G8B8 ----
    const std::uint32_t outTex = kBase + 0x44000u;
    CHECK(Call(device, 23, {4u, 4u, 1u, 0u, 21u, 0u, outTex}).eax == kD3D_OK,
          "CreateTexture cria textura no backend");
    const std::uint32_t texture = ReadU32(outTex);
    const std::uint32_t outLock = kBase + 0x44100u;
    CHECK(Call(texture, 19, {0u, outLock, 0u}).eax == kD3D_OK, "Texture::LockRect nivel 0");
    CHECK(ReadU32(outLock) == 16u, "pitch da textura 4x4 ARGB8 = 16");
    const std::uint32_t texData = ReadU32(outLock + 4u);
    {
        std::vector<std::uint32_t> pixels(16);
        for (std::uint32_t i = 0; i < 16; ++i) pixels[i] = 0xFF000000u | (i * 0x00010101u);
        WriteBytes(texData, pixels.data(), pixels.size() * 4u);
    }
    CHECK(Call(texture, 20, {0u}).eax == kD3D_OK, "Texture::UnlockRect envia pixels ao backend");
    CHECK(g_rec.uploads == 1, "backend recebeu upload da textura");
    CHECK(g_rec.lastUploadPitch == 16u && g_rec.lastUpload.size() == 64u,
          "upload com pitch (16) e tamanho (4 linhas x 16) corretos");
    CHECK(g_rec.uploadFormat == 21u, "upload informa o formato D3D original");

    // ---- estado e desenho ----
    CHECK(Call(device, 65, {0u, texture}).eax == kD3D_OK, "SetTexture(0)");
    // 89 = SetFVF em d3d9.h (QI = 0).
    CHECK(Call(device, 89, {kFvf}).eax == kD3D_OK, "SetFVF");
    CHECK(Call(device, 100, {0u, vb, 0u, sizeof(FvfVertex)}).eax == kD3D_OK, "SetStreamSource");
    CHECK(Call(device, 104, {ib}).eax == kD3D_OK, "SetIndices");

    float world[16], identity[16];
    MakeIdentity(identity);
    MakeIdentity(world);
    world[12] = 10.0f;
    world[13] = 20.0f;
    world[14] = 30.0f;
    const std::uint32_t matrixAddress = kBase + 0x45000u;
    WriteBytes(matrixAddress, world, 64);
    CHECK(Call(device, 44, {256u, matrixAddress}).eax == kD3D_OK, "SetTransform(WORLD)");
    WriteBytes(matrixAddress, identity, 64);
    CHECK(Call(device, 44, {2u, matrixAddress}).eax == kD3D_OK, "SetTransform(VIEW)");
    CHECK(Call(device, 44, {3u, matrixAddress}).eax == kD3D_OK, "SetTransform(PROJECTION)");

    CHECK(Call(device, 81, {4u, 0u, 1u}).eax == kD3D_OK, "DrawPrimitive(TRIANGLELIST, 1)");
    CHECK(g_rec.hasDraw && g_rec.vertices.size() == 3, "backend recebeu 3 vertices");
    CHECK(g_rec.packet.primitiveType == 4u, "primitiva TRIANGLELIST preservada");
    CHECK(g_rec.vertices[0].x == 0.0f && g_rec.vertices[1].x == 1.0f && g_rec.vertices[2].y == 1.0f,
          "posicoes decodificadas do FVF");
    CHECK(g_rec.vertices[1].r == 0.0f && g_rec.vertices[1].g == 1.0f && g_rec.vertices[1].b == 0.0f,
          "cor diffuse ARGB decodificada");
    CHECK(g_rec.vertices[2].u == 0.0f && g_rec.vertices[2].v == 1.0f, "texcoord decodificada");
    CHECK(g_rec.mvp[12] == 10.0f && g_rec.mvp[13] == 20.0f && g_rec.mvp[14] == 30.0f,
          "World*View*Projection composta (translacao do world presente)");
    CHECK(g_rec.texture == g_rec.lastTexture, "textura do estagio 0 entregue ao backend");
    CHECK(g_rec.packet.alphaBlend == 0u && g_rec.packet.zEnable == 1u && g_rec.packet.zWrite == 1u,
          "estados default do D3D9 (blend off, z on) propagados");

    CHECK(Call(device, 82, {4u, 0u, 0u, 3u, 0u, 1u}).eax == kD3D_OK, "DrawIndexedPrimitive");
    CHECK(g_rec.indices.size() == 3 && g_rec.indices[0] == 0u && g_rec.indices[2] == 2u,
          "indices do index buffer resolvidos");

    // BaseVertexIndex = 1, minVertexIndex = 0, numVertices = 3 => indice 2 -> 3
    CHECK(Call(device, 82, {4u, 1u, 0u, 3u, 0u, 1u}).eax == kD3DERR_INVALIDCALL,
          "indice fora do intervalo apos BaseVertexIndex e recusado");

    // ---- DrawPrimitiveUP ----
    const std::uint32_t upVertices = kBase + 0x46000u;
    PushVertex(upVertices + 0u, 5.0f, 5.0f, 0.0f, 0xFFFFFFFFu, 0.5f, 0.5f);
    PushVertex(upVertices + 24u, 6.0f, 5.0f, 0.0f, 0xFFFFFFFFu, 0.5f, 0.5f);
    PushVertex(upVertices + 48u, 5.0f, 6.0f, 0.0f, 0xFFFFFFFFu, 0.5f, 0.5f);
    CHECK(Call(device, 83, {4u, 1u, upVertices, sizeof(FvfVertex)}).eax == kD3D_OK,
          "DrawPrimitiveUP");
    CHECK(g_rec.vertices.size() == 3 && g_rec.vertices[0].x == 5.0f, "UP entregue ao backend");


    // ---- shaders D3D9: criacao, bytecode, constantes e vertex declaration ----
    // Tokens montados no formato real (SM3): tipo de registrador em 28..31.
    auto DstTok = [](std::uint32_t type, std::uint32_t reg, std::uint32_t mask = 0xF) {
        return (reg & 0x7FFu) | ((mask & 0xFu) << 16) | ((type & 0xFu) << 28);
    };
    auto SrcTok = [](std::uint32_t type, std::uint32_t reg) {
        return (reg & 0x7FFu) | (0xE4u << 16) | ((type & 0xFu) << 28);
    };
    const std::uint32_t vsCode = kBase + 0x4A000u;
    const std::uint32_t vsTokens[] = {
        0xFFFE0300u,
        31u, DstTok(1u, 0u), 0u,                            // dcl_position v0
        31u, DstTok(1u, 1u), 5u,                          // dcl_texcoord0 v1
        20u, DstTok(4u, 0u), SrcTok(1u, 0u), SrcTok(2u, 0u),// m4x4 oPos, v0, c0
        1u, DstTok(6u, 0u), SrcTok(1u, 1u),                 // mov oT0, v1
        0x0000FFFFu,
    };
    WriteBytes(vsCode, vsTokens, sizeof vsTokens);
    const std::uint32_t outVs = kBase + 0x4A800u;
    CHECK(Call(device, 91, {vsCode, outVs}).eax == kD3D_OK,
          "CreateVertexShader traduz o bytecode vs_3_0");
    const std::uint32_t vs = ReadU32(outVs);
    CHECK(vs != 0, "vertex shader e um objeto COM guest");

    const std::uint32_t fnSize = kBase + 0x4A900u;
    const std::uint32_t fnData = kBase + 0x4AA00u;
    WriteU32(fnSize, 0u);
    CHECK(Call(vs, 4, {0u, fnSize}).eax == kD3D_OK,
          "VertexShader::GetFunction(NULL) devolve o tamanho");
    CHECK(ReadU32(fnSize) == sizeof vsTokens, "bytecode devolvido com o tamanho original");
    CHECK(Call(vs, 4, {fnData, fnSize}).eax == kD3D_OK, "VertexShader::GetFunction copia o bytecode");
    CHECK(ReadU32(fnData) == 0xFFFE0300u, "primeiro token do bytecode preservado");

    const std::uint32_t constAddr = kBase + 0x4AB00u;
    const std::uint32_t constRead = kBase + 0x4AC00u;
    {
        const float constants[4] = {1.0f, 2.0f, 3.0f, 4.0f};
        WriteBytes(constAddr, constants, sizeof constants);
    }
    CHECK(Call(device, 94, {0u, constAddr, 1u}).eax == kD3D_OK,
          "SetVertexShaderConstantF guarda as constantes reais");
    CHECK(Call(device, 95, {0u, constRead, 1u}).eax == kD3D_OK,
          "GetVertexShaderConstantF devolve as constantes");
    {
        float back[4] = {};
        std::memcpy(back, Win32_GuestToHost(constRead), sizeof back);
        CHECK(back[0] == 1.0f && back[3] == 4.0f, "constantes de shader preservadas no device");
    }

    CHECK(Call(device, 92, {vs}).eax == kD3D_OK, "SetVertexShader");
    const std::uint32_t outVsCur = kBase + 0x4AD00u;
    CHECK(Call(device, 93, {outVsCur}).eax == kD3D_OK && ReadU32(outVsCur) == vs,
          "GetVertexShader devolve o mesmo objeto");

    const std::uint32_t psCode = kBase + 0x4B000u;
    const std::uint32_t psTokens[] = {
        0xFFFE0300u,
        31u, DstTok(1u, 0u), 5u,                          // dcl_texcoord0 v0
        31u, DstTok(10u, 0u), 0x90000000u,                  // dcl_2d s0
        66u, DstTok(0u, 0u), SrcTok(3u, 0u), SrcTok(10u, 0u), // texld r0, t0, s0
        1u, DstTok(8u, 0u), SrcTok(0u, 0u),                 // mov oC0, r0
        0x0000FFFFu,
    };
    WriteBytes(psCode, psTokens, sizeof psTokens);
    const std::uint32_t outPs = kBase + 0x4B800u;
    CHECK(Call(device, 106, {psCode, outPs}).eax == kD3D_OK,
          "CreatePixelShader traduz o bytecode ps_3_0");
    const std::uint32_t ps = ReadU32(outPs);
    CHECK(ps != 0, "pixel shader e um objeto COM guest");
    CHECK(Call(device, 107, {ps}).eax == kD3D_OK, "SetPixelShader");

    // Bytecode com instrucao que o runtime nao sabe traduzir deve ser recusado.
    const std::uint32_t loopCode = kBase + 0x4C000u;
    const std::uint32_t loopTokens[] = {0xFFFE0300u, 27u, DstTok(0u, 0u), SrcTok(2u, 0u),
                                        0x0000FFFFu};
    WriteBytes(loopCode, loopTokens, sizeof loopTokens);
    const std::uint32_t outBad = kBase + 0x4C800u;
    WriteU32(outBad, 0xDEADBEEFu);
    CHECK(Call(device, 91, {loopCode, outBad}).eax == kD3DERR_INVALIDCALL,
          "shader com opcode nao suportado e recusado (nao ha shader aproximado)");
    CHECK(ReadU32(outBad) == 0u, "nenhum objeto devolvido quando a traducao falha");

    // Vertex declaration real (D3DVERTEXELEMENT9 + terminador).
    const std::uint32_t elemAddr = kBase + 0x4D000u;
    const std::uint8_t elements[24] = {
        0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,   // stream 0, offset 0, FLOAT3, POSITION0
        0x00, 0x00, 0x0C, 0x00, 0x02, 0x00, 0x05, 0x00,   // offset 12, FLOAT3, TEXCOORD0
        0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   // D3DDECL_END
    };
    WriteBytes(elemAddr, elements, sizeof elements);
    const std::uint32_t outDecl = kBase + 0x4D800u;
    CHECK(Call(device, 86, {elemAddr, outDecl}).eax == kD3D_OK,
          "CreateVertexDeclaration le os elementos do guest");
    const std::uint32_t decl = ReadU32(outDecl);
    CHECK(decl != 0, "vertex declaration e um objeto COM guest");
    CHECK(Call(device, 87, {decl}).eax == kD3D_OK, "SetVertexDeclaration (slot 87 de d3d9.h)");
    const std::uint32_t outDeclCur = kBase + 0x4D900u;
    CHECK(Call(device, 88, {outDeclCur}).eax == kD3D_OK && ReadU32(outDeclCur) == decl,
          "GetVertexDeclaration devolve a declaracao corrente");

    // ---- desenho pelo pipeline de shader (VS/PS traduzidos + declaracao) ----
    CHECK(Call(device, 89, {0u}).eax == kD3D_OK, "SetFVF(0) para forcar o caminho de shader");
    CHECK(Call(device, 81, {4u, 0u, 1u}).eax == kD3D_OK,
          "DrawPrimitive com vertex shader usa o pipeline de shader");
    CHECK(g_shader.programsCreated == 1, "um programa GLSL foi criado para o par VS/PS");
    CHECK(g_shader.vsGlsl.find("gl_Position") != std::string::npos,
          "GLSL do vertex shader chegou ao backend");
    CHECK(g_shader.psGlsl.find("_oC0") != std::string::npos,
          "GLSL do pixel shader chegou ao backend");
    CHECK(g_shader.attributes.size() == 2, "duas entradas do VS ligadas a declaracao");
    CHECK(!g_shader.attributes.empty() && g_shader.attributes[0].location == 0 &&
              g_shader.attributes[0].type == 2,
          "v0 ligado a POSITION0 como FLOAT3");
    CHECK(!g_shader.attributes.empty() &&
              g_shader.attributes[0].stride == sizeof(FvfVertex),
          "stride do stream aplicado ao atributo");
    CHECK(!g_shader.attributes.empty() && g_shader.attributes[1].location == 1 &&
              g_shader.attributes[1].offset == 12u,
          "v1 ligado a TEXCOORD0 no offset 12");
    CHECK(g_shader.shaderDraws == 1 && g_shader.stream0 != nullptr,
          "backend recebeu o stream cru do vertex buffer");
    CHECK(g_shader.vertexCount == 3u && g_shader.startVertex == 0u,
          "contagem de vertices do shader correta");
    CHECK(g_shader.vertexConstantsCount == 1u, "constantes do VS chegaram ao backend");
    CHECK(g_shader.textureCount >= 1u && g_shader.texture0 == g_rec.lastTexture,
          "textura do estagio 0 chegou ao programa de shader");

    CHECK(Call(device, 82, {4u, 1u, 0u, 3u, 0u, 1u}).eax == kD3D_OK,
          "DrawIndexedPrimitive com shader");
    CHECK(g_shader.indices.size() == 3 && g_shader.indices[0] == 1u,
          "BaseVertexIndex somado aos indices do draw de shader");
    CHECK(g_shader.programsCreated == 1, "programa de shader reaproveitado do cache");

    CHECK(Call(device, 92, {0u}).eax == kD3D_OK, "SetVertexShader(0)");
    CHECK(Call(device, 107, {0u}).eax == kD3D_OK, "SetPixelShader(0)");
    CHECK(Call(device, 87, {0u}).eax == kD3D_OK, "SetVertexDeclaration(0)");
    CHECK(Call(vs, 2, {}).eax == 0u, "Release do vertex shader");
    CHECK(Call(ps, 2, {}).eax == 0u, "Release do pixel shader");
    CHECK(Call(decl, 2, {}).eax == 0u, "Release da vertex declaration");

    // ---- sem FVF: recusa honesta ----
    CHECK(Call(device, 89, {0u}).eax == kD3D_OK, "SetFVF(0)");
    CHECK(Call(device, 81, {4u, 0u, 1u}).eax == kD3DERR_INVALIDCALL,
          "DrawPrimitive sem FVF e recusado (nada de desenho inventado)");

    // ---- textura: nivel inexistente e surface ----
    CHECK(Call(texture, 19, {1u, outLock, 0u}).eax == kD3DERR_NOTAVAILABLE,
          "LockRect de nivel sem armazenamento devolve D3DERR_NOTAVAILABLE");
    const std::uint32_t outSurface = kBase + 0x47000u;
    CHECK(Call(texture, 18, {0u, outSurface}).eax == kD3D_OK, "GetSurfaceLevel(0) devolve surface");
    const std::uint32_t surface = ReadU32(outSurface);
    if (surface) {
        const std::uint32_t surfLock = kBase + 0x47100u;
        CHECK(Call(surface, 6, {surfLock, 0u}).eax == kD3D_OK,
              "surface do nivel 0 tem LockRect apontando para os pixels");
        CHECK(ReadU32(surfLock + 4u) == texData, "surface compartilha a memoria da textura");
        CHECK(Call(surface, 2, {}).eax == 0u, "Release da surface");
    }

    // ---- contadores reais ----
    CHECK(Win32D3D9_DrawCalls() == 5u, "5 draw calls reais (3 FVF + 2 shader) chegaram ao backend");
    CHECK(Win32D3D9_DrawnVertices() == 15u, "15 vertices/indices desenhados");

    // ---- dispositivo destruido: textura e recursos vivos ate o Release ----
    CHECK(Call(texture, 2, {}).eax == 0u, "Release da textura do teste");
    CHECK(Call(vb, 2, {}).eax == 0u, "Release do vertex buffer");
    CHECK(Call(ib, 2, {}).eax == 0u, "Release do index buffer");

    // ---- backend sem recursos: CreateTexture/Draw recusam ----
    Win32D3D9Backend minimal = MakeBackend(false);
    Win32D3D9_RegisterBackend(&minimal);
    const std::uint32_t device2Out = kBase + 0x48000u;
    CHECK(Call(d3d9, 16, {0u, 1u, 0u, 0x50u, ppAddress, device2Out}).eax == kD3D_OK,
          "segundo dispositivo com backend minimo");
    const std::uint32_t device2 = ReadU32(device2Out);
    CHECK(Call(device2, 23, {4u, 4u, 1u, 0u, 22u, 0u, outTex}).eax == kD3DERR_NOTAVAILABLE,
          "CreateTexture sem backend de recursos devolve NOTAVAILABLE");
    CHECK(Call(device2, 81, {4u, 0u, 1u}).eax == kD3DERR_NOTAVAILABLE ||
              Call(device2, 81, {4u, 0u, 1u}).eax == kD3DERR_INVALIDCALL,
          "Draw sem backend de desenho nao devolve sucesso");
    CHECK(Call(device2, 2, {}).eax == 0u, "segundo dispositivo destruido");

    CHECK(Call(device, 2, {}).eax == 0u, "dispositivo principal destruido");
    CHECK(g_rec.devicesDestroyed == 2, "backend recebeu destroyDevice duas vezes");
    CHECK(Call(d3d9, 2, {}).eax == 0u, "IDirect3D9 liberado no fim");
    CHECK(Win32Com_LiveObjects() == 0u, "nenhum objeto COM vazado");

    std::printf("\nRESULTADO: %d PASS, %d FAIL\n", passes, failures);
    std::free(memory);
    return failures == 0 ? 0 : 1;
}
