// ============================================================================
// d3d9_draw.inc - Recursos e caminho de desenho do IDirect3DDevice9
//
// Incluido por d3d9_guest.cpp dentro do namespace anonimo, para compartilhar os
// tipos/host helpers de la. O FVF e decodificado AQUI: o backend recebe sempre
// Win32D3D9Vertex (posicao, cor, uv) e nao precisa entender D3DFVF.
//
// Todo metodo que o backend ainda nao suporta devolve D3DERR_NOTAVAILABLE ou
// E_NOTIMPL com log; nenhum caminho devolve sucesso sem trabalho real.
// ============================================================================

constexpr std::uint32_t D3DFVF_XYZ_ = 0x002u;
constexpr std::uint32_t D3DFVF_XYZRHW_ = 0x004u;
constexpr std::uint32_t D3DFVF_NORMAL_ = 0x010u;
constexpr std::uint32_t D3DFVF_PSIZE_ = 0x020u;
constexpr std::uint32_t D3DFVF_DIFFUSE_ = 0x040u;
constexpr std::uint32_t D3DFVF_SPECULAR_ = 0x080u;
constexpr std::uint32_t D3DFVF_TEXCOUNT_MASK_ = 0xF00u;
constexpr std::uint32_t D3DFVF_TEXCOUNT_SHIFT_ = 8u;

constexpr std::uint32_t D3DPT_POINTLIST_ = 1u;
constexpr std::uint32_t D3DPT_LINELIST_ = 2u;
constexpr std::uint32_t D3DPT_LINESTRIP_ = 3u;
constexpr std::uint32_t D3DPT_TRIANGLELIST_ = 4u;
constexpr std::uint32_t D3DPT_TRIANGLESTRIP_ = 5u;
constexpr std::uint32_t D3DPT_TRIANGLEFAN_ = 6u;

constexpr std::uint32_t D3DRS_ZENABLE_ = 7u;
constexpr std::uint32_t D3DRS_ZWRITEENABLE_ = 14u;
constexpr std::uint32_t D3DRS_SRCBLEND_ = 19u;
constexpr std::uint32_t D3DRS_DSTBLEND_ = 20u;
constexpr std::uint32_t D3DRS_CULLMODE_ = 22u;
constexpr std::uint32_t D3DRS_ALPHABLENDENABLE_ = 27u;
constexpr std::uint32_t D3DRS_LIGHTING_ = 137u;

constexpr std::uint32_t D3DTS_VIEW_ = 2u;
constexpr std::uint32_t D3DTS_PROJECTION_ = 3u;
constexpr std::uint32_t D3DTS_WORLD_ = 256u;

constexpr std::uint32_t D3DFMT_INDEX16_ = 101u;
constexpr std::uint32_t D3DFMT_INDEX32_ = 102u;

constexpr std::uint32_t D3DRTYPE_SURFACE_ = 1u;
constexpr std::uint32_t D3DRTYPE_TEXTURE_ = 3u;
constexpr std::uint32_t D3DRTYPE_VERTEXBUFFER_ = 5u;
constexpr std::uint32_t D3DRTYPE_INDEXBUFFER_ = 6u;

std::uint32_t DispatchShaderDraw(D3D9Device* dev, std::uint32_t primitiveType,
                                 std::uint32_t startVertex, std::uint32_t vertexCount,
                                 std::uint32_t startIndex, std::uint32_t indexCount,
                                 std::uint32_t baseVertex, bool indexed);

std::uint32_t g_drawCalls = 0;
std::uint32_t g_drawnVertices = 0;

struct D3D9Texture;
struct D3D9Buffer;
void surface_Destroy(Win32ComObject* object);
void InitClasses();

Win32ComClass g_textureClass;
Win32ComClass g_vertexBufferClass;
Win32ComClass g_indexBufferClass;

struct D3D9Texture : Win32ComObject {
    std::uint32_t device = 0;
    std::uint32_t width = 0, height = 0;
    std::uint32_t levels = 1;
    std::uint32_t format = 0, usage = 0, pool = 0;
    std::uint32_t pitch = 0;
    std::uint32_t buffer = 0;          // memoria guest com os pixels do nivel 0
    std::uint32_t bytes = 0;
    bool locked = false;
    void* handle = nullptr;            // textura do backend
    void* backendDevice = nullptr;     // ctx do device no momento da criacao
    const Win32D3D9Backend* backend = nullptr;
    std::uint32_t surfaceLevels[8] = {};
};

struct D3D9Buffer : Win32ComObject {
    std::uint32_t device = 0;
    std::uint32_t bytes = 0;           // tamanho pedido pelo jogo
    std::uint32_t length = 0;          // tamanho alocado em memoria guest
    std::uint32_t fvf = 0;
    std::uint32_t format = 0;          // formato de indice (D3DFMT_INDEX16/32)
    std::uint32_t usage = 0, pool = 0;
    std::uint32_t buffer = 0;          // memoria guest
    bool locked = false;
    bool isIndex = false;
};

// ---------------------------------------------------------------------------
// Layout de FVF
// ---------------------------------------------------------------------------
struct VertexLayout {
    bool rhw = false;
    bool diffuse = false;
    bool hasUV = false;
    std::uint32_t stride = 0;
    std::uint32_t colorOffset = 0;
    std::uint32_t uvOffset = 0;
};

std::uint32_t FormatBytesPerPixel(std::uint32_t format) {
    switch (format) {
        case D3DFMT_A8R8G8B8_:
        case D3DFMT_X8R8G8B8_: return 4;
        case D3DFMT_R5G6B5_:
        case D3DFMT_A1R5G5B5_:
        case D3DFMT_A4R4G4B4_:
        case D3DFMT_A8L8_: return 2;
        case D3DFMT_A8_:
        case D3DFMT_L8_: return 1;
        default: return 0;
    }
}

bool IsDxt(std::uint32_t format) {
    return format == D3DFMT_DXT1_ || format == D3DFMT_DXT3_ || format == D3DFMT_DXT5_;
}

