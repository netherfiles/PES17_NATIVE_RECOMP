// ============================================================================
// gles_backend.cpp - Backend EGL + OpenGL ES 3.2 real (Android/ARM64)
//
// Fluxo: ANativeWindow (SurfaceView) -> EGLSurface -> contexto ES3 -> FBO
// RGBA8/depth (backbuffer D3D) -> glBlitFramebuffer + eglSwapBuffers.
//
// Nada aqui presume Adreno, Turnip ou Xclipse: as capacidades sao consultadas
// em runtime (GL_MAX_TEXTURE_SIZE, GL_MAX_VERTEX_ATTRIBS, ...) e o blob
// D3DCAPS9 e montado a partir delas. Sem EGL/GLES funcional, Initialize()
// devolve false, o backend nao e registrado e CreateDevice continua devolvendo
// D3DERR_NOTAVAILABLE.
// ============================================================================

#include "runtime/android/gles_backend.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#define GLES_LOG(...) __android_log_print(ANDROID_LOG_INFO, "pes17-gles", __VA_ARGS__)
#else
#define GLES_LOG(...) std::printf(__VA_ARGS__)
#endif

namespace {

constexpr std::uint32_t kD3D_OK = 0u;
constexpr std::uint32_t kD3DERR_INVALIDCALL = 0x8876086Cu;
constexpr std::uint32_t kD3DERR_NOTAVAILABLE = 0x8876086Au;
constexpr std::uint32_t kD3DERR_DEVICELOST = 0x88760868u;
constexpr std::uint32_t kD3DERR_OUTOFVIDEOMEMORY = 0x8876017Cu;

// Formatos D3D usados na conversao de textura.
constexpr std::uint32_t kFmtA8R8G8B8 = 21;
constexpr std::uint32_t kFmtX8R8G8B8 = 22;
constexpr std::uint32_t kFmtR5G6B5 = 23;
constexpr std::uint32_t kFmtA1R5G5B5 = 25;
constexpr std::uint32_t kFmtA4R4G4B4 = 26;
constexpr std::uint32_t kFmtA8 = 28;
constexpr std::uint32_t kFmtL8 = 50;
constexpr std::uint32_t kFmtA8L8 = 51;
constexpr std::uint32_t kFmtDXT1 = 0x31545844u;
constexpr std::uint32_t kFmtDXT3 = 0x33545844u;
constexpr std::uint32_t kFmtDXT5 = 0x35545844u;

std::mutex g_mutex;
std::string g_status = "nao inicializado";

const char* kStatusUnavailable = "EGL/GLES indisponivel (build sem Android)";

void SetStatus(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status = text;
    GLES_LOG("%s", text.c_str());
}

}   // namespace

// ---------------------------------------------------------------------------
// Blob D3DCAPS9 (304 bytes, contrato do runtime; campos reais nos offsets 0..204)
// ---------------------------------------------------------------------------
namespace {

struct CapsBlob {
    std::uint8_t bytes[304] = {};

    void u32(std::uint32_t offset, std::uint32_t value) {
        std::memcpy(bytes + offset, &value, 4);
    }
    void f32(std::uint32_t offset, float value) {
        std::memcpy(bytes + offset, &value, 4);
    }
};

// Offsets documentados de D3DCAPS9 (x86, 4 bytes por campo).
enum : std::uint32_t {
    kCapsDeviceType = 0, kCapsAdapterOrdinal = 4, kCapsCaps = 8, kCapsCaps2 = 12,
    kCapsCaps3 = 16, kCapsPresentationIntervals = 20, kCapsCursorCaps = 24,
    kCapsDevCaps = 28, kCapsPrimitiveMiscCaps = 32, kCapsRasterCaps = 36,
    kCapsZCmpCaps = 40, kCapsSrcBlendCaps = 44, kCapsDestBlendCaps = 48,
    kCapsAlphaCmpCaps = 52, kCapsShadeCaps = 56, kCapsTextureCaps = 60,
    kCapsTextureFilterCaps = 64, kCapsCubeTextureFilterCaps = 68,
    kCapsVolumeTextureFilterCaps = 72, kCapsTextureAddressCaps = 76,
    kCapsVolumeTextureAddressCaps = 80, kCapsLineCaps = 84,
    kCapsMaxTextureWidth = 88, kCapsMaxTextureHeight = 92, kCapsMaxVolumeExtent = 96,
    kCapsMaxTextureRepeat = 100, kCapsMaxTextureAspectRatio = 104,
    kCapsMaxAnisotropy = 108, kCapsMaxVertexW = 112, kCapsGuardBandLeft = 116,
    kCapsGuardBandTop = 120, kCapsGuardBandRight = 124, kCapsGuardBandBottom = 128,
    kCapsExtentsAdjust = 132, kCapsStencilCaps = 136, kCapsFVFCaps = 140,
    kCapsTextureOpCaps = 144, kCapsMaxTextureBlendStages = 148,
    kCapsMaxSimultaneousTextures = 152, kCapsVertexProcessingCaps = 156,
    kCapsMaxActiveLights = 160, kCapsMaxUserClipPlanes = 164,
    kCapsMaxVertexBlendMatrices = 168, kCapsMaxVertexBlendMatrixIndex = 172,
    kCapsMaxPointSize = 176, kCapsMaxPrimitiveCount = 180, kCapsMaxVertexIndex = 184,
    kCapsMaxStreams = 188, kCapsMaxVertexShaderConst = 192,
    kCapsPixelShaderVersion = 196, kCapsMaxPixelShaderValue = 200
};

}   // namespace

#if !defined(__ANDROID__)

// ---------------------------------------------------------------------------
// Host: sem EGL/GLES. Honesto: nada e registrado.
// ---------------------------------------------------------------------------
extern "C" {

bool Pes17Gles_Initialize(void*, int, int) {
    SetStatus(kStatusUnavailable);
    return false;
}
bool Pes17Gles_OnSurfaceChanged(void*, int, int) { return false; }
void Pes17Gles_OnSurfaceLost() {}
void Pes17Gles_Shutdown() {}
bool Pes17Gles_IsReady() { return false; }
const Win32D3D9Backend* Pes17Gles_Backend() { return nullptr; }
const char* Pes17Gles_Status() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status.c_str();
}
std::uint32_t Pes17Gles_Presents() { return 0; }
bool Pes17Gles_SelfTest(std::uint32_t) { return false; }

}   // extern "C"

#else

namespace {

struct GlesDevice {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool inScene = false;
};

struct GlesState {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    ANativeWindow* window = nullptr;
    EGLint surfaceWidth = 0;
    EGLint surfaceHeight = 0;

