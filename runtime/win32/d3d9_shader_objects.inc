// ============================================================================
// d3d9_shader_objects.inc - IDirect3DVertexShader9 / IDirect3DPixelShader9 /
//                           IDirect3DVertexDeclaration9 no runtime guest
//
// Incluido por d3d9_guest.cpp dentro do namespace anonimo. O bytecode entregue
// pelo jogo e copiado para o heap guest e traduzido para GLSL ES 3.2 por
// pes17::d3d9::Translate; falha de traducao devolve D3DERR_INVALIDCALL com o
// motivo real no log (nunca um shader aproximado em silencio).
// ============================================================================

constexpr std::uint32_t kMaxShaderTokens = 8192u;

struct D3D9Shader : Win32ComObject {
    std::uint32_t device = 0;
    bool vertex = true;
    std::uint32_t code = 0;      // bytecode copiado no heap guest
    std::uint32_t tokens = 0;
    std::uint32_t bytes = 0;
    pes17::d3d9::ShaderTranslation translation;
};

struct VertexElement9 {
    std::uint16_t stream = 0;
    std::uint16_t offset = 0;
    std::uint8_t type = 0;
    std::uint8_t method = 0;
    std::uint8_t usage = 0;
    std::uint8_t usageIndex = 0;
};

struct D3D9VertexDecl : Win32ComObject {
    std::uint32_t device = 0;
    std::vector<VertexElement9> elements;
};

void shader_Destroy(Win32ComObject* base) {
    auto* shader = dynamic_cast<D3D9Shader*>(base);
    if (shader && shader->code) Win32_GuestFree(shader->code, shader->bytes);
    delete base;
}

D3D9Shader* ShaderOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9Shader*>(object) : nullptr;
}

std::uint32_t shader_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t shader_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t shader_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t shader_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9Shader* shader = ShaderOf(self);
    if (!shader || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(shader->device);
    if (!dev) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, shader->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

// GetFunction(void* pData, UINT* pSizeOfData): copia o bytecode original.
std::uint32_t shader_GetFunction(std::uint32_t self, std::uint32_t data, std::uint32_t sizeOut) {
    D3D9Shader* shader = ShaderOf(self);
    if (!shader || !GuestWritable(sizeOut, 4)) return D3DERR_INVALIDCALL_;
    std::uint32_t capacity = 0;
    if (!ReadGuest(sizeOut, &capacity, 4)) return D3DERR_INVALIDCALL_;
    if (data) {
        // D3D9 real: buffer menor que o bytecode e recusado.
        if (capacity < shader->bytes) return D3DERR_INVALIDCALL_;
        if (!GuestWritable(data, shader->bytes)) return D3DERR_INVALIDCALL_;
        void* src = Win32_GuestToHost(shader->code);
        if (!src) return D3DERR_INVALIDCALL_;
        std::memcpy(Win32_GuestToHost(data), src, shader->bytes);
    }
    return WriteGuest32(sizeOut, shader->bytes) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

// ---------------------------------------------------------------------------
// Criacao do objeto de shader (slot 91 = CreateVertexShader, 106 = pixel)
// ---------------------------------------------------------------------------
std::uint32_t CreateShaderObject(std::uint32_t self, std::uint32_t function, std::uint32_t out,
                                 bool vertex) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    WriteGuest32(out, 0);
    if (!function || !GuestReadable(function, 4)) return D3DERR_INVALIDCALL_;

    std::vector<std::uint32_t> tokens;
    std::uint32_t total = 0;
    for (std::uint32_t offset = 0; offset < kMaxShaderTokens; offset += 256u) {
        std::uint32_t chunk[256] = {};
        const std::uint32_t want = std::min<std::uint32_t>(256u, kMaxShaderTokens - offset);
        if (!ReadGuest(function + offset * 4u, chunk, want * 4u)) break;
        tokens.insert(tokens.end(), chunk, chunk + want);
        total = pes17::d3d9::BytecodeTokenCount(tokens.data(),
                                               static_cast<std::uint32_t>(tokens.size()));
        if (total) break;
    }
    if (!total) {
        Win32_Log("[d3d9] %s: bytecode invalido/truncado em 0x%08X",
                  vertex ? "CreateVertexShader" : "CreatePixelShader", function);
        return D3DERR_INVALIDCALL_;
    }
    tokens.resize(total);

    const auto translation = pes17::d3d9::Translate(tokens.data(), total, vertex);
    if (!translation.ok) {
        Win32_Log("[d3d9] %s: 0x%08X nao traduzivel: %s",
                  vertex ? "CreateVertexShader" : "CreatePixelShader", function,
                  translation.error.c_str());
        return D3DERR_INVALIDCALL_;
    }

    InitClasses();
    auto* shader = new D3D9Shader();
    shader->device = self;
    shader->vertex = vertex;
    shader->tokens = total;
    shader->bytes = total * 4u;
    shader->translation = translation;
    shader->code = Win32_GuestAlloc(shader->bytes);
    if (!shader->code) {
        delete shader;
        return E_OUTOFMEMORY;
    }
    std::memcpy(Win32_GuestToHost(shader->code), tokens.data(), shader->bytes);
    shader->destroy = shader_Destroy;
    const std::uint32_t guest = Win32Com_Wrap(shader, vertex ? &g_vertexShaderClass
                                                            : &g_pixelShaderClass, 0);
    if (!guest) {
        shader_Destroy(shader);
        return E_OUTOFMEMORY;
    }
    Win32_Log("[d3d9] %s criado: vs/ps %u_%u, %u tokens, %u constantes, %u entradas",
              vertex ? "vertex shader" : "pixel shader", translation.versionMajor,
              translation.versionMinor, total, translation.constantRegisters,
              static_cast<std::uint32_t>(translation.inputs.size()));
    WriteGuest32(out, guest);
    return D3D_OK_;
}

std::uint32_t device_CreateVertexShader(std::uint32_t self, std::uint32_t function,
                                        std::uint32_t out) {
    return CreateShaderObject(self, function, out, true);
}

std::uint32_t device_CreatePixelShader(std::uint32_t self, std::uint32_t function,
                                       std::uint32_t out) {
    return CreateShaderObject(self, function, out, false);
}

// ---------------------------------------------------------------------------
// Constantes de shader (Set/GetVertexShaderConstantF, Set/GetPixelShaderConstantF)
// ---------------------------------------------------------------------------
std::uint32_t SetShaderConstants(std::uint32_t self, std::uint32_t start, std::uint32_t data,
                                 std::uint32_t count, bool vertex) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (count > 256u || start >= 256u || start + count > 256u) return D3DERR_INVALIDCALL_;
    if (count == 0) return D3D_OK_;
    if (!GuestReadable(data, count * 16u)) return D3DERR_INVALIDCALL_;
    float* target = vertex ? &dev->vertexConstants[0][0] : &dev->pixelConstants[0][0];
    std::memcpy(target + start * 4u, Win32_GuestToHost(data), count * 16u);
    std::uint32_t& used = vertex ? dev->vertexConstantUsed : dev->pixelConstantUsed;
    used = std::max<std::uint32_t>(used, start + count);
    return D3D_OK_;
}