std::uint32_t FormatPitch(std::uint32_t format, std::uint32_t width) {
    if (IsDxt(format)) {
        const std::uint32_t blockBytes = format == D3DFMT_DXT1_ ? 8u : 16u;
        const std::uint32_t blocks = (width + 3u) / 4u;
        return (blocks ? blocks : 1u) * blockBytes;
    }
    return FormatBytesPerPixel(format) * width;
}

bool DecodeFvf(std::uint32_t fvf, VertexLayout* out) {
    if (!fvf) return false;
    VertexLayout layout;
    std::uint32_t offset = 0;
    if (fvf & D3DFVF_XYZ_) {
        offset += 3u * 4u;
    } else if (fvf & D3DFVF_XYZRHW_) {
        layout.rhw = true;
        offset += 4u * 4u;
    } else {
        return false;   // posicao transformada/nao suportada
    }
    if (fvf & D3DFVF_NORMAL_) offset += 3u * 4u;
    if (fvf & D3DFVF_PSIZE_) offset += 4u;
    if (fvf & D3DFVF_DIFFUSE_) {
        layout.diffuse = true;
        layout.colorOffset = offset;
        offset += 4u;
    }
    if (fvf & D3DFVF_SPECULAR_) offset += 4u;
    const std::uint32_t texCount = (fvf & D3DFVF_TEXCOUNT_MASK_) >> D3DFVF_TEXCOUNT_SHIFT_;
    for (std::uint32_t i = 0; i < texCount; ++i) {
        if (i == 0) {
            layout.hasUV = true;
            layout.uvOffset = offset;
        }
        offset += 2u * 4u;   // apenas TEXCOORD com 2 floats (formatoFVF padrao)
    }
    layout.stride = offset;
    *out = layout;
    return layout.stride != 0;
}

bool ReadCanonicalVertex(const std::uint8_t* stream, std::uint32_t streamBytes, std::uint32_t offset,
                         const VertexLayout& layout, Win32D3D9Vertex* out) {
    if (!stream || offset > streamBytes || streamBytes - offset < layout.stride) return false;
    const std::uint8_t* base = stream + offset;
    const float* pos = reinterpret_cast<const float*>(base);
    out->x = pos[0];
    out->y = pos[1];
    out->z = pos[2];
    out->w = layout.rhw ? pos[3] : 1.0f;
    out->r = out->g = out->b = out->a = 1.0f;
    if (layout.diffuse) {
        std::uint32_t color = 0;
        std::memcpy(&color, base + layout.colorOffset, sizeof color);
        out->a = static_cast<float>((color >> 24) & 0xFFu) / 255.0f;
        out->r = static_cast<float>((color >> 16) & 0xFFu) / 255.0f;
        out->g = static_cast<float>((color >> 8) & 0xFFu) / 255.0f;
        out->b = static_cast<float>(color & 0xFFu) / 255.0f;
    }
    out->u = out->v = 0.0f;
    if (layout.hasUV) {
        std::memcpy(&out->u, base + layout.uvOffset, 4);
        std::memcpy(&out->v, base + layout.uvOffset + 4u, 4);
    }
    return true;
}

void MultiplyMatrix(const float a[16], const float b[16], float out[16]) {
    float result[16];
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a[row * 4 + k] * b[k * 4 + col];
            result[row * 4 + col] = sum;
        }
    }
    std::memcpy(out, result, sizeof result);
}

void WorldViewProjection(const D3D9Device* dev, float out[16]) {
    float temp[16];
    MultiplyMatrix(dev->transforms[D3DTS_WORLD_], dev->transforms[D3DTS_VIEW_], temp);
    MultiplyMatrix(temp, dev->transforms[D3DTS_PROJECTION_], out);
}

// ---------------------------------------------------------------------------
// IDirect3DTexture9 (22 slots)
// ---------------------------------------------------------------------------
D3D9Texture* TextureOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9Texture*>(object) : nullptr;
}