    GLuint fbo = 0;
    GLuint colorTex = 0;
    GLuint depthRb = 0;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint uMVP = -1;
    GLint uUseTex = -1;
    GLint uTex = -1;

    bool ready = false;
    bool lost = false;
    bool s3tc = false;
    std::uint32_t presents = 0;

    CapsBlob caps;
};

GlesState g_state;
Win32D3D9Backend g_backend;
bool g_backendRegistered = false;
GlesDevice g_device;

const char* EglErrorName(EGLint error) {
    switch (error) {
        case EGL_SUCCESS: return "EGL_SUCCESS";
        case EGL_NOT_INITIALIZED: return "EGL_NOT_INITIALIZED";
        case EGL_BAD_ACCESS: return "EGL_BAD_ACCESS";
        case EGL_BAD_ALLOC: return "EGL_BAD_ALLOC";
        case EGL_BAD_ATTRIBUTE: return "EGL_BAD_ATTRIBUTE";
        case EGL_BAD_CONFIG: return "EGL_BAD_CONFIG";
        case EGL_BAD_CONTEXT: return "EGL_BAD_CONTEXT";
        case EGL_BAD_CURRENT_SURFACE: return "EGL_BAD_CURRENT_SURFACE";
        case EGL_BAD_DISPLAY: return "EGL_BAD_DISPLAY";
        case EGL_BAD_MATCH: return "EGL_BAD_MATCH";
        case EGL_BAD_NATIVE_PIXMAP: return "EGL_BAD_NATIVE_PIXMAP";
        case EGL_BAD_NATIVE_WINDOW: return "EGL_BAD_NATIVE_WINDOW";
        case EGL_BAD_PARAMETER: return "EGL_BAD_PARAMETER";
        case EGL_BAD_SURFACE: return "EGL_BAD_SURFACE";
        case EGL_CONTEXT_LOST: return "EGL_CONTEXT_LOST";
        default: return "EGL_ERRO_DESCONHECIDO";
    }
}

std::string GlesErrorName(GLenum error) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "GL_ERRO_0x%04X", error);
    return buffer;
}

void LogGl(const char* where) {
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
        GLES_LOG("[gles] %s: %s", where, GlesErrorName(error).c_str());
}

bool CreateContext(const EGLint* configAttribs, EGLint* chosenConfigs) {
    g_state.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_state.display == EGL_NO_DISPLAY) {
        SetStatus("EGL: eglGetDisplay falhou (sem display EGL)");
        return false;
    }
    EGLint major = 0, minor = 0;
    if (!eglInitialize(g_state.display, &major, &minor)) {
        SetStatus(std::string("EGL: eglInitialize falhou: ") + EglErrorName(eglGetError()));
        g_state.display = EGL_NO_DISPLAY;
        return false;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        SetStatus(std::string("EGL: eglBindAPI(ES) falhou: ") + EglErrorName(eglGetError()));
        return false;
    }
    if (!eglChooseConfig(g_state.display, configAttribs, &g_state.config, 1, chosenConfigs) ||
        *chosenConfigs < 1) {
        SetStatus(std::string("EGL: nenhum config ES3 RGBA8/depth: ") + EglErrorName(eglGetError()));
        return false;
    }
    const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    g_state.context = eglCreateContext(g_state.display, g_state.config, EGL_NO_CONTEXT, contextAttribs);
    if (g_state.context == EGL_NO_CONTEXT) {
        SetStatus(std::string("EGL: eglCreateContext(ES3) falhou: ") + EglErrorName(eglGetError()));
        return false;
    }
    g_state.s3tc = eglQueryString(g_state.display, EGL_EXTENSIONS) != nullptr &&
                   std::strstr(eglQueryString(g_state.display, EGL_EXTENSIONS),
                               "EGL_EXT_create_context_robustness") != nullptr;
    char info[256];
    std::snprintf(info, sizeof info, "EGL %d.%d inicializado", major, minor);
    SetStatus(info);
    return true;
}

bool CreateSurface(void* nativeWindow, int width, int height) {
    g_state.window = static_cast<ANativeWindow*>(nativeWindow);
    EGLint surfaceWidth = width, surfaceHeight = height;
    if (g_state.window) {
        EGLint format = 0;
        eglGetConfigAttrib(g_state.display, g_state.config, EGL_NATIVE_VISUAL_ID, &format);
        ANativeWindow_setBuffersGeometry(g_state.window, width, height, format);
        g_state.surface = eglCreateWindowSurface(g_state.display, g_state.config, g_state.window, nullptr);
        surfaceWidth = ANativeWindow_getWidth(g_state.window);
        surfaceHeight = ANativeWindow_getHeight(g_state.window);
    } else {
        const EGLint pbufferAttribs[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
        g_state.surface = eglCreatePbufferSurface(g_state.display, g_state.config, pbufferAttribs);
    }
    if (g_state.surface == EGL_NO_SURFACE) {
        SetStatus(std::string("EGL: eglCreate*sSurface falhou: ") + EglErrorName(eglGetError()));
        return false;
    }
    g_state.surfaceWidth = surfaceWidth > 0 ? surfaceWidth : width;
    g_state.surfaceHeight = surfaceHeight > 0 ? surfaceHeight : height;
    if (!eglMakeCurrent(g_state.display, g_state.surface, g_state.surface, g_state.context)) {
        SetStatus(std::string("EGL: eglMakeCurrent falhou: ") + EglErrorName(eglGetError()));
        return false;
    }
    if (!eglSwapInterval(g_state.display, 1))
        GLES_LOG("[gles] aviso: eglSwapInterval(1) recusado");
    return true;
}

GLuint CompileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetShaderInfoLog(shader, sizeof log - 1, nullptr, log);
        SetStatus(std::string("GLES: shader falhou: ") + log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

const char* kVertexShader =
    "#version 300 es\n"
    "layout(location = 0) in vec3 aPos;\n"
    "layout(location = 1) in vec4 aColor;\n"
    "layout(location = 2) in vec2 aUV;\n"
    "uniform mat4 uMVP;\n"
    "out vec4 vColor;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "  vColor = aColor;\n"
    "  vUV = aUV;\n"
    "}\n";

const char* kFragmentShader =
    "#version 300 es\n"
    "precision mediump float;\n"
    "uniform sampler2D uTex;\n"
    "uniform int uUseTex;\n"
    "in vec4 vColor;\n"
    "in vec2 vUV;\n"
    "out vec4 oColor;\n"
    "void main() {\n"
    "  vec4 texel = (uUseTex == 1) ? texture(uTex, vUV) : vec4(1.0);\n"
    "  oColor = vColor * texel;\n"
    "}\n";

bool CreatePipeline() {
    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVertexShader);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFragmentShader);
    if (!vs || !fs) return false;
    g_state.program = glCreateProgram();
    glAttachShader(g_state.program, vs);
    glAttachShader(g_state.program, fs);
    glLinkProgram(g_state.program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(g_state.program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512] = {};
        glGetProgramInfoLog(g_state.program, sizeof log - 1, nullptr, log);
        SetStatus(std::string("GLES: link do programa falhou: ") + log);
        return false;
    }
    g_state.uMVP = glGetUniformLocation(g_state.program, "uMVP");
    g_state.uUseTex = glGetUniformLocation(g_state.program, "uUseTex");
    g_state.uTex = glGetUniformLocation(g_state.program, "uTex");
    glGenVertexArrays(1, &g_state.vao);
    glGenBuffers(1, &g_state.vbo);
    glBindVertexArray(g_state.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_state.vbo);
    const GLsizei stride = sizeof(Win32D3D9Vertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(28));
    glBindVertexArray(0);
    return true;
}