std::uint32_t GetShaderConstants(std::uint32_t self, std::uint32_t start, std::uint32_t data,
                                 std::uint32_t count, bool vertex) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (count > 256u || start >= 256u || start + count > 256u) return D3DERR_INVALIDCALL_;
    if (count == 0) return D3D_OK_;
    if (!GuestWritable(data, count * 16u)) return D3DERR_INVALIDCALL_;
    const float* source = vertex ? &dev->vertexConstants[0][0] : &dev->pixelConstants[0][0];
    std::memcpy(Win32_GuestToHost(data), source + start * 4u, count * 16u);
    return D3D_OK_;
}

std::uint32_t device_SetVertexShaderConstantF(std::uint32_t self, std::uint32_t start,
                                              std::uint32_t data, std::uint32_t count) {
    return SetShaderConstants(self, start, data, count, true);
}

std::uint32_t device_GetVertexShaderConstantF(std::uint32_t self, std::uint32_t start,
                                              std::uint32_t data, std::uint32_t count) {
    return GetShaderConstants(self, start, data, count, true);
}

std::uint32_t device_SetPixelShaderConstantF(std::uint32_t self, std::uint32_t start,
                                             std::uint32_t data, std::uint32_t count) {
    return SetShaderConstants(self, start, data, count, false);
}

std::uint32_t device_GetPixelShaderConstantF(std::uint32_t self, std::uint32_t start,
                                             std::uint32_t data, std::uint32_t count) {
    return GetShaderConstants(self, start, data, count, false);
}

// ---------------------------------------------------------------------------
// IDirect3DVertexDeclaration9
// ---------------------------------------------------------------------------
D3D9VertexDecl* DeclOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9VertexDecl*>(object) : nullptr;
}

