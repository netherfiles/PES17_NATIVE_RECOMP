#include "win32_types.h"
#include "win32_abi.h"
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" void Win32_ConfigureGuestMemory(void* hostBase, std::uint32_t guestLo, std::uint64_t guestHi);
extern "C" std::uint32_t Win32_ResolveImport(const char* dll, const char* name);
extern "C" std::uint32_t D3DXMatrixInverse(std::uint32_t, std::uint32_t, std::uint32_t);

static int fails = 0;
#define CHECK(cond, msg) do { if(!(cond)){ printf("FAIL: %s\\n", msg); ++fails; } } while(0)

static void refInverse(const float in[16], float out[16], float* detOut) {
    // simple cofactor reference
    float a[16]; memcpy(a, in, 64);
    float adj[16];
    for (int r=0;r<4;r++) for (int c=0;c<4;c++) {
        float m[9]; int n=0;
        for (int rr=0;rr<4;rr++) if (rr!=r) for (int cc=0;cc<4;cc++) if (cc!=c) m[n++]=a[rr*4+cc];
        float cof = m[0]*(m[4]*m[8]-m[5]*m[7]) - m[1]*(m[3]*m[8]-m[5]*m[6]) + m[2]*(m[3]*m[7]-m[4]*m[6]);
        adj[c*4+r] = ((r+c)&1)? -cof : cof;
    }
    float det = a[0]*adj[0]+a[1]*adj[4]+a[2]*adj[8]+a[3]*adj[12];
    if (detOut) *detOut = det;
    if (det==0.0f) return;
    float rec=1.0f/det;
    for (int i=0;i<16;i++) out[i]=adj[i]*rec;
}

int main() {
    char buf[1<<20];
    Win32_ConfigureGuestMemory(buf, 0x10000000u, 0x10000000u + (1<<20));
    const std::uint32_t base = 0x10000000u;

    // identity
    {
        float I[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        std::uint32_t src=base, dst=base+64, det=base+128;
        memcpy(buf, I, 64); memset(buf+64,0,64);
        std::uint32_t r = D3DXMatrixInverse(dst, det, src);
        CHECK(r==dst, "identity returns dst");
        float* o=(float*)(buf+64); float* d=(float*)(buf+128);
        for (int i=0;i<16;i++) CHECK(fabs(o[i]-I[i])<1e-6f, "identity result");
        CHECK(fabs(d[0]-1.0f)<1e-6f, "identity det");
    }

    // singular
    {
        float S[16]={1,2,3,4, 5,6,7,8, 9,10,11,12, 13,14,15,16};
        std::uint32_t src=base+256, dst=base+320, det=base+384;
        memcpy(buf+256, S, 64);
        std::uint32_t r = D3DXMatrixInverse(dst, det, src);
        CHECK(r==0, "singular returns 0");
    }

    // alias src==dst
    {
        float M[16]={2,0,0,0, 0,2,0,0, 0,0,2,0, 0,0,0,2};
        std::uint32_t addr=base+512;
        memcpy(buf+512, M, 64);
        std::uint32_t r = D3DXMatrixInverse(addr, 0, addr);
        CHECK(r==addr, "alias returns addr");
        float* o=(float*)(buf+512);
        for (int i=0;i<16;i++) { float exp = (i%5==0)?0.5f:0.0f; CHECK(fabs(o[i]-exp)<1e-6f, "alias result"); }
    }

    // invalid pointers
    {
        std::uint32_t r = D3DXMatrixInverse(0,0,base);
        CHECK(r==0, "null out");
        r = D3DXMatrixInverse(base,0,0);
        CHECK(r==0, "null src");
    }

    // NaN/Inf
    {
        float N[16]; for (int i=0;i<16;i++) N[i]=0; N[0]=INFINITY; N[5]=1; N[10]=1; N[15]=1;
        std::uint32_t src=base+768, dst=base+832;
        memcpy(buf+768, N, 64);
        std::uint32_t r = D3DXMatrixInverse(dst, 0, src);
        // may return 0 or result; just ensure no crash
        (void)r;
    }

    // non-trivial compare reference
    {
        float M[16]={1,2,3,4, 0,1,5,6, 0,0,1,7, 0,0,0,1};
        std::uint32_t src=base+1024, dst=base+1088, det=base+1152;
        memcpy(buf+1024, M, 64);
        D3DXMatrixInverse(dst, det, src);
        float ref[16], rd;
        refInverse(M, ref, &rd);
        float* o=(float*)(buf+1088); float* d=(float*)(buf+1152);
        for (int i=0;i<16;i++) CHECK(fabs(o[i]-ref[i])<1e-5f, "nontrivial result");
        CHECK(fabs(d[0]-rd)<1e-5f, "nontrivial det");
    }

    // registration
    {
        std::uint32_t va = Win32_ResolveImport("d3dx9_43.dll", "D3DXMatrixInverse");
        CHECK(va != 0, "registered d3dx9_43");
    }

    printf("D3DX TEST %s (%d failures)\\n", fails==0?"PASS":"FAIL", fails);
    return fails?1:0;
}