bool CreateBackbuffer(std::uint32_t width, std::uint32_t height) {
    if (!width || !height) return false;
    if (g_state.fbo) {
        glDeleteFramebuffers(1, &g_state.fbo);
        glDeleteTextures(1, &g_state.colorTex);
        glDeleteRenderbuffers(1, &g_state.depthRb);
        g_state.fbo = 0;
    }
    glGenTextures(1, &g_state.colorTex);
    glBindTexture(GL_TEXTURE_2D, g_state.colorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenRenderbuffers(1, &g_state.depthRb);
    glBindRenderbuffer(GL_RENDERBUFFER, g_state.depthRb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(width),
                          static_cast<GLsizei>(height));

    glGenFramebuffers(1, &g_state.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_state.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_state.colorTex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, g_state.depthRb);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        SetStatus(std::string("GLES: FBO incompleto: ") + GlesErrorName(status));
        return false;
    }
    g_device.width = width;
    g_device.height = height;
    GLES_LOG("[gles] backbuffer %ux%u RGBA8 + depth24 pronto", width, height);
    return true;
}

void BuildCaps() {
    CapsBlob caps;
    GLint maxTexture = 0, maxAttribs = 0, maxUniform = 0, maxTexUnits = 0, maxViewport[2] = {0, 0};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &maxUniform);
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxTexUnits);
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maxViewport);
    const GLubyte* renderer = glGetString(GL_RENDERER);
    const GLubyte* vendor = glGetString(GL_VENDOR);
    const GLubyte* version = glGetString(GL_VERSION);

    caps.u32(kCapsDeviceType, 1);          // D3DDEVTYPE_HAL
    caps.u32(kCapsAdapterOrdinal, 0);
    caps.u32(kCapsCaps, 0);
    caps.u32(kCapsCaps2, 0);
    caps.u32(kCapsCaps3, 0);
    caps.u32(kCapsPresentationIntervals, 0x80000001u);   // IMMEDIATE | ONE
    caps.u32(kCapsDevCaps, 0x00000040u | 0x00000010u);   // DRAWPRIMTLVERTEX | EXECUTESYSTEMMEMORY
    caps.u32(kCapsPrimitiveMiscCaps, 0x000003FFu);
    caps.u32(kCapsRasterCaps, 0x00000001u | 0x00000080u);   // DITHER | ZBIAS
    caps.u32(kCapsZCmpCaps, 0x000000FFu);
    caps.u32(kCapsSrcBlendCaps, 0x000007FFu);
    caps.u32(kCapsDestBlendCaps, 0x000007FFu);
    caps.u32(kCapsAlphaCmpCaps, 0x000000FFu);
    caps.u32(kCapsShadeCaps, 0x00000200u);
    caps.u32(kCapsTextureCaps, 0x00000031u);   // PERSPECTIVE, ALPHA, MIPMAP
    caps.u32(kCapsTextureFilterCaps, 0x00010300u);
    caps.u32(kCapsTextureAddressCaps, 0x0000003Fu);
    caps.u32(kCapsLineCaps, 0x00000003u);
    caps.u32(kCapsMaxTextureWidth, static_cast<std::uint32_t>(maxTexture > 0 ? maxTexture : 2048));
    caps.u32(kCapsMaxTextureHeight, static_cast<std::uint32_t>(maxTexture > 0 ? maxTexture : 2048));
    caps.u32(kCapsMaxVolumeExtent, 0);
    caps.u32(kCapsMaxTextureRepeat, 8192);
    caps.u32(kCapsMaxTextureAspectRatio, 0);
    caps.u32(kCapsMaxAnisotropy, 1);
    caps.f32(kCapsMaxVertexW, 1.0e10f);
    caps.f32(kCapsGuardBandLeft, -32768.0f);
    caps.f32(kCapsGuardBandTop, -32768.0f);
    caps.f32(kCapsGuardBandRight, 32768.0f);
    caps.f32(kCapsGuardBandBottom, 32768.0f);
    caps.f32(kCapsExtentsAdjust, 0.0f);
    caps.u32(kCapsStencilCaps, 0x000001FFu);
    caps.u32(kCapsFVFCaps, 0x00080000u | 0x00000008u);   // DONOTSTRIPELEMENTS | TEXCOORDCOUNTMASK
    caps.u32(kCapsTextureOpCaps, 0x00000009u);
    caps.u32(kCapsMaxTextureBlendStages, 1);
    caps.u32(kCapsMaxSimultaneousTextures, 1);
    caps.u32(kCapsVertexProcessingCaps, 0x00000001u);
    caps.u32(kCapsMaxActiveLights, 0);
    caps.u32(kCapsMaxUserClipPlanes, 0);
    caps.u32(kCapsMaxVertexBlendMatrices, 1);
    caps.u32(kCapsMaxVertexBlendMatrixIndex, 0);
    caps.f32(kCapsMaxPointSize, 64.0f);
    caps.u32(kCapsMaxPrimitiveCount, 0xFFFFFu);
    caps.u32(kCapsMaxVertexIndex, 0xFFFFFFu);
    caps.u32(kCapsMaxStreams, 1);
    caps.u32(kCapsMaxVertexShaderConst, static_cast<std::uint32_t>(maxUniform > 0 ? maxUniform : 256));
    caps.u32(kCapsPixelShaderVersion, 0);   // somente pipeline fixo: nada de shader falso
    caps.f32(kCapsMaxPixelShaderValue, 0.0f);

    g_state.caps = caps;
    char info[512];
    std::snprintf(info, sizeof info,
                  "GLES real: %s | %s | %s | maxTex=%d attrs=%d uniform=%d texUnits=%d viewport=%dx%d",
                  renderer ? reinterpret_cast<const char*>(renderer) : "?",
                  vendor ? reinterpret_cast<const char*>(vendor) : "?",
                  version ? reinterpret_cast<const char*>(version) : "?", maxTexture, maxAttribs, maxUniform,
                  maxTexUnits, maxViewport[0], maxViewport[1]);
    SetStatus(info);
}