std::uint32_t tex_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return E_INVALIDARG_;
    if (!GuestWritable(out, 4)) return E_INVALIDARG_;
    // Sem IID de textura exposto pelo guest; apenas IUnknown e aceito.
    if (GuidEqual(riid, kIID_IUnknown)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? D3D_OK_ : E_INVALIDARG_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t tex_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t tex_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t tex_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9Texture* texture = TextureOf(self);
    if (!texture || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(texture->device);
    if (!dev) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, texture->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t tex_GetType(std::uint32_t self) {
    return TextureOf(self) ? D3DRTYPE_TEXTURE_ : 0u;
}

std::uint32_t tex_GetLevelCount(std::uint32_t self) {
    D3D9Texture* texture = TextureOf(self);
    return texture ? texture->levels : 0u;
}

std::uint32_t tex_GetLevelDesc(std::uint32_t self, std::uint32_t level, std::uint32_t out) {
    D3D9Texture* texture = TextureOf(self);
    if (!texture || level >= texture->levels || !GuestWritable(out, sizeof(D3DSURFACE_DESC9)))
        return D3DERR_INVALIDCALL_;
    D3DSURFACE_DESC9 desc{};
    desc.Format = texture->format;
    desc.Type = D3DRTYPE_SURFACE_;
    desc.Usage = texture->usage;
    desc.Pool = texture->pool;
    desc.Width = texture->width;
    desc.Height = texture->height;
    return WriteGuest(out, &desc, sizeof desc) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t tex_LockRect(std::uint32_t self, std::uint32_t level, std::uint32_t outRect,
                           std::uint32_t flags) {
    (void)flags;
    D3D9Texture* texture = TextureOf(self);
    if (!texture) return D3DERR_INVALIDCALL_;
    if (level != 0) return D3DERR_NOTAVAILABLE_;   // so o nivel 0 tem memoria guest
    if (texture->locked || !texture->buffer) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(outRect, sizeof(D3DLOCKED_RECT9))) return D3DERR_INVALIDCALL_;
    D3DLOCKED_RECT9 lock{};
    lock.Pitch = static_cast<std::int32_t>(texture->pitch);
    lock.pBits = texture->buffer;
    if (!WriteGuest(outRect, &lock, sizeof lock)) return D3DERR_INVALIDCALL_;
    texture->locked = true;
    return D3D_OK_;
}

std::uint32_t tex_UnlockRect(std::uint32_t self, std::uint32_t level) {
    D3D9Texture* texture = TextureOf(self);
    if (!texture) return D3DERR_INVALIDCALL_;
    if (level != 0 || !texture->locked) return D3DERR_INVALIDCALL_;
    texture->locked = false;
    if (!texture->backend || !texture->backend->uploadTexture || !texture->handle || !texture->buffer)
        return D3DERR_NOTAVAILABLE_;
    const std::int32_t hr = texture->backend->uploadTexture(
        texture->backendDevice, texture->handle, 0, Win32_GuestToHost(texture->buffer), texture->pitch,
        texture->width, texture->height, texture->format);
    return static_cast<std::uint32_t>(hr);
}

std::uint32_t tex_GetSurfaceLevel(std::uint32_t self, std::uint32_t level, std::uint32_t out) {
    D3D9Texture* texture = TextureOf(self);
    if (!texture || level >= texture->levels || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    if (texture->surfaceLevels[level]) {
        Win32ComObject* surface = Win32Com_Host(texture->surfaceLevels[level]);
        if (surface) {
            Win32Com_AddRef(surface);
            return WriteGuest32(out, texture->surfaceLevels[level]) ? D3D_OK_ : D3DERR_INVALIDCALL_;
        }
    }
    InitClasses();
    auto* surface = new D3D9Surface();
    surface->device = texture->device;
    surface->width = texture->width;
    surface->height = texture->height;
    surface->format = texture->format;
    surface->pitch = texture->pitch;
    surface->buffer = texture->buffer;
    surface->bytes = texture->bytes;
    surface->ownsBuffer = false;
    surface->destroy = surface_Destroy;
    const std::uint32_t guest = Win32Com_Wrap(surface, &g_surfaceClass, 0);
    if (!guest) { delete surface; return D3DERR_OUTOFVIDEOMEMORY_LOCAL; }
    texture->surfaceLevels[level] = guest;
    if (!WriteGuest32(out, guest)) return D3DERR_INVALIDCALL_;
    return D3D_OK_;
}

void texture_Destroy(Win32ComObject* object) {
    auto* texture = static_cast<D3D9Texture*>(object);
    for (std::uint32_t level = 0; level < 8; ++level) {
        if (texture->surfaceLevels[level]) {
            if (Win32ComObject* surface = Win32Com_Host(texture->surfaceLevels[level]))
                Win32Com_Release(surface);
            texture->surfaceLevels[level] = 0;
        }
    }
    if (texture->handle && texture->backend && texture->backend->destroyTexture)
        texture->backend->destroyTexture(texture->backendDevice, texture->handle);
    if (texture->buffer) Win32_GuestFree(texture->buffer, texture->bytes);
    delete texture;
}

// ---------------------------------------------------------------------------
// IDirect3DVertexBuffer9 / IDirect3DIndexBuffer9 (13 slots cada)
// ---------------------------------------------------------------------------
D3D9Buffer* BufferOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? dynamic_cast<D3D9Buffer*>(object) : nullptr;
}

std::uint32_t buf_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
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

std::uint32_t buf_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t buf_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t buf_GetDevice(std::uint32_t self, std::uint32_t out) {
    D3D9Buffer* buffer = BufferOf(self);
    if (!buffer || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    Win32ComObject* dev = Win32Com_Host(buffer->device);
    if (!dev) return D3DERR_INVALIDCALL_;
    Win32Com_AddRef(dev);
    return WriteGuest32(out, buffer->device) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

std::uint32_t buf_GetType(std::uint32_t self) {
    D3D9Buffer* buffer = BufferOf(self);
    if (!buffer) return 0u;
    return buffer->isIndex ? D3DRTYPE_INDEXBUFFER_ : D3DRTYPE_VERTEXBUFFER_;
}

std::uint32_t buf_Lock(std::uint32_t self, std::uint32_t offset, std::uint32_t size,
                       std::uint32_t out, std::uint32_t flags) {
    (void)flags;
    D3D9Buffer* buffer = BufferOf(self);
    if (!buffer || !GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    if (buffer->locked) return D3DERR_INVALIDCALL_;
    if (offset > buffer->length) return D3DERR_INVALIDCALL_;
    const std::uint32_t available = buffer->length - offset;
    const std::uint32_t requested = size ? size : available;
    if (requested > available) return D3DERR_INVALIDCALL_;
    if (!WriteGuest32(out, buffer->buffer + offset)) return D3DERR_INVALIDCALL_;
    buffer->locked = true;
    return D3D_OK_;
}

std::uint32_t buf_Unlock(std::uint32_t self) {
    D3D9Buffer* buffer = BufferOf(self);
    if (!buffer || !buffer->locked) return D3DERR_INVALIDCALL_;
    buffer->locked = false;
    return D3D_OK_;
}

std::uint32_t buf_GetDesc(std::uint32_t self, std::uint32_t out) {
    D3D9Buffer* buffer = BufferOf(self);
    if (!buffer || !GuestWritable(out, 24)) return D3DERR_INVALIDCALL_;
    std::uint32_t desc[6] = {buffer->bytes,
                             buffer->isIndex ? D3DRTYPE_INDEXBUFFER_ : D3DRTYPE_VERTEXBUFFER_,
                             buffer->usage, buffer->pool,
                             buffer->isIndex ? buffer->format : buffer->fvf,
                             0u};
    return WriteGuest(out, desc, sizeof desc) ? D3D_OK_ : D3DERR_INVALIDCALL_;
}

void buffer_Destroy(Win32ComObject* object) {
    auto* buffer = static_cast<D3D9Buffer*>(object);
    if (buffer->buffer) Win32_GuestFree(buffer->buffer, buffer->length);
    delete buffer;
}

// ---------------------------------------------------------------------------
// Criacao de recursos no device
// ---------------------------------------------------------------------------
std::uint32_t device_CreateTexture(std::uint32_t self, std::uint32_t width, std::uint32_t height,
                                   std::uint32_t levels, std::uint32_t usage, std::uint32_t format,
                                   std::uint32_t pool, std::uint32_t out) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4)) return D3DERR_INVALIDCALL_;
    WriteGuest32(out, 0);
    if (!width || !height || !levels) return D3DERR_INVALIDCALL_;
    if (usage & (D3DUSAGE_RENDERTARGET_ | D3DUSAGE_DEPTHSTENCIL_)) return D3DERR_NOTAVAILABLE_;
    if (!dev->backend || !dev->backend->createTexture) return D3DERR_NOTAVAILABLE_;
    if (!FormatBytesPerPixel(format) && !IsDxt(format)) return D3DERR_INVALIDCALL_;

    InitClasses();
    auto* texture = new D3D9Texture();
    texture->device = self;
    texture->width = width;
    texture->height = height;
    texture->levels = levels > 8u ? 8u : levels;
    texture->format = format;
    texture->usage = usage;
    texture->pool = pool;
    texture->pitch = FormatPitch(format, width);
    texture->bytes = texture->pitch * height;
    texture->backend = dev->backend;
    texture->backendDevice = dev->ctx;

    Win32D3D9TextureDesc desc{};
    desc.width = width;
    desc.height = height;
    desc.levels = texture->levels;
    desc.format = format;
    desc.usage = usage;
    desc.pool = pool;
    std::int32_t hr = static_cast<std::int32_t>(D3DERR_NOTAVAILABLE_);
    void* handle = dev->backend->createTexture(dev->ctx, &desc, &hr);
    if (!handle) {
        delete texture;
        return static_cast<std::uint32_t>(hr);
    }
    texture->handle = handle;
    texture->levels = desc.levels ? desc.levels : 1u;   // o backend informa o que alocou
    texture->destroy = texture_Destroy;

    if (!IsDxt(format)) {
        texture->buffer = Win32_GuestAlloc(texture->bytes);
        if (!texture->buffer) {
            dev->backend->destroyTexture(dev->ctx, handle);
            delete texture;
            return D3DERR_OUTOFVIDEOMEMORY_LOCAL;
        }
    }
    const std::uint32_t guest = Win32Com_Wrap(texture, &g_textureClass, 0);
    if (!guest) {
        texture_Destroy(texture);
        return D3DERR_OUTOFVIDEOMEMORY_LOCAL;
    }
    if (!WriteGuest32(out, guest)) return D3DERR_INVALIDCALL_;
    return D3D_OK_;
}

std::uint32_t device_CreateBufferCommon(D3D9Device* dev, std::uint32_t self, std::uint32_t length,
                                        std::uint32_t usage, std::uint32_t formatOrFvf,
                                        std::uint32_t pool, std::uint32_t out, bool isIndex,
                                        Win32ComClass* cls) {
    if (!dev) return D3DERR_INVALIDCALL_;
    if (!GuestWritable(out, 4) || !length) return D3DERR_INVALIDCALL_;
    WriteGuest32(out, 0);
    if (usage & D3DUSAGE_RENDERTARGET_) return D3DERR_NOTAVAILABLE_;
    if (isIndex && formatOrFvf != D3DFMT_INDEX16_ && formatOrFvf != D3DFMT_INDEX32_)
        return D3DERR_INVALIDCALL_;

    InitClasses();
    auto* buffer = new D3D9Buffer();
    buffer->device = self;
    buffer->bytes = length;
    buffer->length = (length + 7u) & ~7u;
    buffer->fvf = isIndex ? 0u : formatOrFvf;
    buffer->format = isIndex ? formatOrFvf : 0u;
    buffer->usage = usage;
    buffer->pool = pool;
    buffer->isIndex = isIndex;
    buffer->buffer = Win32_GuestAlloc(buffer->length);
    if (!buffer->buffer) { delete buffer; return D3DERR_OUTOFVIDEOMEMORY_LOCAL; }
    buffer->destroy = buffer_Destroy;
    const std::uint32_t guest = Win32Com_Wrap(buffer, cls, 0);
    if (!guest) { buffer_Destroy(buffer); return D3DERR_OUTOFVIDEOMEMORY_LOCAL; }
    if (!WriteGuest32(out, guest)) return D3DERR_INVALIDCALL_;
    return D3D_OK_;
}

std::uint32_t device_CreateVertexBuffer(std::uint32_t self, std::uint32_t length, std::uint32_t usage,
                                        std::uint32_t fvf, std::uint32_t pool, std::uint32_t out) {
    return device_CreateBufferCommon(DeviceOf(self), self, length, usage, fvf, pool, out, false,
                                     &g_vertexBufferClass);
}

std::uint32_t device_CreateIndexBuffer(std::uint32_t self, std::uint32_t length, std::uint32_t usage,
                                       std::uint32_t format, std::uint32_t pool, std::uint32_t out) {
    return device_CreateBufferCommon(DeviceOf(self), self, length, usage, format, pool, out, true,
                                     &g_indexBufferClass);
}

// ---------------------------------------------------------------------------
// Desenho
// ---------------------------------------------------------------------------
bool PrimitiveVertexCount(std::uint32_t type, std::uint32_t primitives, std::uint32_t* vertices) {
    switch (type) {
        case D3DPT_POINTLIST_: *vertices = primitives; break;
        case D3DPT_LINELIST_: *vertices = primitives * 2u; break;
        case D3DPT_LINESTRIP_: *vertices = primitives + 1u; break;
        case D3DPT_TRIANGLELIST_: *vertices = primitives * 3u; break;
        case D3DPT_TRIANGLESTRIP_:
        case D3DPT_TRIANGLEFAN_: *vertices = primitives + 2u; break;
        default: return false;
    }
    return *vertices != 0;
}

struct DrawResources {
    std::vector<Win32D3D9Vertex> vertices;
    std::vector<std::uint32_t> indices;
    VertexLayout layout;
    const std::uint8_t* stream = nullptr;
    std::uint32_t streamBytes = 0;
};

bool FillVerticesFromStream(DrawResources* res, const D3D9Buffer* vb, std::uint32_t streamOffset,
                            std::uint32_t stride, std::uint32_t firstVertex, std::uint32_t count) {
    if (!vb || !vb->buffer) return false;
    const std::uint32_t effectiveStride = stride ? stride : res->layout.stride;
    if (effectiveStride < res->layout.stride) return false;
    res->streamBytes = vb->length;
    res->stream = static_cast<const std::uint8_t*>(Win32_GuestToHost(vb->buffer));
    res->vertices.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t offset = streamOffset + (firstVertex + i) * effectiveStride;
        if (!ReadCanonicalVertex(res->stream, res->streamBytes, offset, res->layout, &res->vertices[i]))
            return false;
    }
    return true;
}

std::uint32_t DispatchDraw(D3D9Device* dev, DrawResources* res, std::uint32_t primitiveType,
                           std::uint32_t indexCount, std::uint32_t baseVertex) {
    if (!dev->backend || !dev->backend->draw) return D3DERR_NOTAVAILABLE_;
    if (res->vertices.empty()) return D3DERR_INVALIDCALL_;
    for (std::uint32_t i = 0; i < indexCount; ++i) {
        if (res->indices[i] >= res->vertices.size()) return D3DERR_INVALIDCALL_;
        (void)baseVertex;
    }

    // Textura do estagio 0 (o backend so recebe o handle opaco).
    void* textureHandle = nullptr;
    if (const std::uint32_t guestTexture = dev->textures[0]) {
        if (Win32ComObject* object = Win32Com_Host(guestTexture)) {
            if (auto* texture = dynamic_cast<D3D9Texture*>(object)) textureHandle = texture->handle;
        }
    }

    float mvp[16];
    WorldViewProjection(dev, mvp);

    Win32D3D9DrawPacket packet{};
    packet.vertices = res->vertices.data();
    packet.vertexCount = static_cast<std::uint32_t>(res->vertices.size());
    packet.indices = indexCount ? res->indices.data() : nullptr;
    packet.indexCount = indexCount;
    packet.primitiveType = primitiveType;
    packet.worldViewProj = mvp;
    packet.texture = textureHandle;
    packet.alphaBlend = dev->renderStates[D3DRS_ALPHABLENDENABLE_];
    packet.srcBlend = dev->renderStates[D3DRS_SRCBLEND_];
    packet.dstBlend = dev->renderStates[D3DRS_DSTBLEND_];
    packet.cullMode = dev->renderStates[D3DRS_CULLMODE_];
    packet.zEnable = dev->renderStates[D3DRS_ZENABLE_];
    packet.zWrite = dev->renderStates[D3DRS_ZWRITEENABLE_];
    packet.lighting = dev->renderStates[D3DRS_LIGHTING_];
    packet.minZ = dev->viewport.MinZ;
    packet.maxZ = dev->viewport.MaxZ;

    const std::int32_t hr = dev->backend->draw(dev->ctx, &packet);
    if (hr >= 0) {
        ++g_drawCalls;
        g_drawnVertices += packet.vertexCount;
    }
    return static_cast<std::uint32_t>(hr);
}

std::uint32_t device_DrawPrimitive(std::uint32_t self, std::uint32_t primitiveType,
                                   std::uint32_t startVertex, std::uint32_t primitiveCount) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    // Vertex shader ativo: vai pelo pipeline de shader (GLSL traduzido), nunca
    // pelo decodificador de FVF.
    if (dev->vertexShader) {
        std::uint32_t count = 0;
        if (!PrimitiveVertexCount(primitiveType, primitiveCount, &count)) return D3DERR_INVALIDCALL_;
        return DispatchShaderDraw(dev, primitiveType, startVertex, count, 0u, 0u, 0u, false);
    }
    if (!dev->streams[0][3]) return D3DERR_INVALIDCALL_;
    std::uint32_t count = 0;
    if (!PrimitiveVertexCount(primitiveType, primitiveCount, &count)) return D3DERR_INVALIDCALL_;
    VertexLayout layout;
    if (!DecodeFvf(dev->fvf, &layout)) return D3DERR_INVALIDCALL_;
    D3D9Buffer* vb = BufferOf(dev->streams[0][0]);
    if (!vb) return D3DERR_INVALIDCALL_;
    DrawResources res;
    res.layout = layout;
    if (!FillVerticesFromStream(&res, vb, dev->streams[0][1], dev->streams[0][2], startVertex, count))
        return D3DERR_INVALIDCALL_;
    return DispatchDraw(dev, &res, primitiveType, 0, 0);
}

