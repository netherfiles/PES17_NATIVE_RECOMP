// Testes do tradutor de bytecode D3D9 -> GLSL ES 3.2 (d3d9_shader.cpp).
//
// Os tokens sao montados a mao aqui, exatamente no formato que
// CreateVertexShader/CreatePixelShader recebem do jogo, para que o teste
// valide o decodificador e nao um caminho paralelo.
#include "win32/d3d9_shader.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using pes17::d3d9::ShaderTranslation;
using pes17::d3d9::Translate;
using pes17::d3d9::BytecodeTokenCount;

static int failures = 0;
static int passes = 0;
#define CHECK(cond, msg) do { if (cond) { ++passes; std::printf("PASS: %s\n", msg); } \
    else { ++failures; std::printf("FAIL: %s\n", msg); } } while (0)

// Tipos de registrador e opcodes (d3d9types.h).
enum { T_TEMP = 0, T_INPUT = 1, T_CONST = 2, T_OUTPUT = 6, T_RASTOUT = 4, T_SAMPLER = 10,
       T_COLOROUT = 8, T_TEXTURE = 3 };
enum { OP_MOV = 1, OP_ADD = 2, OP_MUL = 5, OP_DP3 = 8, OP_DCL = 31, OP_DEF = 81,
       OP_TEXLD = 66, OP_TEXKILL = 65, OP_M4X4 = 20, OP_LOOP = 27 };

static std::uint32_t DstTok(std::uint32_t type, std::uint32_t reg, std::uint32_t mask = 0xF,
                            bool saturate = false) {
    return (reg & 0x7FFu) | ((mask & 0xFu) << 16) | (saturate ? 0x00100000u : 0u) |
           ((type & 0xFu) << 28);
}
static std::uint32_t SrcTok(std::uint32_t type, std::uint32_t reg, std::uint32_t swizzle = 0xE4,
                            std::uint32_t mod = 0) {
    return (reg & 0x7FFu) | ((swizzle & 0xFFu) << 16) | ((mod & 0xFu) << 24) |
           ((type & 0xFu) << 28);
}
static std::uint32_t DclTok(std::uint32_t usage, std::uint32_t usageIndex) {
    return (usage & 0xFu) | ((usageIndex & 0xFu) << 16);
}

static bool Contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