void* CreateDeviceImpl(const D3DPRESENT_PARAMETERS9* pp, std::int32_t* outHr) {
    if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    if (!g_state.ready) {
        if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
        return nullptr;
    }
    if (g_state.lost) {
        if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_DEVICELOST);
        return nullptr;
    }
    const std::uint32_t width = pp && pp->BackBufferWidth ? pp->BackBufferWidth : 1280u;
    const std::uint32_t height = pp && pp->BackBufferHeight ? pp->BackBufferHeight : 720u;
    if (!CreateBackbuffer(width, height)) {
        if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
        return nullptr;
    }
    g_device.inScene = false;
    if (outHr) *outHr = static_cast<std::int32_t>(kD3D_OK);
    GLES_LOG("[gles] device criado %ux%u", width, height);
    return &g_device;
}

void DestroyDeviceImpl(void*) {
    g_device.inScene = false;
    GLES_LOG("[gles] device destruido");
}

std::int32_t ResetImpl(void*, const D3DPRESENT_PARAMETERS9* pp) {
    if (!g_state.ready || g_state.lost) return static_cast<std::int32_t>(kD3DERR_DEVICELOST);
    const std::uint32_t width = pp && pp->BackBufferWidth ? pp->BackBufferWidth : g_device.width;
    const std::uint32_t height = pp && pp->BackBufferHeight ? pp->BackBufferHeight : g_device.height;
    return CreateBackbuffer(width, height) ? static_cast<std::int32_t>(kD3D_OK)
                                           : static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
}

std::int32_t BeginSceneImpl(void*) {
    if (!g_device.width) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    g_device.inScene = true;
    return static_cast<std::int32_t>(kD3D_OK);
}

std::int32_t EndSceneImpl(void*) {
    g_device.inScene = false;
    return static_cast<std::int32_t>(kD3D_OK);
}

std::int32_t ClearImpl(void*, std::uint32_t flags, std::uint32_t color, float z, std::uint32_t stencil,
                       const D3DRECT9*, std::uint32_t count) {
    (void)count;
    if (!g_state.fbo) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    glBindFramebuffer(GL_FRAMEBUFFER, g_state.fbo);
    GLbitfield mask = 0;
    if (flags & 0x1u) {   // D3DCLEAR_TARGET
        glClearColor(static_cast<float>((color >> 16) & 0xFFu) / 255.0f,
                     static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
                     static_cast<float>(color & 0xFFu) / 255.0f,
                     static_cast<float>((color >> 24) & 0xFFu) / 255.0f);
        mask |= GL_COLOR_BUFFER_BIT;
    }
    if (flags & 0x2u) {   // D3DCLEAR_ZBUFFER
        glDepthMask(GL_TRUE);
        glClearDepthf(z);
        mask |= GL_DEPTH_BUFFER_BIT;
    }
    if (flags & 0x4u) {   // D3DCLEAR_STENCIL
        glClearStencil(static_cast<GLint>(stencil));
        mask |= GL_STENCIL_BUFFER_BIT;
    }
    if (!mask) return static_cast<std::int32_t>(kD3D_OK);
    glDisable(GL_SCISSOR_TEST);
    glClear(mask);
    LogGl("clear");
    return static_cast<std::int32_t>(kD3D_OK);
}

GLenum ToGlBlend(std::uint32_t factor) {
    switch (factor) {
        case 1: return GL_ZERO;
        case 2: return GL_ONE;
        case 3: return GL_SRC_COLOR;
        case 4: return GL_ONE_MINUS_SRC_COLOR;
        case 5: return GL_SRC_ALPHA;
        case 6: return GL_ONE_MINUS_SRC_ALPHA;
        case 7: return GL_DST_ALPHA;
        case 8: return GL_ONE_MINUS_DST_ALPHA;
        case 9: return GL_DST_COLOR;
        case 10: return GL_ONE_MINUS_DST_COLOR;
        case 11: return GL_SRC_ALPHA_SATURATE;
        default: return GL_ONE;
    }
}

GLenum ToGlPrimitive(std::uint32_t type) {
    switch (type) {
        case 1: return GL_POINTS;
        case 2: return GL_LINES;
        case 3: return GL_LINE_STRIP;
        case 5: return GL_TRIANGLE_STRIP;
        case 6: return GL_TRIANGLE_FAN;
        default: return GL_TRIANGLES;
    }
}

std::int32_t DrawImpl(void*, const Win32D3D9DrawPacket* packet) {
    if (!packet || !packet->vertices || !packet->vertexCount) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    if (!g_state.ready || g_state.lost) return static_cast<std::int32_t>(kD3DERR_DEVICELOST);
    if (!g_state.program || !g_state.fbo) return static_cast<std::int32_t>(kD3DERR_DEVICELOST);

    glBindFramebuffer(GL_FRAMEBUFFER, g_state.fbo);
    glViewport(0, 0, static_cast<GLsizei>(g_device.width), static_cast<GLsizei>(g_device.height));
    glUseProgram(g_state.program);

    // D3D usa vetor-linha (v*M); GLSL usa coluna: transpoe a matriz combinada.
    float mvp[16];
    if (packet->worldViewProj) {
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col) mvp[col * 4 + row] = packet->worldViewProj[row * 4 + col];
    } else {
        const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(mvp, identity, sizeof mvp);
    }
    if (g_state.uMVP >= 0) glUniformMatrix4fv(g_state.uMVP, 1, GL_FALSE, mvp);

    if (packet->texture) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(reinterpret_cast<std::uintptr_t>(packet->texture)));
        if (g_state.uTex >= 0) glUniform1i(g_state.uTex, 0);
        if (g_state.uUseTex >= 0) glUniform1i(g_state.uUseTex, 1);
    } else if (g_state.uUseTex >= 0) {
        glUniform1i(g_state.uUseTex, 0);
    }

    if (packet->alphaBlend) {
        glEnable(GL_BLEND);
        glBlendFunc(ToGlBlend(packet->srcBlend), ToGlBlend(packet->dstBlend));
    } else {
        glDisable(GL_BLEND);
    }
    if (packet->zEnable) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(packet->zWrite ? GL_TRUE : GL_FALSE);
    } else {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
    }
    if (packet->cullMode == 1) {
        glDisable(GL_CULL_FACE);
    } else {
        glEnable(GL_CULL_FACE);
        glCullFace(packet->cullMode == 2 ? GL_FRONT : GL_BACK);
    }

    glBindVertexArray(g_state.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_state.vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(packet->vertexCount) * static_cast<GLsizeiptr>(sizeof(Win32D3D9Vertex)),
                 packet->vertices, GL_STREAM_DRAW);

    if (packet->indices && packet->indexCount) {
        glDrawElements(ToGlPrimitive(packet->primitiveType), static_cast<GLsizei>(packet->indexCount),
                       GL_UNSIGNED_INT, packet->indices);
    } else {
        glDrawArrays(ToGlPrimitive(packet->primitiveType), 0, static_cast<GLsizei>(packet->vertexCount));
    }
    glBindVertexArray(0);
    LogGl("draw");
    return static_cast<std::int32_t>(kD3D_OK);
}