std::uint32_t device_DrawIndexedPrimitive(std::uint32_t self, std::uint32_t primitiveType,
                                          std::uint32_t baseVertexIndex, std::uint32_t minVertexIndex,
                                          std::uint32_t numVertices, std::uint32_t startIndex,
                                          std::uint32_t primitiveCount) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    // Vertex shader ativo: pipeline de shader com indices crus.
    if (dev->vertexShader) {
        std::uint32_t count = 0;
        if (!PrimitiveVertexCount(primitiveType, primitiveCount, &count)) return D3DERR_INVALIDCALL_;
        return DispatchShaderDraw(dev, primitiveType, 0u, 0u, startIndex, count, baseVertexIndex, true);
    }
    if (!dev->streams[0][3] || !dev->indices[1]) return D3DERR_INVALIDCALL_;
    std::uint32_t vertexCount = 0;
    if (!PrimitiveVertexCount(primitiveType, primitiveCount, &vertexCount)) return D3DERR_INVALIDCALL_;
    VertexLayout layout;
    if (!DecodeFvf(dev->fvf, &layout)) return D3DERR_INVALIDCALL_;
    D3D9Buffer* vb = BufferOf(dev->streams[0][0]);
    D3D9Buffer* ib = BufferOf(dev->indices[0]);
    if (!vb || !ib) return D3DERR_INVALIDCALL_;
    if (minVertexIndex >= numVertices) return D3DERR_INVALIDCALL_;

    DrawResources res;
    res.layout = layout;
    const std::uint32_t stride = dev->streams[0][2] ? dev->streams[0][2] : layout.stride;
    if (!FillVerticesFromStream(&res, vb, dev->streams[0][1], stride, minVertexIndex, numVertices))
        return D3DERR_INVALIDCALL_;

    const std::uint32_t indexSize = ib->format == D3DFMT_INDEX32_ ? 4u : 2u;
    const std::uint8_t* indexData = static_cast<const std::uint8_t*>(Win32_GuestToHost(ib->buffer));
    const std::uint32_t indexBytes = vertexCount * indexSize;
    if (startIndex > ib->length || ib->length - startIndex < indexBytes) return D3DERR_INVALIDCALL_;
    res.indices.resize(vertexCount);
    for (std::uint32_t i = 0; i < vertexCount; ++i) {
        std::uint32_t raw = 0;
        if (indexSize == 4u) {
            std::memcpy(&raw, indexData + startIndex + i * 4u, 4);
        } else {
            std::uint16_t small = 0;
            std::memcpy(&small, indexData + startIndex + i * 2u, 2);
            raw = small;
        }
        const std::int64_t absolute = static_cast<std::int64_t>(raw) + static_cast<std::int64_t>(baseVertexIndex);
        if (absolute < static_cast<std::int64_t>(minVertexIndex) ||
            absolute >= static_cast<std::int64_t>(minVertexIndex) + numVertices)
            return D3DERR_INVALIDCALL_;
        res.indices[i] = static_cast<std::uint32_t>(absolute - minVertexIndex);
    }
    return DispatchDraw(dev, &res, primitiveType, vertexCount, baseVertexIndex);
}

