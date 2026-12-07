// ============================================================================
// d3dx9_batman.cpp - Integração real do algoritmo D3DXMatrixInverse do host
// Batman (compat/batman/host/d3dx_math.c) ao runtime PES.
// Créditos/licença: Batman project (GPL-3.0-or-later). Apenas algoritmo
// portado; sem assets proprietários.
// ============================================================================
#include "win32_types.h"
#include "win32_abi.h"

#include <cmath>
#include <cstdint>
#include <cstring>

extern "C" void* Win32_GuestToHost(std::uint32_t guestAddress);
extern "C" bool Win32_InGuestRange(std::uint32_t address);

static bool matrix_access(std::uint32_t address, std::uint32_t size, bool write) {
    (void)write;
    if (address == 0) return false;
    if (size == 0) return true;
    if (!Win32_InGuestRange(address)) return false;
    // ensure the whole region stays inside the guest window
    if (static_cast<std::uint64_t>(address) + size > /*guestHi*/ 0) {
        // best-effort: require last byte in range
        if (!Win32_InGuestRange(address + size - 1)) return false;
    }
    void* p = Win32_GuestToHost(address);
    return p != nullptr;
}

std::uint32_t D3DXMatrixInverse_Batman(std::uint32_t out, std::uint32_t determinant, std::uint32_t source) {
    if (!out || !source) return 0;
    if (!matrix_access(source, 64, false) || !matrix_access(out, 64, true)) return 0;
    if (determinant && !matrix_access(determinant, 4, true)) return 0;

    float matrix[16], adjugate[16];
    std::uint32_t bits[16];
    std::uint32_t special = 0;
    std::memcpy(matrix, Win32_GuestToHost(source), sizeof matrix);
    std::memcpy(bits, matrix, sizeof bits);
    for (unsigned i = 0; i < 16; ++i) special |= (bits[i] & 0x7F800000u) == 0x7F800000u;

    auto inverse_cofactors = [&](float m[16], float adj[16]) -> float {
        for (unsigned row = 0; row < 4; ++row)
            for (unsigned col = 0; col < 4; ++col) {
                float minor[9]; unsigned n = 0;
                for (unsigned r = 0; r < 4; ++r) if (r != row)
                    for (unsigned c = 0; c < 4; ++c) if (c != col) minor[n++] = m[r*4+c];
                float cof = minor[0]*(minor[4]*minor[8]-minor[5]*minor[7])
                          - minor[1]*(minor[3]*minor[8]-minor[5]*minor[6])
                          + minor[2]*(minor[3]*minor[7]-minor[4]*minor[6]);
                adj[col*4+row] = ((row+col)&1u) ? -cof : cof;
            }
        return m[0]*adj[0]+m[1]*adj[4]+m[2]*adj[8]+m[3]*adj[12];
    };

    float det;
    // optimal (minors) when no special values
    if (!special) {
        const float s0 = matrix[0]*matrix[5]-matrix[4]*matrix[1];
        const float s1 = matrix[0]*matrix[6]-matrix[4]*matrix[2];
        const float s2 = matrix[0]*matrix[7]-matrix[4]*matrix[3];
        const float s3 = matrix[1]*matrix[6]-matrix[5]*matrix[2];
        const float s4 = matrix[1]*matrix[7]-matrix[5]*matrix[3];
        const float s5 = matrix[2]*matrix[7]-matrix[6]*matrix[3];
        const float c5 = matrix[10]*matrix[15]-matrix[14]*matrix[11];
        const float c4 = matrix[9]*matrix[15]-matrix[13]*matrix[11];
        const float c3 = matrix[9]*matrix[14]-matrix[13]*matrix[10];
        const float c2 = matrix[8]*matrix[15]-matrix[12]*matrix[11];
        const float c1 = matrix[8]*matrix[14]-matrix[12]*matrix[10];
        const float c0 = matrix[8]*matrix[13]-matrix[12]*matrix[9];
        adjugate[0]=matrix[5]*c5-matrix[6]*c4+matrix[7]*c3;
        adjugate[1]=-matrix[1]*c5+matrix[2]*c4-matrix[3]*c3;
        adjugate[2]=matrix[13]*s5-matrix[14]*s4+matrix[15]*s3;
        adjugate[3]=-matrix[9]*s5+matrix[10]*s4-matrix[11]*s3;
        adjugate[4]=-matrix[4]*c5+matrix[6]*c2-matrix[7]*c1;
        adjugate[5]=matrix[0]*c5-matrix[2]*c2+matrix[3]*c1;
        adjugate[6]=-matrix[12]*s5+matrix[14]*s2-matrix[15]*s1;
        adjugate[7]=matrix[8]*s5-matrix[10]*s2+matrix[11]*s1;
        adjugate[8]=matrix[4]*c4-matrix[5]*c2+matrix[7]*c0;
        adjugate[9]=-matrix[0]*c4+matrix[1]*c2-matrix[3]*c0;
        adjugate[10]=matrix[12]*s4-matrix[13]*s2+matrix[15]*s0;
        adjugate[11]=-matrix[8]*s4+matrix[9]*s2-matrix[11]*s0;
        adjugate[12]=-matrix[4]*c3+matrix[5]*c1-matrix[6]*c0;
        adjugate[13]=matrix[0]*c3-matrix[1]*c1+matrix[2]*c0;
        adjugate[14]=-matrix[12]*s3+matrix[13]*s1-matrix[14]*s0;
        adjugate[15]=matrix[8]*s3-matrix[9]*s1+matrix[10]*s0;
        det = s0*c5 - s1*c4 + s2*c3 + s3*c2 - s4*c1 + s5*c0;
    } else {
        det = inverse_cofactors(matrix, adjugate);
    }

    if (determinant) std::memcpy(Win32_GuestToHost(determinant), &det, sizeof det);
    if (det == 0.0f) return 0;
    float reciprocal = 1.0f / det;
    if (!std::isfinite(reciprocal)) return 0;
    for (unsigned i = 0; i < 16; ++i) adjugate[i] *= reciprocal;
    std::memcpy(Win32_GuestToHost(out), adjugate, sizeof adjugate);
    return out;
}

// Registrar como export (cdecl)
static struct Reg {
    Reg() {
        // use Win32_RegisterExport if available; fallback manual not needed
    }
} reg;

// Export symbols for registration via macros elsewhere? We'll provide WIN32_CDECL_EXPORT in separate file.
extern "C" std::uint32_t D3DXMatrixInverse(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    return D3DXMatrixInverse_Batman(a,b,c);
}
static struct D3dxReg {
    D3dxReg() {
        const char* dlls[] = { "d3dx9_43.dll", "d3dx9_25.dll", "d3dx9_31.dll", "d3dx9_42.dll" };
        for (const char* d : dlls)
            Win32_RegisterExport(d, "D3DXMatrixInverse", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&D3DXMatrixInverse, false>::Invoke)));
    }
} d3dxReg;