std::int32_t PresentImpl(void*, const D3DRECT9*, const D3DRECT9*, std::uint32_t, const void*) {
    if (!g_state.surface || !g_state.fbo) return static_cast<std::int32_t>(kD3DERR_DEVICELOST);
    const std::uint32_t dstW = static_cast<std::uint32_t>(g_state.surfaceWidth > 0 ? g_state.surfaceWidth : 1);
    const std::uint32_t dstH = static_cast<std::uint32_t>(g_state.surfaceHeight > 0 ? g_state.surfaceHeight : 1);
    const std::uint32_t srcW = g_device.width ? g_device.width : 1;
    const std::uint32_t srcH = g_device.height ? g_device.height : 1;

    // Preserva a proporcao do backbuffer na surface (letterbox centralizado).
    const float srcAspect = static_cast<float>(srcW) / static_cast<float>(srcH);
    const float dstAspect = static_cast<float>(dstW) / static_cast<float>(dstH);
    GLint x = 0, y = 0, w = static_cast<GLint>(dstW), h = static_cast<GLint>(dstH);
    if (dstAspect > srcAspect) {
        w = static_cast<GLint>(static_cast<float>(dstH) * srcAspect);
        x = (static_cast<GLint>(dstW) - w) / 2;
    } else if (dstAspect < srcAspect) {
        h = static_cast<GLint>(static_cast<float>(dstW) / srcAspect);
        y = (static_cast<GLint>(dstH) - h) / 2;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_state.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBlitFramebuffer(0, 0, static_cast<GLint>(srcW), static_cast<GLint>(srcH), x, y, x + w, y + h,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    LogGl("present/blit");

    if (!eglSwapBuffers(g_state.display, g_state.surface)) {
        const EGLint error = eglGetError();
        SetStatus(std::string("EGL: eglSwapBuffers falhou: ") + EglErrorName(error) +
                  " (contexto perdido; D3DERR_DEVICELOST)");
        g_state.lost = true;
        return static_cast<std::int32_t>(kD3DERR_DEVICELOST);
    }
    ++g_state.presents;
    return static_cast<std::int32_t>(kD3D_OK);
}

// ---- Texturas -------------------------------------------------------------
void* CreateTextureImpl(void* device, Win32D3D9TextureDesc* desc, std::int32_t* outHr) {
    (void)device;
    if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    if (!g_state.ready || !desc || !desc->width || !desc->height) return nullptr;
    if (desc->usage & 0x3u) {   // render target / depth stencil ainda nao
        if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
        return nullptr;
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    if (!texture) {
        if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_OUTOFVIDEOMEMORY);
        return nullptr;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(desc->width),
                 static_cast<GLsizei>(desc->height), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    LogGl("createTexture");
    desc->levels = 1;   // so o nivel 0 tem armazenamento real
    if (outHr) *outHr = static_cast<std::int32_t>(kD3D_OK);
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(texture));
}

void ExpandToRgba(std::uint32_t format, const std::uint8_t* src, std::uint32_t width, std::uint32_t height,
                  std::uint32_t pitch, std::uint8_t* dst) {
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::uint8_t* row = src + static_cast<std::size_t>(y) * pitch;
        std::uint8_t* out = dst + static_cast<std::size_t>(y) * width * 4u;
        for (std::uint32_t x = 0; x < width; ++x) {
            std::uint8_t r = 0, g = 0, b = 0, a = 255;
            switch (format) {
                case kFmtA8R8G8B8:
                case kFmtX8R8G8B8: {
                    const std::uint32_t px = reinterpret_cast<const std::uint32_t*>(row)[x];
                    a = format == kFmtA8R8G8B8 ? static_cast<std::uint8_t>((px >> 24) & 0xFFu) : 255u;
                    r = static_cast<std::uint8_t>((px >> 16) & 0xFFu);
                    g = static_cast<std::uint8_t>((px >> 8) & 0xFFu);
                    b = static_cast<std::uint8_t>(px & 0xFFu);
                    break;
                }
                case kFmtR5G6B5: {
                    const std::uint16_t px = reinterpret_cast<const std::uint16_t*>(row)[x];
                    r = static_cast<std::uint8_t>(((px >> 11) & 0x1Fu) * 255u / 31u);
                    g = static_cast<std::uint8_t>(((px >> 5) & 0x3Fu) * 255u / 63u);
                    b = static_cast<std::uint8_t>((px & 0x1Fu) * 255u / 31u);
                    break;
                }
                case kFmtA1R5G5B5: {
                    const std::uint16_t px = reinterpret_cast<const std::uint16_t*>(row)[x];
                    a = (px & 0x8000u) ? 255u : 0u;
                    r = static_cast<std::uint8_t>(((px >> 10) & 0x1Fu) * 255u / 31u);
                    g = static_cast<std::uint8_t>(((px >> 5) & 0x1Fu) * 255u / 31u);
                    b = static_cast<std::uint8_t>((px & 0x1Fu) * 255u / 31u);
                    break;
                }
                case kFmtA4R4G4B4: {
                    const std::uint16_t px = reinterpret_cast<const std::uint16_t*>(row)[x];
                    a = static_cast<std::uint8_t>(((px >> 12) & 0xFu) * 17u);
                    r = static_cast<std::uint8_t>(((px >> 8) & 0xFu) * 17u);
                    g = static_cast<std::uint8_t>(((px >> 4) & 0xFu) * 17u);
                    b = static_cast<std::uint8_t>((px & 0xFu) * 17u);
                    break;
                }
                case kFmtA8: {
                    r = g = b = 255u;
                    a = row[x];
                    break;
                }
                case kFmtL8: {
                    r = g = b = row[x];
                    break;
                }
                case kFmtA8L8: {
                    const std::uint16_t px = reinterpret_cast<const std::uint16_t*>(row)[x];
                    r = g = b = static_cast<std::uint8_t>(px & 0xFFu);
                    a = static_cast<std::uint8_t>((px >> 8) & 0xFFu);
                    break;
                }
                default: break;
            }
            out[x * 4 + 0] = r;
            out[x * 4 + 1] = g;
            out[x * 4 + 2] = b;
            out[x * 4 + 3] = a;
        }
    }
}

std::int32_t UploadTextureImpl(void*, void* texture, std::uint32_t level, const void* pixels,
                               std::uint32_t pitch, std::uint32_t width, std::uint32_t height,
                               std::uint32_t format) {
    if (!texture || !pixels || level != 0) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    const GLuint name = static_cast<GLuint>(reinterpret_cast<std::uintptr_t>(texture));
    glBindTexture(GL_TEXTURE_2D, name);
    if (format == kFmtDXT1 || format == kFmtDXT3 || format == kFmtDXT5) {
        GLint compressed = 0;
        glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &compressed);
        GLint formats[64] = {};
        if (compressed > 0 && compressed <= 64) glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats);
        const bool dxt1 = format == kFmtDXT1;
        GLint wanted = dxt1 ? 0x83F0 : (format == kFmtDXT3 ? 0x83F2 : 0x83F3);   // S3TC
        bool supported = false;
        for (GLint i = 0; i < compressed && i < 64; ++i)
            if (formats[i] == wanted) supported = true;
        if (!supported) {
            SetStatus("GLES: textura DXT sem EXT_texture_compression_s3tc (recusada)");
            return static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
        }
        const GLsizei blocksW = static_cast<GLsizei>((width + 3u) / 4u);
        const GLsizei blocksH = static_cast<GLsizei>((height + 3u) / 4u);
        const GLsizei bytes = blocksW * blocksH * (dxt1 ? 8 : 16);
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, wanted, static_cast<GLsizei>(width),
                               static_cast<GLsizei>(height), 0, bytes, pixels);
        LogGl("uploadTextureDXT");
        return glGetError() == GL_NO_ERROR ? static_cast<std::int32_t>(kD3D_OK)
                                           : static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    }
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 4u;
    std::uint8_t* rgba = static_cast<std::uint8_t*>(std::malloc(bytes));
    if (!rgba) return static_cast<std::int32_t>(kD3DERR_OUTOFVIDEOMEMORY);
    ExpandToRgba(format, static_cast<const std::uint8_t*>(pixels), width, height, pitch, rgba);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                    GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    std::free(rgba);
    const GLenum error = glGetError();
    LogGl("uploadTexture");
    return error == GL_NO_ERROR ? static_cast<std::int32_t>(kD3D_OK)
                                : static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
}

