// ============================================================================
// d3d9_shader.cpp - Decodificador de bytecode D3D9 + gerador de GLSL ES 3.2
//
// Formato dos tokens (d3d9types.h):
//   versao  : (tok & 0xFFFF0000) == 0xFFFE0000, major=(tok>>8)&0xFF, minor=tok&0xFF
//   fim     : 0x0000FFFF
//   coment. : 0x0000FFFE + tamanho em DWORDs + payload (ignorado)
//   instrucao: opcode=tok&0xFFFF
//   param dst: reg= tok&0x7FF, tipo=(tok>>28)&0x7, mascara=(tok>>16)&0xF,
//              mod=(tok>>20)&0xF (1 = saturate)
//   param src: reg= tok&0x7FF, tipo=(tok>>28)&0x7, swizzle=(tok>>16)&0xFF,
//              mod=(tok>>24)&0xF, relativo=tok&0x2000
// ============================================================================
#include "d3d9_shader.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pes17::d3d9 {
namespace {

// Tipos de registrador (D3DSPR_*).
enum RegType : std::uint32_t {
    kTemp = 0, kInput = 1, kConst = 2, kAddr = 3,
    kRastOut = 4, kAttrOut = 5, kTexCrdOut = 6, kOutput = 6,
    kConstInt = 7, kColorOut = 8, kDepthOut = 9, kSampler = 10,
};

// Opcodes (D3DSIO_*).
enum Opcode : std::uint32_t {
    kOpNop = 0, kOpMov = 1, kOpAdd = 2, kOpSub = 3, kOpMad = 4, kOpMul = 5,
    kOpRcp = 6, kOpRsq = 7, kOpDp3 = 8, kOpDp4 = 9, kOpMin = 10, kOpMax = 11,
    kOpSlt = 12, kOpSge = 13, kOpExp = 14, kOpLog = 15, kOpLit = 16, kOpDst = 17,
    kOpLrp = 18, kOpFrc = 19, kOpM4x4 = 20, kOpM4x3 = 21, kOpM3x4 = 22,
    kOpM3x3 = 23, kOpM3x2 = 24, kOpCall = 25, kOpCallnz = 26, kOpLoop = 27,
    kOpRet = 28, kOpEndloop = 29, kOpLabel = 30, kOpDcl = 31, kOpPow = 32,
    kOpCrs = 33, kOpSgn = 34, kOpAbs = 35, kOpNrm = 36, kOpSincos = 37,
    kOpRep = 38, kOpEndrep = 39, kOpIf = 40, kOpIfc = 41, kOpElse = 42,
    kOpEndif = 43, kOpBreak = 44, kOpBreakc = 45, kOpMova = 46, kOpDefb = 47,
    kOpDefi = 48, kOpTexcoord = 64, kOpTexkill = 65, kOpTex = 66, kOpTexbem = 67,
    kOpTexreg2ar = 68, kOpTexreg2gb = 69, kOpTexm3x2pad = 70,
    kOpTexm3x2tex = 71, kOpTexm3x3pad = 72, kOpTexm3x3tex = 73,
    kOpTexm3x3spec = 74, kOpTexm3x3vspec = 75, kOpExpp = 76, kOpLogp = 77,
    kOpCnd = 78, kOpDef = 81, kOpTexreg2rgb = 82, kOpTexdp3tex = 83,
    kOpTexm3x2depth = 84, kOpTexdp3 = 85, kOpTexm3x3 = 86, kOpTexdepth = 87,
    kOpCmp = 88, kOpBem = 89, kOpDp2add = 90, kOpDsx = 91, kOpDsy = 92,
    kOpTexldd = 93, kOpSetp = 94, kOpTexldl = 95, kOpBreakp = 96,
    kOpPhase = 0xFFFD,
};

struct Param {
    std::uint32_t regType = 0;
    std::uint32_t reg = 0;
    std::uint32_t swizzle = 0xE4;   // xyzw
    std::uint32_t mask = 0xF;       // xyzw
    std::uint32_t srcMod = 0;
    bool saturate = false;
    bool relative = false;
    std::uint32_t usage = 0;        // DCL
    std::uint32_t usageIndex = 0;   // DCL
};

struct OpInfo {
    std::uint32_t opcode;
    const char* name;
    int params;         // quantidade de tokens de parametro
    bool dstFirst;      // o primeiro parametro e destino
    bool supported;
    const char* whyNot; // motivo quando supported == false
};

const OpInfo kOps[] = {
    {kOpNop, "nop", 0, false, true, nullptr},
    {kOpMov, "mov", 1, false, true, nullptr},
    {kOpAdd, "add", 2, false, true, nullptr},
    {kOpSub, "sub", 2, false, true, nullptr},
    {kOpMad, "mad", 3, false, true, nullptr},
    {kOpMul, "mul", 2, false, true, nullptr},
    {kOpRcp, "rcp", 1, false, true, nullptr},
    {kOpRsq, "rsq", 1, false, true, nullptr},
    {kOpDp3, "dp3", 2, false, true, nullptr},
    {kOpDp4, "dp4", 2, false, true, nullptr},
    {kOpMin, "min", 2, false, true, nullptr},
    {kOpMax, "max", 2, false, true, nullptr},
    {kOpSlt, "slt", 2, false, true, nullptr},
    {kOpSge, "sge", 2, false, true, nullptr},
    {kOpExp, "exp", 1, false, true, nullptr},
    {kOpLog, "log", 1, false, true, nullptr},
    {kOpLit, "lit", 1, false, true, nullptr},
    {kOpDst, "dst", 2, false, true, nullptr},
    {kOpLrp, "lrp", 3, false, true, nullptr},
    {kOpFrc, "frc", 1, false, true, nullptr},
    {kOpM4x4, "m4x4", 2, false, true, nullptr},
    {kOpM4x3, "m4x3", 2, false, true, nullptr},
    {kOpM3x4, "m3x4", 2, false, true, nullptr},
    {kOpM3x3, "m3x3", 2, false, true, nullptr},
    {kOpM3x2, "m3x2", 2, false, true, nullptr},
    {kOpPow, "pow", 2, false, true, nullptr},
    {kOpCrs, "crs", 2, false, true, nullptr},
    {kOpSgn, "sgn", 3, false, true, nullptr},
    {kOpAbs, "abs", 1, false, true, nullptr},
    {kOpNrm, "nrm", 1, false, true, nullptr},
    {kOpExpp, "expp", 1, false, true, nullptr},
    {kOpLogp, "logp", 1, false, true, nullptr},
    {kOpCnd, "cnd", 3, false, true, nullptr},
    {kOpCmp, "cmp", 3, false, true, nullptr},
    {kOpDp2add, "dp2add", 3, false, true, nullptr},
    {kOpDsx, "dsx", 1, false, true, nullptr},
    {kOpDsy, "dsy", 1, false, true, nullptr},
    {kOpTexkill, "texkill", 1, false, true, nullptr},
    {kOpTex, "tex", 2, false, true, nullptr},
    {kOpTexldd, "texldd", 4, false, true, nullptr},
    {kOpTexldl, "texldl", 2, false, true, nullptr},
    {kOpDcl, "dcl", 2, false, true, nullptr},
    {kOpDef, "def", 5, false, true, nullptr},
    {kOpDefi, "defi", 5, false, true, nullptr},
    {kOpDefb, "defb", 2, false, true, nullptr},
    {kOpMova, "mova", 1, false, false, "endereco relativo (a0) nao suportado"},
    {kOpLoop, "loop", 2, false, false, "laco dinamico nao suportado"},
    {kOpEndloop, "endloop", 0, false, false, "laco dinamico nao suportado"},
    {kOpRep, "rep", 1, false, false, "laco dinamico nao suportado"},
    {kOpEndrep, "endrep", 0, false, false, "laco dinamico nao suportado"},
    {kOpIf, "if", 1, false, false, "fluxo condicional nao suportado"},
    {kOpIfc, "ifc", 2, false, false, "fluxo condicional nao suportado"},
    {kOpElse, "else", 0, false, false, "fluxo condicional nao suportado"},
    {kOpEndif, "endif", 0, false, false, "fluxo condicional nao suportado"},
    {kOpBreak, "break", 0, false, false, "fluxo condicional nao suportado"},
    {kOpBreakc, "breakc", 2, false, false, "fluxo condicional nao suportado"},
    {kOpBreakp, "breakp", 2, false, false, "fluxo condicional nao suportado"},
    {kOpCall, "call", 1, false, false, "subrotina nao suportada"},
    {kOpCallnz, "callnz", 2, false, false, "subrotina nao suportada"},
    {kOpRet, "ret", 0, false, false, "subrotina nao suportada"},
    {kOpLabel, "label", 1, false, false, "subrotina nao suportada"},
    {kOpSincos, "sincos", 3, false, false, "sincos com mapeamento de register nao suportado"},
    {kOpTexcoord, "texcoord", 1, false, false, "ps_1_x nao suportado"},
    {kOpTexbem, "texbem", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexreg2ar, "texreg2ar", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexreg2gb, "texreg2gb", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x2pad, "texm3x2pad", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x2tex, "texm3x2tex", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x3pad, "texm3x3pad", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x3tex, "texm3x3tex", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x3spec, "texm3x3spec", 3, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x3vspec, "texm3x3vspec", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexreg2rgb, "texreg2rgb", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexdp3tex, "texdp3tex", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x2depth, "texm3x2depth", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexdp3, "texdp3", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexm3x3, "texm3x3", 2, false, false, "ps_1_x nao suportado"},
    {kOpTexdepth, "texdepth", 1, false, false, "ps_1_x nao suportado"},
    {kOpBem, "bem", 2, false, false, "ps_1_x nao suportado"},
    {kOpPhase, "phase", 0, false, false, "ps_1_x nao suportado"},
};

const OpInfo* FindOp(std::uint32_t opcode) {
    for (const auto& info : kOps)
        if (info.opcode == opcode) return &info;
    return nullptr;
}

// Numero de tokens de parametro por instrucao. Em kOps o campo `params` conta
// apenas as ORIGENS; o destino (quando existe) entra como token extra.
struct Sig { int params; bool hasDst; };
bool SignatureOf(const OpInfo& info, std::uint32_t opcode, Sig* out) {
    switch (opcode) {
        case kOpTexkill: out->params = 1; out->hasDst = false; return true;   // src apenas
        case kOpDcl: out->params = 2; out->hasDst = true; return true;        // uso + registrador
        case kOpDef: out->params = 5; out->hasDst = true; return true;        // dst + 4 floats
        case kOpDefi: out->params = 5; out->hasDst = true; return true;
        case kOpDefb: out->params = 2; out->hasDst = true; return true;
        default:
            out->params = info.params + (info.params > 0 ? 1 : 0);
            out->hasDst = info.params > 0;
            return true;
    }
}

std::uint32_t DecodeParam(std::uint32_t tok, Param* p) {
    p->reg = tok & 0x7FFu;
    // O campo de tipo ocupa 4 bits (28..31): 0..7 sao os tipos classicos e
    // 8..10 (COLOROUT/DEPTHOUT/SAMPLER) so cabem com 4 bits, como no bytecode
    // real de ps_2_0/ps_3_0.
    p->regType = (tok >> 28) & 0xFu;
    p->swizzle = (tok >> 16) & 0xFFu;
    p->mask = (tok >> 16) & 0xFu;
    p->srcMod = (tok >> 24) & 0xFu;
    p->saturate = (tok & 0x00100000u) != 0;
    p->relative = (tok & 0x00002000u) != 0;
    return tok;
}

const char* kSwizzleChars = "xyzw";

std::string SwizzleText(std::uint32_t swizzle) {
    std::string s;
    for (int i = 0; i < 4; ++i) s += kSwizzleChars[(swizzle >> (2 * i)) & 3u];
    return s;
}

std::string MaskText(std::uint32_t mask) {
    std::string s;
    for (int i = 0; i < 4; ++i)
        if (mask & (1u << i)) s += kSwizzleChars[i];
    return s.empty() ? "x" : s;
}

const char* SemanticName(std::uint32_t usage) {
    switch (usage) {
        case 0: return "POSITION";
        case 1: return "BLENDWEIGHT";
        case 2: return "BLENDINDICES";
        case 3: return "NORMAL";
        case 4: return "PSIZE";
        case 5: return "TEXCOORD";
        case 6: return "TANGENT";
        case 7: return "BINORMAL";
        case 8: return "TESSFACTOR";
        case 9: return "POSITIONT";
        case 10: return "COLOR";
        case 11: return "FOG";
        case 12: return "DEPTH";
        case 13: return "SAMPLE";
        default: return "TEXCOORD";
    }
}

// Registrador em GLSL. `vertexShader` decide entre v#/o#/oT# do VS e
// t#/v#/oC# do PS.
std::string RegisterName(const Param& p, bool vertexShader, std::string* extraDecl) {
    switch (p.regType) {
        case kTemp: return "_r" + std::to_string(p.reg);
        case kInput: return "_v" + std::to_string(p.reg);
        case kConst:
            // VS e PS tem arrays de constantes separados; nomes distintos evitam
            // conflito de link entre estagios (uniform com mesmo nome e tipos
            // diferentes).
            return std::string(vertexShader ? "_c[" : "_pc[") + std::to_string(p.reg) + "]";
        case kAddr:   // ADDR no VS, TEXTURE (t#) no PS
            if (!vertexShader) return "_t" + std::to_string(p.reg);
            return "_unk";
        case kConstInt: return "_ci[" + std::to_string(p.reg) + "]";
        case kSampler: return "_s" + std::to_string(p.reg);
        case kRastOut:
            if (vertexShader) {
                if (p.reg == 0) return "gl_Position";
                if (p.reg == 1) return "_oFog";
                return "_oPts";
            }
            return "_unk";
        case kOutput:   // OUTPUT (vs_3_0) e TEXCRDOUT (vs_2_0) sao o mesmo tipo 6
            // VS escreve _t#, PS le _t#: o mesmo nome garante o link entre os
            // dois estagios exatamente como v#/o# do D3D se correspondem.
            if (vertexShader) {
                if (p.reg == 0) return "gl_Position";
                return "_t" + std::to_string(p.reg);
            }
            return "_t" + std::to_string(p.reg);
        case kColorOut:
            if (!vertexShader) { (void)extraDecl; return "_oC" + std::to_string(p.reg); }
            return "_unk";
        case kDepthOut:
            return "gl_FragDepth";
        default:
            return "_unk";
    }
}

// Expressao GLSL (vec4) de um parametro de origem. `literal` traz as
// constantes definidas por DEF c# (nao podem ser escritas numa uniform).
std::string SrcExpr(const Param& p, bool vertexShader, std::string* error,
                    const std::vector<std::string>* literal) {
    if (p.relative) {
        *error = "endereco relativo em c#/a0 nao suportado";
        return "vec4(0.0)";
    }
    std::string name = RegisterName(p, vertexShader, nullptr);
    if (name == "_unk") {
        *error = "registrador de origem nao suportado (tipo " + std::to_string(p.regType) + ")";
        return "vec4(0.0)";
    }
    if (p.regType == kConst && literal && p.reg < literal->size() && !(*literal)[p.reg].empty())
        name = "(" + (*literal)[p.reg] + ")";
    std::string value = name + "." + SwizzleText(p.swizzle);
    switch (p.srcMod) {
        case 0: break;
        case 1: value = "-(" + value + ")"; break;
        case 2: value = "((" + value + ") - vec4(0.5))"; break;
        case 3: value = "-(((" + value + ") - vec4(0.5)))"; break;
        case 4: value = "((" + value + ") * vec4(2.0) - vec4(1.0))"; break;
        case 5: value = "-(((" + value + ") * vec4(2.0) - vec4(1.0)))"; break;
        case 6: value = "(vec4(1.0) - (" + value + "))"; break;
        case 7: value = "((" + value + ") * vec4(2.0))"; break;
        case 8: value = "-(((" + value + ") * vec4(2.0)))"; break;
        case 11: value = "abs(" + value + ")"; break;
        case 12: value = "-abs(" + value + ")"; break;
        case 13: value = "(vec4(1.0) - (" + value + "))"; break;
        default:
            *error = "srcMod " + std::to_string(p.srcMod) + " nao suportado";
            return "vec4(0.0)";
    }
    return "vec4(" + value + ")";
}

// Atribuicao com mascara de escrita + saturate.
std::string DstAssign(const Param& dst, const std::string& value, bool vertexShader,
                      std::string* error) {
    if (dst.relative) {
        *error = "escrita em registrador relativo nao suportada";
        return "";
    }
    std::string name = RegisterName(dst, vertexShader, nullptr);
    if (name == "_unk") {
        *error = "registrador de destino nao suportado (tipo " + std::to_string(dst.regType) + ")";
        return "";
    }
    std::string rhs = "(" + value + ")";
    if (dst.saturate) rhs = "clamp(" + rhs + ", vec4(0.0), vec4(1.0))";
    const std::string mask = MaskText(dst.mask);
    if (mask.size() == 4) return name + " = " + rhs + ";";
    return name + "." + mask + " = " + rhs + "." + mask + ";";
}

struct Emitter {
    ShaderTranslation* out = nullptr;
    bool vertexShader = true;
    std::vector<std::string> constLiteral = std::vector<std::string>(256);
    std::uint32_t maxConst = 0;
    bool wrotePosition = false;
    std::uint32_t maxSampler = 0;
    bool anySampler = false;
    std::string error;