int main() {
    // ---------------------------------------------------------------
    // 1) Vertex shader 3_0 com posicao transformada por matriz
    // ---------------------------------------------------------------
    {
        std::vector<std::uint32_t> code = {
            0xFFFE0300u,
            OP_DCL, DstTok(T_INPUT, 0), DclTok(0, 0),                      // dcl_position v0
            OP_DCL, DstTok(T_INPUT, 1), DclTok(5, 0),                      // dcl_texcoord0 v1
            OP_M4X4, DstTok(T_RASTOUT, 0), SrcTok(T_INPUT, 0), SrcTok(T_CONST, 0),  // m4x4 oPos
            OP_MOV, DstTok(T_OUTPUT, 0), SrcTok(T_INPUT, 1),               // mov oT0, v1
            0x0000FFFFu,
        };
        const ShaderTranslation t = Translate(code.data(), code.size(), true);
        CHECK(t.ok, "vs_3_0: traducao concluida");
        CHECK(t.versionMajor == 3 && t.versionMinor == 0, "vs_3_0: versao lida do bytecode");
        CHECK(Contains(t.glsl, "gl_Position ="), "vs_3_0: oPos vira gl_Position");
        CHECK(Contains(t.glsl, "dot("), "vs_3_0: m4x4 usa produto escalar com as constantes");
        CHECK(Contains(t.glsl, "layout(location = 0) in vec4 _v0"), "vs_3_0: v0 declarado como atributo 0");
        CHECK(Contains(t.glsl, "layout(location = 1) in vec4 _v1"), "vs_3_0: v1 declarado como atributo 1");
        CHECK(Contains(t.glsl, "// POSITION0"), "vs_3_0: semantica POSITION refletida");
        CHECK(Contains(t.glsl, "// TEXCOORD0"), "vs_3_0: semantica TEXCOORD0 refletida");
        CHECK(t.inputs.size() == 2, "vs_3_0: duas entradas refletidas");
        CHECK(t.constantRegisters >= 4, "vs_3_0: matriz c0..c3 contabilizada");
        CHECK(Contains(t.glsl, "uniform vec4 _c["), "vs_3_0: constantes em uniform vec4");
        CHECK(t.instructionCount == 4, "vs_3_0: duas dcl + m4x4 + mov contabilizadas");
        CHECK(BytecodeTokenCount(code.data(), code.size()) == code.size(),
              "BytecodeTokenCount devolve o tamanho exato ate o END");
    }

    // ---------------------------------------------------------------
    // 2) Pixel shader 3_0 com textura e constante
    // ---------------------------------------------------------------
    {
        std::vector<std::uint32_t> code = {
            0xFFFE0300u,
            OP_DCL, DstTok(T_INPUT, 0), DclTok(5, 0),                 // dcl_texcoord0 v0
            OP_DCL, DstTok(T_SAMPLER, 0), 0x90000000u,                // dcl_2d s0
            OP_TEXLD, DstTok(T_TEMP, 0), SrcTok(T_TEXTURE, 0), SrcTok(T_SAMPLER, 0),
            OP_MUL, DstTok(T_TEMP, 0), SrcTok(T_TEMP, 0), SrcTok(T_CONST, 1),
            OP_MOV, DstTok(T_COLOROUT, 0), SrcTok(T_TEMP, 0),
            0x0000FFFFu,
        };
        const ShaderTranslation t = Translate(code.data(), code.size(), false);
        CHECK(t.ok, "ps_3_0: traducao concluida");
        CHECK(Contains(t.glsl, "uniform sampler2D _s0"), "ps_3_0: sampler s0 declarado");
        CHECK(Contains(t.glsl, "texture(_s0,"), "ps_3_0: texld vira texture()");
        CHECK(Contains(t.glsl, "layout(location = 0) out vec4 _oC0"), "ps_3_0: oC0 vira a saida de cor");
        CHECK(t.samplerCount == 1, "ps_3_0: um sampler usado");
        CHECK(Contains(t.glsl, "_pc[1]"), "ps_3_0: constante c1 referenciada");
    }

    // ---------------------------------------------------------------
    // 3) DEF vira literal (nao se escreve em uniform)
    // ---------------------------------------------------------------
    {
        const float values[4] = {1.0f, 2.0f, 3.0f, 4.0f};
        std::vector<std::uint32_t> code = {0xFFFE0200u, OP_DEF, DstTok(T_CONST, 5)};
        for (float v : values) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &v, 4);
            code.push_back(bits);
        }
        code.push_back(OP_MOV);
        code.push_back(DstTok(T_RASTOUT, 0));
        code.push_back(SrcTok(T_CONST, 5));
        code.push_back(0x0000FFFFu);
        const ShaderTranslation t = Translate(code.data(), code.size(), true);
        CHECK(t.ok, "def: shader com DEF traduzido");
        CHECK(Contains(t.glsl, "vec4(1, 2, 3, 4)"), "def: valores literais preservados");
        CHECK(!Contains(t.glsl, "_c[5] ="), "def: nenhuma escrita em uniform");
    }

    // ---------------------------------------------------------------
    // 4) Modificadores de origem e saturate no destino
    // ---------------------------------------------------------------
    {
        std::vector<std::uint32_t> code = {
            0xFFFE0200u,
            OP_MOV, DstTok(T_INPUT, 0), DstTok(T_INPUT, 0),  // irrelevante: sera sobrescrito
            0x0000FFFFu,
        };
        code.clear();
        code.push_back(0xFFFE0200u);
        code.push_back(OP_ADD);
        code.push_back(DstTok(T_RASTOUT, 0, 0x7, /*saturate=*/true));   // oPos.xyz, saturate
        code.push_back(SrcTok(T_INPUT, 0, 0xE4, /*mod=*/1));            // -v0
        code.push_back(SrcTok(T_CONST, 0));
        code.push_back(0x0000FFFFu);
        const ShaderTranslation t = Translate(code.data(), code.size(), true);
        CHECK(t.ok, "modificadores: shader traduzido");
        CHECK(Contains(t.glsl, "clamp("), "modificadores: saturate aplicado");
        CHECK(Contains(t.glsl, "-("), "modificadores: negacao de origem aplicada");
        CHECK(Contains(t.glsl, "gl_Position.xyz"), "modificadores: mascara de escrita respeitada");
    }

    // ---------------------------------------------------------------
    // 5) texkill e dp3
    // ---------------------------------------------------------------
    {
        std::vector<std::uint32_t> code = {
            0xFFFE0200u,
            OP_DP3, DstTok(T_TEMP, 1), SrcTok(T_INPUT, 0), SrcTok(T_INPUT, 1),
            OP_TEXKILL, SrcTok(T_TEMP, 1),
            OP_MOV, DstTok(T_COLOROUT, 0), SrcTok(T_TEMP, 1),
            0x0000FFFFu,
        };
        const ShaderTranslation t = Translate(code.data(), code.size(), false);
        CHECK(t.ok, "ps_2_0: dp3 + texkill traduzidos");
        CHECK(Contains(t.glsl, "discard"), "ps_2_0: texkill vira discard");
        CHECK(Contains(t.glsl, ".xyz"), "ps_2_0: dp3 usa apenas xyz");
    }

    // ---------------------------------------------------------------
    // 6) Recusas honestas
    // ---------------------------------------------------------------
    {
        std::vector<std::uint32_t> loopCode = {0xFFFE0300u, OP_LOOP,
                                               DstTok(T_TEMP, 0), SrcTok(T_CONST, 0), 0x0000FFFFu};
        const ShaderTranslation t = Translate(loopCode.data(), loopCode.size(), true);
        CHECK(!t.ok && t.error.find("loop") != std::string::npos,
              "recusa: laco dinamico reportado com o nome do opcode");

        std::vector<std::uint32_t> badVersion = {0x12345678u, 0x0000FFFFu};
        const ShaderTranslation v = Translate(badVersion.data(), badVersion.size(), true);
        CHECK(!v.ok && v.error.find("versao") != std::string::npos,
              "recusa: versao de shader invalida reportada");

        std::vector<std::uint32_t> ps11 = {0xFFFE0101u, 0x0000FFFFu};
        const ShaderTranslation p = Translate(ps11.data(), ps11.size(), false);
        CHECK(!p.ok && p.error.find("ps_1_x") != std::string::npos,
              "recusa: pixel shader 1.x nao e traduzido como se fosse 2/3");

        std::vector<std::uint32_t> noEnd = {0xFFFE0300u, OP_MOV, DstTok(T_RASTOUT, 0),
                                            SrcTok(T_INPUT, 0)};
        const ShaderTranslation n = Translate(noEnd.data(), noEnd.size(), true);
        CHECK(!n.ok, "recusa: bytecode sem token de fim");

        std::vector<std::uint32_t> truncated = {0xFFFE0300u, OP_M4X4, DstTok(T_RASTOUT, 0)};
        const ShaderTranslation tr = Translate(truncated.data(), truncated.size(), true);
        CHECK(!tr.ok && tr.error.find("truncada") != std::string::npos,
              "recusa: instrucao truncada detectada");

        CHECK(BytecodeTokenCount(truncated.data(), truncated.size()) == 0,
              "BytecodeTokenCount rejeita stream truncado");
        CHECK(pes17::d3d9::OpcodeName(OP_DP3) != nullptr &&
                  std::strcmp(pes17::d3d9::OpcodeName(OP_DP3), "dp3") == 0,
              "OpcodeName identifica dp3");
    }

    std::printf("\nRESULTADO: %d PASS, %d FAIL\n", passes, failures);
    return failures ? 1 : 0;
}