std::uint32_t device_DrawPrimitiveUP(std::uint32_t self, std::uint32_t primitiveType,
                                     std::uint32_t primitiveCount, std::uint32_t vertexData,
                                     std::uint32_t stride) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    std::uint32_t count = 0;
    if (!PrimitiveVertexCount(primitiveType, primitiveCount, &count)) return D3DERR_INVALIDCALL_;
    VertexLayout layout;
    if (!DecodeFvf(dev->fvf, &layout)) return D3DERR_INVALIDCALL_;
    const std::uint32_t effectiveStride = stride ? stride : layout.stride;
    if (effectiveStride < layout.stride) return D3DERR_INVALIDCALL_;
    const std::uint32_t bytes = effectiveStride * count;
    if (!GuestReadable(vertexData, bytes)) return D3DERR_INVALIDCALL_;
    DrawResources res;
    res.layout = layout;
    res.stream = static_cast<const std::uint8_t*>(Win32_GuestToHost(vertexData));
    res.streamBytes = bytes;
    res.vertices.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        if (!ReadCanonicalVertex(res.stream, bytes, i * effectiveStride, layout, &res.vertices[i]))
            return D3DERR_INVALIDCALL_;
    }
    return DispatchDraw(dev, &res, primitiveType, 0, 0);
}