    bool Fail(const std::string& message) {
        if (out->error.empty()) out->error = message;
        return false;
    }

    bool NoteDst(const Param& dst) {
        if (dst.regType == kConst) maxConst = std::max(maxConst, dst.reg + 1);
        if (dst.regType == kRastOut && dst.reg == 0) wrotePosition = true;
        if (dst.regType == kOutput && dst.reg == 0 && vertexShader) wrotePosition = true;
        return true;
    }

    bool NoteSrc(const Param& src) {
        if (src.regType == kConst && !src.relative)
            maxConst = std::max(maxConst, src.reg + 1);
        if (src.regType == kSampler && !vertexShader) {
            anySampler = true;
            maxSampler = std::max(maxSampler, src.reg);
        }
        return true;
    }
};

std::string Mul(const char* op, const std::string& a, const std::string& b) {
    return std::string("vec4(") + a + " " + op + " " + b + ")";
}

}   // namespace

const char* OpcodeName(std::uint32_t opcode) {
    const OpInfo* info = FindOp(opcode);
    return info ? info->name : "desconhecido";
}

std::uint32_t BytecodeTokenCount(const std::uint32_t* code, std::uint32_t maxTokens) {
    if (!code || maxTokens < 2) return 0;
    if ((code[0] & 0xFFFF0000u) != 0xFFFE0000u) return 0;
    std::uint32_t index = 1;
    while (index < maxTokens) {
        const std::uint32_t token = code[index];
        if (token == 0x0000FFFFu) return index + 1;
        if (token == 0x0000FFFEu) {
            if (index + 1 >= maxTokens) return 0;
            const std::uint32_t size = code[index + 1];
            if (index + 2u + size > maxTokens) return 0;
            index += 2u + size;
            continue;
        }
        const OpInfo* info = FindOp(token & 0xFFFFu);
        if (!info) return 0;
        Sig sig{};
        SignatureOf(*info, token & 0xFFFFu, &sig);
        index += 1u + static_cast<std::uint32_t>(sig.params);
    }
    return 0;
}

