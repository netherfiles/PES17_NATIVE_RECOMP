#pragma once
// ============================================================================
// d3d9_shader.h - Traducao real de bytecode D3D9 (vs_1_1/2_0/3_0, ps_2_0/3_0)
//                 para GLSL ES 3.2
//
// Nao ha shader artificial: o codigo que o jogo entrega a CreateVertexShader/
// CreatePixelShader e decodificado token a token e convertido em GLSL. Cada
// instrucao nao suportada e reportada com o opcode e o offset, e o resultado
// devolve ok=false - nunca um shader "aproximado" silencioso.
//
// Registradores:
//   VS  r# temp, v# input, c# const, o#/oPos/oD#/oT# output
//   PS  r# temp, v#/t# input, c# const, s# sampler, oC#/oDepth output
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace pes17::d3d9 {

// Uso de vertice declarado por DCL_* (valores de D3DDECLUSAGE).
enum class Usage : std::uint32_t {
    Position = 0, BlendWeight = 1, BlendIndices = 2, Normal = 3, PSize = 4,
    TexCoord = 5, Tangent = 6, Binormal = 7, TessFactor = 8, PositionT = 9,
    Color = 10, Fog = 11, Depth = 12, Sample = 13,
};

struct ShaderInput {
    std::uint32_t registerIndex = 0;   // v# do bytecode
    Usage usage = Usage::TexCoord;
    std::uint32_t usageIndex = 0;
};

struct ShaderTranslation {
    bool ok = false;
    std::string error;                  // motivo real quando ok == false
    std::string glsl;                   // fonte GLSL ES 3.2 quando ok
    std::uint32_t versionMajor = 0;
    std::uint32_t versionMinor = 0;
    std::uint32_t instructionCount = 0;
    std::uint32_t constantRegisters = 0; // maior c# referenciado + 1
    std::uint32_t samplerCount = 0;      // quantidade de samplers referenciados
    bool writesDepth = false;
    std::vector<ShaderInput> inputs;     // apenas VS (ordem das DCLs)
};

// `code` aponta para o bytecode guest (uint32 tokens); `tokenCount` e o numero
// de DWORDs disponiveis. `vertexShader` seleciona VS ou PS.
ShaderTranslation Translate(const std::uint32_t* code, std::uint32_t tokenCount,
                            bool vertexShader);

// Nome do opcode D3DSIO (para logs/diagnostico).
const char* OpcodeName(std::uint32_t opcode);

// Numero de DWORDs ate o token de fim (inclusive), para copiar o bytecode do
// guest. Devolve 0 se o stream estiver truncado/invalido dentro de maxTokens.
std::uint32_t BytecodeTokenCount(const std::uint32_t* code, std::uint32_t maxTokens);

}   // namespace pes17::d3d9