std::uint32_t device_DrawIndexedPrimitiveUP(std::uint32_t self, std::uint32_t primitiveType,
                                            std::uint32_t minVertexIndex, std::uint32_t numVertices,
                                            std::uint32_t primitiveCount, std::uint32_t indexData,
                                            std::uint32_t indexFormat, std::uint32_t vertexData,
                                            std::uint32_t stride) {
    D3D9Device* dev = DeviceOf(self);
    if (!dev) return D3DERR_INVALIDCALL_;
    std::uint32_t vertexCount = 0;
    if (!PrimitiveVertexCount(primitiveType, primitiveCount, &vertexCount)) return D3DERR_INVALIDCALL_;
    VertexLayout layout;
    if (!DecodeFvf(dev->fvf, &layout)) return D3DERR_INVALIDCALL_;
    if (indexFormat != D3DFMT_INDEX16_ && indexFormat != D3DFMT_INDEX32_) return D3DERR_INVALIDCALL_;
    const std::uint32_t indexSize = indexFormat == D3DFMT_INDEX32_ ? 4u : 2u;
    if (!GuestReadable(indexData, vertexCount * indexSize)) return D3DERR_INVALIDCALL_;
    const std::uint32_t effectiveStride = stride ? stride : layout.stride;
    if (effectiveStride < layout.stride) return D3DERR_INVALIDCALL_;
    const std::uint32_t vertexBytes = effectiveStride * numVertices;
    if (!GuestReadable(vertexData, vertexBytes)) return D3DERR_INVALIDCALL_;

    DrawResources res;
    res.layout = layout;
    res.stream = static_cast<const std::uint8_t*>(Win32_GuestToHost(vertexData));
    res.streamBytes = vertexBytes;
    res.vertices.resize(numVertices);
    for (std::uint32_t i = 0; i < numVertices; ++i) {
        if (!ReadCanonicalVertex(res.stream, vertexBytes, i * effectiveStride, layout, &res.vertices[i]))
            return D3DERR_INVALIDCALL_;
    }
    const std::uint8_t* rawIndex = static_cast<const std::uint8_t*>(Win32_GuestToHost(indexData));
    res.indices.resize(vertexCount);
    for (std::uint32_t i = 0; i < vertexCount; ++i) {
        std::uint32_t value = 0;
        if (indexSize == 4u) std::memcpy(&value, rawIndex + i * 4u, 4);
        else { std::uint16_t small = 0; std::memcpy(&small, rawIndex + i * 2u, 2); value = small; }
        if (value < minVertexIndex || value >= minVertexIndex + numVertices) return D3DERR_INVALIDCALL_;
        res.indices[i] = value - minVertexIndex;
    }
    return DispatchDraw(dev, &res, primitiveType, vertexCount, 0);
}

// ---------------------------------------------------------------------------
// Tabelas das classes de recurso
// ---------------------------------------------------------------------------
GuestThunkFn g_textureMethods[22];
const char* const kTextureNames[22] = {
    "QueryInterface", "AddRef", "Release", "GetDevice", "SetPrivateData", "GetPrivateData",
    "FreePrivateData", "SetPriority", "GetPriority", "PreLoad", "GetType", "SetLOD", "GetLOD",
    "GetLevelCount", "SetAutoGenFilterType", "GetAutoGenFilterType", "GenerateMipSubLevels",
    "GetLevelDesc", "GetSurfaceLevel", "LockRect", "UnlockRect", "AddDirtyRect"};
const std::uint8_t kTextureArgs[22] = {3, 1, 1, 2, 4, 4, 2, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 3, 4, 4, 2, 2};

GuestThunkFn g_vertexBufferMethods[13];
GuestThunkFn g_indexBufferMethods[13];
const char* const kBufferNames[13] = {
    "QueryInterface", "AddRef", "Release", "GetDevice", "SetPrivateData", "GetPrivateData",
    "FreePrivateData", "SetPriority", "GetPriority", "PreLoad", "GetType", "Lock", "Unlock"};