void DestroyTextureImpl(void*, void* texture) {
    if (!texture) return;
    GLuint name = static_cast<GLuint>(reinterpret_cast<std::uintptr_t>(texture));
    glDeleteTextures(1, &name);
}


// ---------------------------------------------------------------------------
// Programas de shader (GLSL ES 3.2 gerado pelo tradutor D3D9)
// ---------------------------------------------------------------------------
struct GlesShaderProgram {
    GLuint program = 0;
    GLuint vao = 0;
    GLuint streamVbo[8] = {};
    GLuint indexVbo = 0;
    GLint uVertexConstants = -1;
    GLint uPixelConstants = -1;
    GLint samplers[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    Win32D3D9ShaderAttribute attributes[16] = {};
    std::uint32_t attributeCount = 0;
};

struct GlAttrFormat {
    GLint components = 4;
    GLenum type = GL_FLOAT;
    GLboolean normalized = GL_FALSE;
};

bool MapDeclType(std::uint32_t type, GlAttrFormat* out) {
    switch (type) {
        case 0: out->components = 1; out->type = GL_FLOAT; out->normalized = GL_FALSE; return true;
        case 1: out->components = 2; out->type = GL_FLOAT; out->normalized = GL_FALSE; return true;
        case 2: out->components = 3; out->type = GL_FLOAT; out->normalized = GL_FALSE; return true;
        case 3: out->components = 4; out->type = GL_FLOAT; out->normalized = GL_FALSE; return true;
        case 4: out->components = 4; out->type = GL_UNSIGNED_BYTE; out->normalized = GL_TRUE; return true;   // D3DCOLOR (BGRA)
        case 5: out->components = 4; out->type = GL_UNSIGNED_BYTE; out->normalized = GL_FALSE; return true;  // UBYTE4
        case 6: out->components = 2; out->type = GL_SHORT; out->normalized = GL_FALSE; return true;
        case 7: out->components = 4; out->type = GL_SHORT; out->normalized = GL_FALSE; return true;
        case 8: out->components = 4; out->type = GL_UNSIGNED_BYTE; out->normalized = GL_TRUE; return true;
        case 9: out->components = 2; out->type = GL_SHORT; out->normalized = GL_TRUE; return true;
        case 10: out->components = 4; out->type = GL_SHORT; out->normalized = GL_TRUE; return true;
        case 11: out->components = 2; out->type = GL_UNSIGNED_SHORT; out->normalized = GL_TRUE; return true;
        case 12: out->components = 4; out->type = GL_UNSIGNED_SHORT; out->normalized = GL_TRUE; return true;
        case 15: out->components = 2; out->type = GL_HALF_FLOAT; out->normalized = GL_FALSE; return true;
        case 16: out->components = 4; out->type = GL_HALF_FLOAT; out->normalized = GL_FALSE; return true;
        default: return false;   // UDEC3/DEC3N e tipos exoticos: recusa honesta
    }
}

// D3DCOLOR chega como BGRA da memoria; o VS gerado usa _vN. Troca a declaracao
// por _vN_raw e adiciona "vec4 _vN = _vN_raw.bgra;" no inicio do main.
bool PatchVertexSource(const char* source, const Win32D3D9ShaderAttribute* attributes,
                       std::uint32_t count, std::string* out) {
    std::string text = source ? source : "";
    std::vector<std::string> prologue;
    for (std::uint32_t i = 0; i < count; ++i) {
        GlAttrFormat format;
        if (!MapDeclType(attributes[i].type, &format)) return false;
        if (attributes[i].type != 4) continue;
        const std::string name = "_v" + std::to_string(attributes[i].location);
        const std::string decl = "in vec4 " + name + ";";
        const std::size_t pos = text.find(decl);
        if (pos == std::string::npos) return false;
        text.replace(pos, decl.size(), "in vec4 " + name + "_raw;");
        prologue.push_back("  vec4 " + name + " = " + name + "_raw.bgra;");
    }
    if (!prologue.empty()) {
        const std::size_t mainPos = text.find("void main() {");
        if (mainPos == std::string::npos) return false;
        std::string insert = "\n";
        for (const auto& line : prologue) insert += line + "\n";
        text.insert(mainPos + std::strlen("void main() {"), insert);
    }
    *out = text;
    return true;
}

void* CreateShaderProgramImpl(void*, const Win32D3D9ShaderProgramDesc* desc, std::int32_t* outHr) {
    if (outHr) *outHr = static_cast<std::int32_t>(kD3DERR_NOTAVAILABLE);
    if (!g_state.ready || g_state.lost || !desc || !desc->vertexGlsl || !desc->fragmentGlsl)
        return nullptr;
    if (!desc->attributeCount || !desc->attributes) {
        SetStatus("GLES: programa sem atributos de vertice");
        return nullptr;
    }
    std::string vertexSource;
    if (!PatchVertexSource(desc->vertexGlsl, desc->attributes, desc->attributeCount, &vertexSource)) {
        SetStatus("GLES: tipo de elemento de vertice sem mapeamento para GLES 3.2");
        return nullptr;
    }
    GLuint vs = CompileShader(GL_VERTEX_SHADER, vertexSource.c_str());
    if (!vs) return nullptr;
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, desc->fragmentGlsl);
    if (!fs) { glDeleteShader(vs); return nullptr; }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512] = {};
        glGetProgramInfoLog(program, sizeof log - 1, nullptr, log);
        SetStatus(std::string("GLES: link do shader do jogo falhou: ") + log);
        glDeleteProgram(program);
        return nullptr;
    }
    auto* entry = new GlesShaderProgram();
    entry->program = program;
    entry->uVertexConstants = glGetUniformLocation(program, "_c");
    entry->uPixelConstants = glGetUniformLocation(program, "_pc");
    for (int i = 0; i < 8; ++i) {
        const std::string name = "_s" + std::to_string(i);
        entry->samplers[i] = glGetUniformLocation(program, name.c_str());
    }
    entry->attributeCount = desc->attributeCount > 16u ? 16u : desc->attributeCount;
    for (std::uint32_t i = 0; i < entry->attributeCount; ++i)
        entry->attributes[i] = desc->attributes[i];
    glGenVertexArrays(1, &entry->vao);
    glGenBuffers(8, entry->streamVbo);
    glGenBuffers(1, &entry->indexVbo);
    SetStatus("GLES: programa do jogo compilado");
    if (outHr) *outHr = static_cast<std::int32_t>(kD3D_OK);
    return entry;
}