ShaderTranslation Translate(const std::uint32_t* code, std::uint32_t tokenCount,
                            bool vertexShader) {
    ShaderTranslation result;
    if (!code || tokenCount < 2) {
        result.error = "bytecode vazio";
        return result;
    }
    const std::uint32_t version = code[0];
    if ((version & 0xFFFF0000u) != 0xFFFE0000u) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "versao de shader invalida: 0x%08X", version);
        result.error = buf;
        return result;
    }
    result.versionMajor = (version >> 8) & 0xFFu;
    result.versionMinor = version & 0xFFu;
    if (!vertexShader && result.versionMajor < 2) {
        result.error = "pixel shader ps_1_x nao suportado (opcodes diferentes)";
        return result;
    }
    if (result.versionMajor > 3) {
        result.error = "versao de shader acima de 3_0 nao suportada";
        return result;
    }
    if (vertexShader && result.versionMajor == 0) {
        result.error = "vertex shader sem versao valida";
        return result;
    }

    Emitter emit;
    emit.out = &result;
    emit.vertexShader = vertexShader;

    std::vector<std::string> body;
    std::vector<ShaderInput> inputs;
    std::vector<std::uint32_t> declaredSamplers;
    std::vector<std::uint32_t> declaredOutputs;
    std::vector<std::uint32_t> declaredColorOuts;
    std::uint32_t index = 1;
    bool sawEnd = false;

    while (index < tokenCount) {
        const std::uint32_t token = code[index];
        if (token == 0x0000FFFFu) { sawEnd = true; ++index; break; }
        if (token == 0x0000FFFEu) {   // comentario: tamanho + payload
            if (index + 1 >= tokenCount) { result.error = "comentario truncado"; return result; }
            const std::uint32_t size = code[index + 1];
            if (index + 2 + size > tokenCount) { result.error = "comentario fora do bytecode"; return result; }
            index += 2 + size;
            continue;
        }
        const std::uint32_t opcode = token & 0xFFFFu;
        const OpInfo* info = FindOp(opcode);
        if (!info) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "opcode 0x%04X desconhecido no token %u", opcode,
                          index);
            result.error = buf;
            return result;
        }
        if (!info->supported) {
            char buf[160];
            std::snprintf(buf, sizeof buf, "opcode %s nao suportado (%s) no token %u",
                          info->name, info->whyNot, index);
            result.error = buf;
            return result;
        }
        Sig sig{};
        SignatureOf(*info, opcode, &sig);
        if (index + 1u + static_cast<std::uint32_t>(sig.params) > tokenCount) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "instrucao %s truncada no token %u", info->name, index);
            result.error = buf;
            return result;
        }
        const std::uint32_t* args = code + index + 1;

        Param dst{};
        Param src[4]{};
        if (sig.hasDst) DecodeParam(args[0], &dst);
        const int firstSrc = sig.hasDst ? 1 : 0;
        for (int i = firstSrc; i < sig.params; ++i) DecodeParam(args[i], &src[i - firstSrc]);
        const int srcCount = sig.params - firstSrc;

        ++result.instructionCount;
        std::string stmt;
        std::string err;

        if (opcode == kOpDcl) {
            // Ordem real do bytecode: DCL <registrador> <token de declaracao>.
            // (args[0] = destino, args[1] = uso/indice ou tipo de textura.)
            const std::uint32_t usageToken = args[1];
            Param reg{};
            DecodeParam(args[0], &reg);
            if (vertexShader) {
                if (reg.regType != kInput) {
                    char buf[128];
                    std::snprintf(buf, sizeof buf, "dcl em registrador nao-input (tipo %u)",
                                  reg.regType);
                    result.error = buf;
                    return result;
                }
                ShaderInput input;
                input.registerIndex = reg.reg;
                input.usage = static_cast<Usage>(usageToken & 0xFu);
                input.usageIndex = (usageToken >> 16) & 0xFu;
                if (inputs.size() < 16) inputs.push_back(input);
                index += 1 + sig.params;
                continue;
            }
            // PS: dcl em sampler (dcl_2d s0) nao gera codigo.
            if (reg.regType == kSampler) {
                declaredSamplers.push_back(reg.reg);
                index += 1 + sig.params;
                continue;
            }
            if (reg.regType == kInput) {
                index += 1 + sig.params;
                continue;
            }
            char buf[128];
            std::snprintf(buf, sizeof buf, "dcl de pixel shader nao suportado (tipo %u)",
                          reg.regType);
            result.error = buf;
            return result;
        }

        if (opcode == kOpDef || opcode == kOpDefi || opcode == kOpDefb) {
            // Constantes literais: DEF c#, v0, v1, v2, v3
            const std::uint32_t reg32 = args[0];
            Param def{};
            DecodeParam(reg32, &def);
            if (def.regType != kConst) {
                result.error = "def fora de registrador de constante";
                return result;
            }
            char value[192];
            if (opcode == kOpDef) {
                float f[4];
                std::memcpy(f, args + 1, sizeof f);
                std::snprintf(value, sizeof value, "vec4(%.9g, %.9g, %.9g, %.9g)", f[0], f[1],
                              f[2], f[3]);
            } else if (opcode == kOpDefi) {
                std::snprintf(value, sizeof value, "vec4(%.9g, %.9g, %.9g, %.9g)",
                              static_cast<float>(static_cast<std::int32_t>(args[1])),
                              static_cast<float>(static_cast<std::int32_t>(args[2])),
                              static_cast<float>(static_cast<std::int32_t>(args[3])),
                              static_cast<float>(static_cast<std::int32_t>(args[4])));
            } else {
                std::snprintf(value, sizeof value, "vec4(%.1f)", args[1] ? 1.0 : 0.0);
            }
            Param dstDef{};
            dstDef.regType = kTemp;   // DEF e constante imutavel: vira literal inline
            (void)dstDef;
            emit.constLiteral[def.reg] = value;
            emit.maxConst = std::max(emit.maxConst, def.reg + 1);
            index += 1 + sig.params;
            continue;
        }

        if (sig.hasDst) emit.NoteDst(dst);
        for (int i = 0; i < srcCount; ++i) emit.NoteSrc(src[i]);

        if (sig.hasDst) {
            if (dst.regType == kTemp) {
                // ok
            } else if (dst.regType == kOutput || dst.regType == kRastOut ||
                       dst.regType == kTexCrdOut || dst.regType == kColorOut ||
                       dst.regType == kDepthOut) {
                if (dst.regType == kColorOut && !vertexShader)
                    declaredColorOuts.push_back(dst.reg);
                else if (dst.regType == kDepthOut)
                    result.writesDepth = true;
                else
                    declaredOutputs.push_back(dst.reg);
            } else if (dst.regType != kConst) {
                char buf[128];
                std::snprintf(buf, sizeof buf, "destino %s em registrador tipo %u nao suportado",
                              info->name, dst.regType);
                result.error = buf;
                return result;
            }
        }

        auto S = [&](int i) { return SrcExpr(src[i], vertexShader, &err, &emit.constLiteral); };

        switch (opcode) {
            case kOpNop: stmt = "  // nop"; break;
            case kOpMov: stmt = "  " + DstAssign(dst, S(0), vertexShader, &err); break;
            case kOpAdd: stmt = "  " + DstAssign(dst, Mul("+", S(0), S(1)), vertexShader, &err); break;
            case kOpSub: stmt = "  " + DstAssign(dst, Mul("-", S(0), S(1)), vertexShader, &err); break;
            case kOpMul: stmt = "  " + DstAssign(dst, Mul("*", S(0), S(1)), vertexShader, &err); break;
            case kOpMad:
                stmt = "  " + DstAssign(dst, "(" + S(0) + " * " + S(1) + " + " + S(2) + ")",
                                        vertexShader, &err);
                break;
            case kOpMin: stmt = "  " + DstAssign(dst, "min(" + S(0) + ", " + S(1) + ")", vertexShader, &err); break;
            case kOpMax: stmt = "  " + DstAssign(dst, "max(" + S(0) + ", " + S(1) + ")", vertexShader, &err); break;
            case kOpSlt: stmt = "  " + DstAssign(dst, "vec4(lessThan(" + S(0) + ", " + S(1) + "))", vertexShader, &err); break;
            case kOpSge: stmt = "  " + DstAssign(dst, "vec4(greaterThanEqual(" + S(0) + ", " + S(1) + "))", vertexShader, &err); break;
            case kOpDp3: stmt = "  " + DstAssign(dst, "vec4(dot((" + S(0) + ").xyz, (" + S(1) + ").xyz))", vertexShader, &err); break;
            case kOpDp4: stmt = "  " + DstAssign(dst, "vec4(dot(" + S(0) + ", " + S(1) + "))", vertexShader, &err); break;
            case kOpDp2add:
                stmt = "  " + DstAssign(dst, "vec4(dot((" + S(0) + ").xy, (" + S(1) + ").xy) + (" + S(2) + ").x)", vertexShader, &err);
                break;
            case kOpLrp:
                // dst = src0*src1 + (1-src0)*src2
                stmt = "  " + DstAssign(dst, "(" + S(0) + " * " + S(1) + " + (vec4(1.0) - " + S(0) + ") * " + S(2) + ")", vertexShader, &err);
                break;
            case kOpCmp:
                stmt = "  " + DstAssign(dst, "mix(" + S(2) + ", " + S(1) + ", vec4(greaterThanEqual(" + S(0) + ", vec4(0.0))))", vertexShader, &err);
                break;
            case kOpCnd:
                stmt = "  " + DstAssign(dst, "mix(" + S(2) + ", " + S(1) + ", vec4(greaterThan(" + S(0) + ", vec4(0.5))))", vertexShader, &err);
                break;
            case kOpRcp: stmt = "  " + DstAssign(dst, "vec4(1.0 / (" + S(0) + ").x)", vertexShader, &err); break;
            case kOpRsq: stmt = "  " + DstAssign(dst, "vec4(inversesqrt(abs((" + S(0) + ").x)))", vertexShader, &err); break;
            case kOpExp: stmt = "  " + DstAssign(dst, "vec4(exp2((" + S(0) + ").x))", vertexShader, &err); break;
            case kOpLog: stmt = "  " + DstAssign(dst, "vec4(log2(abs((" + S(0) + ").x)))", vertexShader, &err); break;
            case kOpExpp: stmt = "  " + DstAssign(dst, "vec4(exp2((" + S(0) + ").x))", vertexShader, &err); break;
            case kOpLogp: stmt = "  " + DstAssign(dst, "vec4(log2(abs((" + S(0) + ").x)))", vertexShader, &err); break;
            case kOpFrc: stmt = "  " + DstAssign(dst, "fract(" + S(0) + ")", vertexShader, &err); break;
            case kOpAbs: stmt = "  " + DstAssign(dst, "abs(" + S(0) + ")", vertexShader, &err); break;
            case kOpNrm:
                stmt = "  " + DstAssign(dst, "vec4(normalize((" + S(0) + ").xyz), (" + S(0) + ").w)", vertexShader, &err);
                break;
            case kOpPow: stmt = "  " + DstAssign(dst, "vec4(pow(abs((" + S(0) + ").x), (" + S(1) + ").x))", vertexShader, &err); break;
            case kOpCrs: stmt = "  " + DstAssign(dst, "vec4(cross((" + S(0) + ").xyz, (" + S(1) + ").xyz), 0.0)", vertexShader, &err); break;
            case kOpDst:
                stmt = "  " + DstAssign(dst, "vec4(1.0, (" + S(0) + ").y * (" + S(1) + ").y, (" + S(0) + ").z, (" + S(1) + ").w)", vertexShader, &err);
                break;
            case kOpLit:
                stmt = "  " + DstAssign(dst,
                    "vec4(1.0, max((" + S(0) + ").x, 0.0), ((" + S(0) + ").x > 0.0) ? "
                    "pow(max((" + S(0) + ").y, 0.0), clamp((" + S(0) + ").w, -128.0, 128.0)) : 0.0, 1.0)",
                    vertexShader, &err);
                break;
            case kOpSgn: {
                std::string a = S(0), b = S(1), c = S(2);
                stmt = "  " + DstAssign(dst, "vec4("
                    "(" + a + ").x > 0.0 ? (" + b + ").x : ((" + a + ").x < 0.0 ? -(" + b + ").x : (" + c + ").x), "
                    "(" + a + ").y > 0.0 ? (" + b + ").y : ((" + a + ").y < 0.0 ? -(" + b + ").y : (" + c + ").y), "
                    "(" + a + ").z > 0.0 ? (" + b + ").z : ((" + a + ").z < 0.0 ? -(" + b + ").z : (" + c + ").z), "
                    "(" + a + ").w > 0.0 ? (" + b + ").w : ((" + a + ").w < 0.0 ? -(" + b + ").w : (" + c + ").w))",
                    vertexShader, &err);
                break;
            }
            case kOpM4x4:
            case kOpM4x3:
            case kOpM3x4:
            case kOpM3x3:
            case kOpM3x2: {
                // src[1] precisa ser c# (matriz de constantes)
                const Param& mat = src[1];
                if (mat.regType != kConst || mat.relative) {
                    result.error = std::string(info->name) + " exige matriz em constantes c#";
                    return result;
                }
                const std::string v = S(0);
                const std::uint32_t base = mat.reg;
                auto row = [&](std::uint32_t offset, const char* comps) {
                    return "dot((" + v + ")." + comps + ", _c[" +
                           std::to_string(base + offset) + "]." + comps + ")";
                };
                std::string value;
                if (opcode == kOpM4x4)
                    value = "vec4(" + row(0, "xyzw") + ", " + row(1, "xyzw") + ", " +
                            row(2, "xyzw") + ", " + row(3, "xyzw") + ")";
                else if (opcode == kOpM4x3)
                    value = "vec4(" + row(0, "xyzw") + ", " + row(1, "xyzw") + ", " +
                            row(2, "xyzw") + ", 1.0)";
                else if (opcode == kOpM3x4)
                    value = "vec4(" + row(0, "xyz") + ", " + row(1, "xyz") + ", " +
                            row(2, "xyz") + ", " + row(3, "xyz") + ")";
                else if (opcode == kOpM3x3)
                    value = "vec4(" + row(0, "xyz") + ", " + row(1, "xyz") + ", " +
                            row(2, "xyz") + ", 1.0)";
                else
                    value = "vec4(" + row(0, "xyz") + ", " + row(1, "xyz") + ", 0.0, 1.0)";
                emit.maxConst = std::max(emit.maxConst, base + (opcode == kOpM3x2 ? 2u : 4u));
                stmt = "  " + DstAssign(dst, value, vertexShader, &err);
                break;
            }
            case kOpTexkill:
                stmt = "  if (any(lessThan((" + S(0) + ").xyz, vec3(0.0)))) discard;";
                break;
            case kOpTex:
            case kOpTexldl:
            case kOpTexldd: {
                if (vertexShader) {
                    result.error = std::string(info->name) + " em vertex shader nao suportado";
                    return result;
                }
                const Param& coord = src[0];
                const Param& samp = src[1];
                if (samp.regType != kSampler) {
                    result.error = "textura sem sampler s# valido";
                    return result;
                }
                std::string uv = "(" + S(0) + ").xy";
                if (opcode == kOpTex && result.versionMajor == 2) {
                    // ps_2_0: texld divide pelo w apenas com texldp; sem controle
                    // explicito usamos a coordenada direta.
                }
                std::string sample;
                if (opcode == kOpTexldl)
                    sample = "textureLod(_s" + std::to_string(samp.reg) + ", " + uv + ", (" + S(0) + ").w)";
                else if (opcode == kOpTexldd)
                    sample = "textureGrad(_s" + std::to_string(samp.reg) + ", " + uv + ", (" +
                             S(2) + ").xy, (" + S(3) + ").xy)";
                else
                    sample = "texture(_s" + std::to_string(samp.reg) + ", " + uv + ")";
                (void)coord;
                stmt = "  " + DstAssign(dst, sample, vertexShader, &err);
                break;
            }
            case kOpDsx: stmt = "  " + DstAssign(dst, "dFdx(" + S(0) + ")", vertexShader, &err); break;
            case kOpDsy: stmt = "  " + DstAssign(dst, "dFdy(" + S(0) + ")", vertexShader, &err); break;
            default:
                result.error = std::string("opcode ") + info->name + " sem gerador de codigo";
                return result;
        }

        if (!err.empty()) {
            result.error = std::string(info->name) + ": " + err;
            return result;
        }
        if (!stmt.empty()) body.push_back(stmt);
        index += 1 + sig.params;
    }

    if (!sawEnd) {
        result.error = "bytecode sem token de fim (0x0000FFFF)";
        return result;
    }

    // -------------------- montagem da fonte GLSL --------------------
    std::string src_text = "#version 300 es\n";
    src_text += "precision highp float;\n";
    src_text += "precision highp int;\n";
    src_text += "// gerado de D3D9 ";
    src_text += vertexShader ? "vs_" : "ps_";
    src_text += std::to_string(result.versionMajor) + "_" + std::to_string(result.versionMinor);
    src_text += "\n";

    if (!declaredOutputs.empty()) {
        std::vector<std::uint32_t> unique;
        for (auto r : declaredOutputs)
            if (std::find(unique.begin(), unique.end(), r) == unique.end()) unique.push_back(r);
        for (auto r : unique) {
            if (vertexShader) {
                if (r == 0) continue;   // gl_Position
                src_text += "out vec4 _t" + std::to_string(r) + ";\n";
            } else {
                src_text += "in vec4 _t" + std::to_string(r) + ";\n";
            }
        }
    }
    if (vertexShader) {
        // vs_1_1 (e vs_2_0 sem dcl) nao declara entradas: sintetiza pelo uso,
        // com o mapeamento fixo de registradores do VS 1.1.
        std::vector<std::uint32_t> used(16, 0);
        for (std::uint32_t r = 0; r < 16; ++r) {
            const std::string name = "_v" + std::to_string(r);
            for (const auto& line : body)
                if (line.find(name) != std::string::npos) { used[r] = 1; break; }
        }
        for (std::uint32_t r = 0; r < 16; ++r) {
            if (!used[r]) continue;
            bool declared = false;
            for (const auto& input : inputs)
                if (input.registerIndex == r) { declared = true; break; }
            if (declared) continue;
            ShaderInput fallback;
            fallback.registerIndex = r;
            fallback.usageIndex = 0;
            if (r == 0) fallback.usage = Usage::Position;
            else if (r == 3) fallback.usage = Usage::Normal;
            else if (r == 4) fallback.usage = Usage::PSize;
            else if (r >= 5) { fallback.usage = Usage::TexCoord; fallback.usageIndex = r - 5u; }
            else if (r == 1) fallback.usage = Usage::BlendWeight;
            else fallback.usage = Usage::BlendIndices;
            inputs.push_back(fallback);
        }
        std::sort(inputs.begin(), inputs.end(),
                  [](const ShaderInput& a, const ShaderInput& b) {
                      return a.registerIndex < b.registerIndex;
                  });
        for (const auto& input : inputs) {
            src_text += "layout(location = " + std::to_string(input.registerIndex) +
                        ") in vec4 _v" + std::to_string(input.registerIndex) +
                        ";  // " + SemanticName(static_cast<std::uint32_t>(input.usage)) +
                        std::to_string(input.usageIndex) + "\n";
        }
    } else {
        // ps_2_0 pode usar v#/t# sem dcl: declara os que aparecerem no corpo.
        for (std::uint32_t r = 0; r < 16; ++r) {
            const std::string name = "_v" + std::to_string(r);
            bool used = false;
            for (const auto& line : body)
                if (line.find(name) != std::string::npos) { used = true; break; }
            if (used) src_text += "in vec4 " + name + ";\n";
        }
        for (std::uint32_t r = 0; r < 8; ++r) {
            const std::string name = "_t" + std::to_string(r);
            bool used = false;
            for (const auto& line : body)
                if (line.find(name) != std::string::npos) { used = true; break; }
            if (used) src_text += "in vec4 " + name + ";\n";
        }
        for (std::uint32_t r = 0; r <= emit.maxSampler && emit.anySampler; ++r) {
            const std::string name = "_s" + std::to_string(r);
            bool used = false;
            for (const auto& line : body)
                if (line.find(name) != std::string::npos) { used = true; break; }
            if (used) src_text += "uniform sampler2D " + name + ";\n";
        }
        if (emit.anySampler)
            src_text += "";   // samplers ja declarados acima pelo uso
    }
    const std::uint32_t constCount = std::max<std::uint32_t>(emit.maxConst, 1u);
    src_text += std::string("uniform vec4 ") + (vertexShader ? "_c[" : "_pc[") +
                std::to_string(constCount) + "];\n";
    if (!vertexShader) {
        for (auto r : declaredColorOuts)
            src_text += "layout(location = " + std::to_string(r) + ") out vec4 _oC" +
                        std::to_string(r) + ";\n";
        if (declaredColorOuts.empty())
            src_text += "layout(location = 0) out vec4 _oC0;\n";
    }
    src_text += "void main() {\n";
    for (const auto& line : body) src_text += line + "\n";
    src_text += "}\n";

    result.ok = true;
    result.glsl = src_text;
    result.inputs = inputs;
    result.constantRegisters = constCount;
    result.samplerCount = emit.anySampler ? emit.maxSampler + 1 : 0;
    return result;
}

}   // namespace pes17::d3d9