const std::uint8_t kBufferArgs[13] = {3, 1, 1, 2, 4, 4, 2, 2, 1, 1, 1, 6, 1};


// ---------------------------------------------------------------------------
// Caminho de shader: programa VS/PS traduzido + streams crus
// ---------------------------------------------------------------------------
D3D9Shader* ShaderObject(std::uint32_t guestVa) {
    if (!guestVa) return nullptr;
    Win32ComObject* object = Win32Com_Host(guestVa);
    return object ? dynamic_cast<D3D9Shader*>(object) : nullptr;
}

void* FindShaderProgram(D3D9Device* dev, std::uint32_t vs, std::uint32_t ps, std::uint32_t decl) {
    for (std::uint32_t i = 0; i < dev->shaderProgramCount; ++i) {
        const auto& entry = dev->shaderPrograms[i];
        if (entry.program && entry.vs == vs && entry.ps == ps && entry.decl == decl)
            return entry.program;
    }
    return nullptr;
}

// Monta o programa a partir do GLSL gerado e da declaracao de vertice real.
// Devolve nullptr (com log) se faltar pixel shader, declaracao ou ligacao.
void* BuildShaderProgram(D3D9Device* dev) {
    if (!dev->backend || !dev->backend->createShaderProgram) return nullptr;
    D3D9Shader* vs = ShaderObject(dev->vertexShader);
    if (!vs) {
        Win32_Log("[d3d9] desenho: vertex shader invalido");
        return nullptr;
    }
    D3D9Shader* ps = ShaderObject(dev->pixelShader);
    if (!ps) {
        Win32_Log("[d3d9] desenho: vertex shader sem pixel shader (pipeline fixo nao suportado)");
        return nullptr;
    }
    Win32ComObject* declObject = dev->vertexDeclaration ? Win32Com_Host(dev->vertexDeclaration)
                                                        : nullptr;
    auto* decl = declObject ? dynamic_cast<D3D9VertexDecl*>(declObject) : nullptr;
    if (!decl) {
        Win32_Log("[d3d9] desenho: shader sem vertex declaration");
        return nullptr;
    }
    if (void* cached = FindShaderProgram(dev, dev->vertexShader, dev->pixelShader,
                                         dev->vertexDeclaration))
        return cached;

    Win32D3D9ShaderAttribute attributes[16] = {};
    std::uint32_t attributeCount = 0;
    for (const auto& input : vs->translation.inputs) {
        const VertexElement9* match = nullptr;
        for (const auto& element : decl->elements) {
            if (element.usage == static_cast<std::uint8_t>(input.usage) &&
                element.usageIndex == static_cast<std::uint8_t>(input.usageIndex)) {
                match = &element;
                break;
            }
        }
        Win32_Log("[dbg] input v%u uso=%u idx=%u declElem=%s", input.registerIndex,
                  static_cast<unsigned>(input.usage), input.usageIndex, match ? "sim" : "NAO");
        if (!match) {
            Win32_Log("[d3d9] desenho: VS usa v%u (uso %u, indice %u) sem elemento na declaracao",
                      input.registerIndex, static_cast<unsigned>(input.usage), input.usageIndex);
            continue;
        }
        if (match->stream >= 16u || !dev->streams[match->stream][3]) {
            Win32_Log("[d3d9] desenho: elemento no stream %u sem SetStreamSource",
                      static_cast<unsigned>(match->stream));
            return nullptr;
        }
        const std::uint32_t stride = dev->streams[match->stream][2];
        if (!stride) {
            Win32_Log("[d3d9] desenho: stream %u com stride 0", static_cast<unsigned>(match->stream));
            return nullptr;
        }
        Win32D3D9ShaderAttribute& attr = attributes[attributeCount++];
        attr.location = input.registerIndex;
        attr.stream = match->stream;
        attr.offset = match->offset + dev->streams[match->stream][1];
        attr.stride = stride;
        attr.type = match->type;
        attr.method = match->method;
    }
    if (!attributeCount) {
        Win32_Log("[d3d9] desenho: nenhum atributo ligado entre VS e declaracao");
        return nullptr;
    }

    Win32D3D9ShaderProgramDesc desc{};
    desc.vertexGlsl = vs->translation.glsl.c_str();
    desc.fragmentGlsl = ps->translation.glsl.c_str();
    desc.attributes = attributes;
    desc.attributeCount = attributeCount;
    std::int32_t hr = static_cast<std::int32_t>(D3DERR_NOTAVAILABLE_);
    void* program = dev->backend->createShaderProgram(dev->ctx, &desc, &hr);
    if (!program) {
        Win32_Log("[d3d9] desenho: backend recusou o programa (hr=0x%08X)", static_cast<unsigned>(hr));
        return nullptr;
    }
    if (dev->shaderProgramCount < 16u) {
        auto& entry = dev->shaderPrograms[dev->shaderProgramCount++];
        entry.vs = dev->vertexShader;
        entry.ps = dev->pixelShader;
        entry.decl = dev->vertexDeclaration;
        entry.program = program;
    }
    Win32_Log("[d3d9] programa de shader criado: vs=%u_%u ps=%u_%u, %u atributos",
              vs->translation.versionMajor, vs->translation.versionMinor,
              ps->translation.versionMajor, ps->translation.versionMinor, attributeCount);
    return program;
}