void DestroyShaderProgramImpl(void*, void* handle) {
    auto* entry = static_cast<GlesShaderProgram*>(handle);
    if (!entry) return;
    if (g_state.ready) {
        if (entry->indexVbo) glDeleteBuffers(1, &entry->indexVbo);
        glDeleteBuffers(8, entry->streamVbo);
        if (entry->vao) glDeleteVertexArrays(1, &entry->vao);
        if (entry->program) glDeleteProgram(entry->program);
    }
    delete entry;
}

void ApplyDrawState(std::uint32_t alphaBlend, std::uint32_t srcBlend, std::uint32_t dstBlend,
                    std::uint32_t zEnable, std::uint32_t zWrite, std::uint32_t cullMode) {
    if (alphaBlend) {
        glEnable(GL_BLEND);
        glBlendFunc(ToGlBlend(srcBlend), ToGlBlend(dstBlend));
    } else {
        glDisable(GL_BLEND);
    }
    if (zEnable) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(zWrite ? GL_TRUE : GL_FALSE);
    } else {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
    }
    if (cullMode == 1) {
        glDisable(GL_CULL_FACE);
    } else {
        glEnable(GL_CULL_FACE);
        glCullFace(cullMode == 2 ? GL_FRONT : GL_BACK);
    }
}

std::int32_t DrawShaderImpl(void*, void* handle, const Win32D3D9ShaderDrawPacket* packet) {
    auto* entry = static_cast<GlesShaderProgram*>(handle);
    if (!entry || !packet) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
    if (!g_state.ready || g_state.lost) return static_cast<std::int32_t>(kD3DERR_DEVICELOST);
    if (!entry->program || !packet->streams || !packet->streamBytes) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);

    glBindFramebuffer(GL_FRAMEBUFFER, g_state.fbo);
    glViewport(0, 0, static_cast<GLsizei>(g_device.width), static_cast<GLsizei>(g_device.height));
    glUseProgram(entry->program);

    if (entry->uVertexConstants >= 0 && packet->vertexConstants && packet->vertexConstantCount) {
        const std::uint32_t count = packet->vertexConstantCount > 256u ? 256u : packet->vertexConstantCount;
        glUniform4fv(entry->uVertexConstants, static_cast<GLsizei>(count), packet->vertexConstants);
    }
    if (entry->uPixelConstants >= 0 && packet->pixelConstants && packet->pixelConstantCount) {
        const std::uint32_t count = packet->pixelConstantCount > 256u ? 256u : packet->pixelConstantCount;
        glUniform4fv(entry->uPixelConstants, static_cast<GLsizei>(count), packet->pixelConstants);
    }
    for (std::uint32_t stage = 0; stage < 8u; ++stage) {
        if (!packet->textures[stage]) continue;
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(stage));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(reinterpret_cast<std::uintptr_t>(packet->textures[stage])));
        if (entry->samplers[stage] >= 0)
            glUniform1i(entry->samplers[stage], static_cast<GLint>(stage));
    }

    ApplyDrawState(packet->alphaBlend, packet->srcBlend, packet->dstBlend, packet->zEnable,
                   packet->zWrite, packet->cullMode);

    glBindVertexArray(entry->vao);
    bool uploaded[8] = {};
    for (std::uint32_t i = 0; i < entry->attributeCount; ++i) {
        const Win32D3D9ShaderAttribute& attr = entry->attributes[i];
        GlAttrFormat format;
        if (!MapDeclType(attr.type, &format) || attr.stream >= 8u) return static_cast<std::int32_t>(kD3DERR_INVALIDCALL);
        if (!uploaded[attr.stream]) {
            glBindBuffer(GL_ARRAY_BUFFER, entry->streamVbo[attr.stream]);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(packet->streamBytes[attr.stream]),
                         packet->streams[attr.stream], GL_STREAM_DRAW);
            uploaded[attr.stream] = true;
        }
        glEnableVertexAttribArray(attr.location);
        glVertexAttribPointer(attr.location, format.components, format.type, format.normalized,
                              static_cast<GLsizei>(attr.stride),
                              reinterpret_cast<const void*>(static_cast<std::uintptr_t>(attr.offset)));
    }

    if (packet->indices && packet->indexCount) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, entry->indexVbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(packet->indexCount) * static_cast<GLsizeiptr>(sizeof(std::uint32_t)),
                     packet->indices, GL_STREAM_DRAW);
        glDrawElements(ToGlPrimitive(packet->primitiveType), static_cast<GLsizei>(packet->indexCount),
                       GL_UNSIGNED_INT, nullptr);
    } else {
        glDrawArrays(ToGlPrimitive(packet->primitiveType), static_cast<GLint>(packet->startVertex),
                     static_cast<GLsizei>(packet->vertexCount));
    }
    glBindVertexArray(0);
    LogGl("drawShader");
    return static_cast<std::int32_t>(kD3D_OK);
}