std::uint32_t decl_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    if (GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t decl_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t decl_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t decl_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9VertexDecl* decl = DeclOf(self);
    if (!decl || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(decl->device);
    if (!dev) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, decl->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t decl_GetDeclaration(std::uint32_t self, std::uint32_t data, std::uint32_t sizeOut) {
    D3D9VertexDecl* decl = DeclOf(self);
    if (!decl || !GuestWritable(sizeOut, 4)) return D3DERR_INVALIDCALL_;
    const std::uint32_t bytes = static_cast<std::uint32_t>(decl->elements.size() * 8u + 8u);
    std::uint32_t capacity = 0;
    if (!ReadGuest(sizeOut, &capacity, 4)) return D3DERR_INVALIDCALL_;
    if (data) {
        if (capacity < bytes || !GuestWritable(data, bytes)) return D3DERR_INVALIDCALL_;
        auto* out = static_cast<std::uint8_t*>(Win32_GuestToHost(data));
        for (std::size_t i = 0; i < decl->elements.size(); ++i) {
            const VertexElement9& e = decl->elements[i];
            std::memcpy(out + i * 8u + 0, &e.stream, 2);
            std::memcpy(out + i * 8u + 2, &e.offset, 2);
            out[i * 8u + 4] = e.type;
            out[i * 8u + 5] = e.method;
            out[i * 8u + 6] = e.usage;
            out[i * 8u + 7] = e.usageIndex;
        }
        // terminador D3DDECL_END(): stream = 0xFF, resto zero
        std::uint8_t end[8] = {0xFF, 0x00, 0, 0, 0, 0, 0, 0};
        std::memcpy(out + decl->elements.size() * 8u, end, sizeof end);
    }
    return WriteGuest32(sizeOut, bytes) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

// ---------------------------------------------------------------------------
// Tabelas das classes de shader/declaracao
// ---------------------------------------------------------------------------
GuestThunkFn g_vertexShaderMethods[5];
GuestThunkFn g_pixelShaderMethods[5];
GuestThunkFn g_vertexDeclMethods[5];
const char* const kShaderNames[5] = {"QueryInterface", "AddRef", "Release", "GetDevice",
                                     "GetFunction"};
const std::uint8_t kShaderArgs[5] = {3, 1, 1, 2, 2};
const char* const kDeclNames[5] = {"QueryInterface", "AddRef", "Release", "GetDevice",
                                   "GetDeclaration"};

void InitShaderClasses() {
    for (auto& method : g_vertexShaderMethods) method = nullptr;
    for (auto& method : g_pixelShaderMethods) method = nullptr;
    for (auto& method : g_vertexDeclMethods) method = nullptr;
    GuestThunkFn* tables[2] = {g_vertexShaderMethods, g_pixelShaderMethods};
    for (GuestThunkFn* table : tables) {
        table[0] = WIN32_COM_THUNK(shader_QueryInterface);
        table[1] = WIN32_COM_THUNK(shader_AddRef);
        table[2] = WIN32_COM_THUNK(shader_Release);
        table[3] = WIN32_COM_THUNK(shader_GetDevice);
        table[4] = WIN32_COM_THUNK(shader_GetFunction);
    }
    g_vertexShaderClass.name = "IDirect3DVertexShader9";
    g_vertexShaderClass.count = 5;
    g_vertexShaderClass.methodNames = kShaderNames;
    g_vertexShaderClass.argCounts = kShaderArgs;
    g_vertexShaderClass.methods = g_vertexShaderMethods;
    g_pixelShaderClass = g_vertexShaderClass;
    g_pixelShaderClass.name = "IDirect3DPixelShader9";
    g_pixelShaderClass.methods = g_pixelShaderMethods;

    g_vertexDeclMethods[0] = WIN32_COM_THUNK(decl_QueryInterface);
    g_vertexDeclMethods[1] = WIN32_COM_THUNK(decl_AddRef);
    g_vertexDeclMethods[2] = WIN32_COM_THUNK(decl_Release);
    g_vertexDeclMethods[3] = WIN32_COM_THUNK(decl_GetDevice);
    g_vertexDeclMethods[4] = WIN32_COM_THUNK(decl_GetDeclaration);
    g_vertexDeclClass.name = "IDirect3DVertexDeclaration9";
    g_vertexDeclClass.count = 5;
    g_vertexDeclClass.methodNames = kDeclNames;
    g_vertexDeclClass.argCounts = kShaderArgs;
    g_vertexDeclClass.methods = g_vertexDeclMethods;
}

std::uint32_t device_CreateVertexDeclaration(std::uint32_t self, std::uint32_t elements,
                                             std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    WriteGuest32(out, 0);
    if (!elements) return D3DERR_INVALIDCALL_;

    std::vector<VertexElement9> parsed;
    for (std::uint32_t i = 0; i < 64u; ++i) {
        std::uint8_t raw[8] = {};
        if (!ReadGuest(elements + i * 8u, raw, sizeof raw)) return D3DERR_INVALIDCALL_;
        VertexElement9 e{};
        std::memcpy(&e.stream, raw + 0, 2);
        std::memcpy(&e.offset, raw + 2, 2);
        e.type = raw[4];
        e.method = raw[5];
        e.usage = raw[6];
        e.usageIndex = raw[7];
        if (e.stream == 0xFFu) break;   // D3DDECL_END()
        parsed.push_back(e);
    }
    if (parsed.empty()) {
        Win32_Log("[d3d9] CreateVertexDeclaration: lista vazia em 0x%08X", elements);
        return D3DERR_INVALIDCALL_;
    }

    InitClasses();
    auto* decl = new D3D9VertexDecl();
    decl->device = self;
    decl->elements = parsed;
    const std::uint32_t guest = Win32Com_Wrap(decl, &g_vertexDeclClass, 0);
    if (!guest) {
        delete decl;
        return E_OUTOFMEMORY;
    }
    Win32_Log("[d3d9] vertex declaration criada: %u elementos", 
              static_cast<std::uint32_t>(parsed.size()));
    WriteGuest32(out, guest);
    return D3D_OK_;
}