std::uint32_t DispatchShaderDraw(D3D9Device* dev, std::uint32_t primitiveType,
                                 std::uint32_t startVertex, std::uint32_t vertexCount,
                                 std::uint32_t startIndex, std::uint32_t indexCount,
                                 std::uint32_t baseVertex, bool indexed) {
    if (!dev->backend || !dev->backend->drawShader) return D3DERR_NOTAVAILABLE_;
    void* program = BuildShaderProgram(dev);
    if (!program) return D3DERR_NOTAVAILABLE_;

    const std::uint8_t* streamData[16] = {};
    std::uint32_t streamBytes[16] = {};
    std::uint32_t streamCount = 0;
    for (std::uint32_t stream = 0; stream < 16u; ++stream) {
        if (!dev->streams[stream][3]) continue;
        D3D9Buffer* buffer = BufferOf(dev->streams[stream][0]);
        if (!buffer || !buffer->buffer) return D3DERR_INVALIDCALL_;
        const std::uint32_t offset = dev->streams[stream][1];
        if (offset >= buffer->length) return D3DERR_INVALIDCALL_;
        streamData[stream] = static_cast<const std::uint8_t*>(Win32_GuestToHost(buffer->buffer + offset));
        streamBytes[stream] = buffer->length - offset;
        if (stream + 1u > streamCount) streamCount = stream + 1u;
    }

    std::vector<std::uint32_t> resolved;
    if (indexed) {
        D3D9Buffer* ib = BufferOf(dev->indices[0]);
        if (!ib || !ib->buffer) return D3DERR_INVALIDCALL_;
        const bool wide = ib->format == D3DFMT_INDEX32_;
        const std::uint32_t bytesPerIndex = wide ? 4u : 2u;
        if (startIndex * bytesPerIndex + indexCount * bytesPerIndex > ib->length)
            return D3DERR_INVALIDCALL_;
        const std::uint8_t* raw = static_cast<const std::uint8_t*>(Win32_GuestToHost(ib->buffer)) +
                                  startIndex * bytesPerIndex;
        resolved.resize(indexCount);
        for (std::uint32_t i = 0; i < indexCount; ++i) {
            const std::uint32_t value = wide
                ? reinterpret_cast<const std::uint32_t*>(raw)[i]
                : static_cast<std::uint32_t>(reinterpret_cast<const std::uint16_t*>(raw)[i]);
            resolved[i] = value + baseVertex;
        }
    }

    void* textures[8] = {};
    std::uint32_t textureCount = 0;
    for (std::uint32_t stage = 0; stage < 8u; ++stage) {
        if (!dev->textures[stage]) continue;
        if (Win32ComObject* object = Win32Com_Host(dev->textures[stage])) {
            if (auto* texture = dynamic_cast<D3D9Texture*>(object)) {
                textures[stage] = texture->handle;
                textureCount = stage + 1u;
            }
        }
    }

    Win32D3D9ShaderDrawPacket packet{};
    packet.streams = streamData;
    packet.streamBytes = streamBytes;
    packet.streamCount = streamCount;
    packet.indices = indexed ? resolved.data() : nullptr;
    packet.indexCount = indexed ? indexCount : 0u;
    packet.primitiveType = primitiveType;
    packet.startVertex = startVertex;
    packet.vertexCount = vertexCount;
    packet.vertexConstants = &dev->vertexConstants[0][0];
    packet.vertexConstantCount = dev->vertexConstantUsed;
    packet.pixelConstants = &dev->pixelConstants[0][0];
    packet.pixelConstantCount = dev->pixelConstantUsed;
    for (std::uint32_t i = 0; i < 8u; ++i) packet.textures[i] = textures[i];
    packet.textureCount = textureCount;
    packet.alphaBlend = dev->renderStates[D3DRS_ALPHABLENDENABLE_];
    packet.srcBlend = dev->renderStates[D3DRS_SRCBLEND_];
    packet.dstBlend = dev->renderStates[D3DRS_DSTBLEND_];
    packet.cullMode = dev->renderStates[D3DRS_CULLMODE_];
    packet.zEnable = dev->renderStates[D3DRS_ZENABLE_];
    packet.zWrite = dev->renderStates[D3DRS_ZWRITEENABLE_];
    packet.minZ = dev->viewport.MinZ;
    packet.maxZ = dev->viewport.MaxZ;

    const std::int32_t hr = dev->backend->drawShader(dev->ctx, program, &packet);
    if (hr >= 0) {
        ++g_drawCalls;
        g_drawnVertices += indexed ? indexCount : vertexCount;
    }
    return static_cast<std::uint32_t>(hr);
}

void InitResourceClasses() {
    for (auto& method : g_textureMethods) method = nullptr;
    g_textureMethods[0] = WIN32_COM_THUNK(tex_QueryInterface);
    g_textureMethods[1] = WIN32_COM_THUNK(tex_AddRef);
    g_textureMethods[2] = WIN32_COM_THUNK(tex_Release);
    g_textureMethods[3] = WIN32_COM_THUNK(tex_GetDevice);
    g_textureMethods[10] = WIN32_COM_THUNK(tex_GetType);
    g_textureMethods[13] = WIN32_COM_THUNK(tex_GetLevelCount);
    g_textureMethods[17] = WIN32_COM_THUNK(tex_GetLevelDesc);
    g_textureMethods[18] = WIN32_COM_THUNK(tex_GetSurfaceLevel);
    g_textureMethods[19] = WIN32_COM_THUNK(tex_LockRect);
    g_textureMethods[20] = WIN32_COM_THUNK(tex_UnlockRect);
    g_textureClass.name = "IDirect3DTexture9";
    g_textureClass.count = 22;
    g_textureClass.methodNames = kTextureNames;
    g_textureClass.argCounts = kTextureArgs;
    g_textureClass.methods = g_textureMethods;

    for (auto& method : g_vertexBufferMethods) method = nullptr;
    for (auto& method : g_indexBufferMethods) method = nullptr;
    GuestThunkFn* tables[2] = {g_vertexBufferMethods, g_indexBufferMethods};
    for (GuestThunkFn* table : tables) {
        table[0] = WIN32_COM_THUNK(buf_QueryInterface);
        table[1] = WIN32_COM_THUNK(buf_AddRef);
        table[2] = WIN32_COM_THUNK(buf_Release);
        table[3] = WIN32_COM_THUNK(buf_GetDevice);
        table[10] = WIN32_COM_THUNK(buf_GetType);
        table[11] = WIN32_COM_THUNK(buf_Lock);
        table[12] = WIN32_COM_THUNK(buf_Unlock);
    }
    g_vertexBufferClass.name = "IDirect3DVertexBuffer9";
    g_vertexBufferClass.count = 13;
    g_vertexBufferClass.methodNames = kBufferNames;
    g_vertexBufferClass.argCounts = kBufferArgs;
    g_vertexBufferClass.methods = g_vertexBufferMethods;
    g_indexBufferClass = g_vertexBufferClass;
    g_indexBufferClass.name = "IDirect3DIndexBuffer9";
    g_indexBufferClass.methods = g_indexBufferMethods;
}