void FillBackend() {
    g_backend.name = "gles32-egl";
    g_backend.caps = g_state.caps.bytes;
    g_backend.capsBytes = 304;
    g_backend.displayWidth = g_device.width;
    g_backend.displayHeight = g_device.height;
    g_backend.refreshRate = 60;
    g_backend.displayFormat = 22;
    g_backend.createDevice = &CreateDeviceImpl;
    g_backend.destroyDevice = &DestroyDeviceImpl;
    g_backend.reset = &ResetImpl;
    g_backend.beginScene = &BeginSceneImpl;
    g_backend.endScene = &EndSceneImpl;
    g_backend.clear = &ClearImpl;
    g_backend.present = &PresentImpl;
    g_backend.createTexture = &CreateTextureImpl;
    g_backend.uploadTexture = &UploadTextureImpl;
    g_backend.destroyTexture = &DestroyTextureImpl;
    g_backend.draw = &DrawImpl;
    g_backend.createShaderProgram = &CreateShaderProgramImpl;
    g_backend.destroyShaderProgram = &DestroyShaderProgramImpl;
    g_backend.drawShader = &DrawShaderImpl;
}

bool InitializeInternal(void* nativeWindow, int width, int height) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.ready) return true;
    if (width <= 0 || height <= 0) {
        SetStatus("GLES: dimensoes invalidas para inicializar");
        return false;
    }
    const EGLint configAttribs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                    EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                                    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                                    EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
                                    EGL_NONE};
    EGLint chosen = 0;
    if (!CreateContext(configAttribs, &chosen)) return false;
    if (!CreateSurface(nativeWindow, width, height)) return false;
    if (!CreatePipeline()) return false;
    const char* extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    if (extensions && std::strstr(extensions, "GL_EXT_texture_compression_s3tc")) g_state.s3tc = true;
    BuildCaps();
    FillBackend();
    g_state.ready = true;
    g_state.lost = false;
    if (!g_backendRegistered) {
        Win32D3D9_RegisterBackend(&g_backend);
        g_backendRegistered = true;
    }
    GLES_LOG("[gles] backend registrado e pronto");
    return true;
}

}   // namespace

extern "C" {

bool Pes17Gles_Initialize(void* nativeWindow, int width, int height) {
    return InitializeInternal(nativeWindow, width, height);
}

bool Pes17Gles_OnSurfaceChanged(void* nativeWindow, int width, int height) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_state.ready) return InitializeInternal(nativeWindow, width, height);
    if (g_state.surface != EGL_NO_SURFACE) {
        eglMakeCurrent(g_state.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(g_state.display, g_state.surface);
        g_state.surface = EGL_NO_SURFACE;
    }
    if (!CreateSurface(nativeWindow, width, height)) return false;
    if (!CreateBackbuffer(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height))) return false;
    g_state.lost = false;
    return true;
}

void Pes17Gles_OnSurfaceLost() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.surface != EGL_NO_SURFACE) {
        eglMakeCurrent(g_state.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(g_state.display, g_state.surface);
        g_state.surface = EGL_NO_SURFACE;
    }
    g_state.lost = true;
    SetStatus("GLES: surface destruida (D3DERR_DEVICELOST ate nova surface)");
}

void Pes17Gles_Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.fbo) glDeleteFramebuffers(1, &g_state.fbo);
    if (g_state.colorTex) glDeleteTextures(1, &g_state.colorTex);
    if (g_state.depthRb) glDeleteRenderbuffers(1, &g_state.depthRb);
    if (g_state.program) glDeleteProgram(g_state.program);
    if (g_state.vao) glDeleteVertexArrays(1, &g_state.vao);
    if (g_state.vbo) glDeleteBuffers(1, &g_state.vbo);
    g_state.fbo = g_state.colorTex = g_state.depthRb = g_state.program = g_state.vao = g_state.vbo = 0;
    if (g_state.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_state.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_state.surface != EGL_NO_SURFACE) eglDestroySurface(g_state.display, g_state.surface);
        if (g_state.context != EGL_NO_CONTEXT) eglDestroyContext(g_state.display, g_state.context);
        eglTerminate(g_state.display);
    }
    g_state.surface = EGL_NO_SURFACE;
    g_state.context = EGL_NO_CONTEXT;
    g_state.display = EGL_NO_DISPLAY;
    g_state.ready = false;
    SetStatus("GLES: encerrado");
}

bool Pes17Gles_IsReady() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_state.ready && !g_state.lost;
}

const Win32D3D9Backend* Pes17Gles_Backend() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_state.ready ? &g_backend : nullptr;
}

const char* Pes17Gles_Status() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status.c_str();
}

std::uint32_t Pes17Gles_Presents() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_state.presents;
}

bool Pes17Gles_SelfTest(std::uint32_t rgba) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_state.ready || g_state.lost || !g_state.fbo) return false;
    ClearImpl(nullptr, 0x1u, rgba, 1.0f, 0, nullptr, 0);
    return PresentImpl(nullptr, nullptr, nullptr, 0, nullptr) == 0;
}

}   // extern "C"

#endif   // __ANDROID__
