// ============================================================================
// dinput8_guest.cpp - DirectInput 8 sobre a ponte COM guest
//
// Real: DirectInput8Create devolve um IDirectInput8 (IUnknown + vtable de 11
// thunks), EnumDevices percorre o registro de dispositivos que a camada de
// plataforma publica (Win32Input_RegisterDevice) e chama o callback guest de
// verdade, GetDeviceStatus e FindDevice conferem GUIDs reais.
//
// Nao implementado: IDirectInputDevice8 (Acquire/GetDeviceState/Poll...). Sem
// um backend de entrada Android registrando leituras, criar esse objeto seria
// fingir entrada; CreateDevice devolve DIERR_UNSUPPORTED e registra o motivo.
// ============================================================================

#include "win32_types.h"
#include "win32_com.h"
#include "dinput8_guest.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

extern "C" bool Win32_InGuestRange(std::uint32_t address);

namespace {

constexpr std::uint32_t DI_OK_ = 0u;
constexpr std::uint32_t DIERR_DEVICENOTREG_ = 0x80040154u;
constexpr std::uint32_t DIERR_INVALIDPARAM_ = 0x80070057u;
constexpr std::uint32_t DIERR_UNSUPPORTED_ = 0x80004001u;
constexpr std::uint32_t DIERR_NOTFOUND_ = 0x80070002u;
constexpr std::uint32_t E_NOINTERFACE_ = 0x80004002u;

const std::uint8_t kIID_IDirectInput8A[16] = {0x30,0x80,0x79,0xBF,0x3A,0x48,0xA2,0x4D,0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00};
const std::uint8_t kIID_IDirectInput8W[16] = {0x31,0x80,0x79,0xBF,0x3A,0x48,0xA2,0x4D,0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00};
const std::uint8_t kIID_IUnknown[16] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46};
const std::uint8_t kGUID_SysMouse[16] = {0x60,0x2B,0x1D,0x6F,0xA0,0xD5,0xCF,0x11,0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00};
const std::uint8_t kGUID_SysKeyboard[16] = {0x61,0x2B,0x1D,0x6F,0xA0,0xD5,0xCF,0x11,0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00};

bool GuestWritable(std::uint32_t address, std::uint32_t size) {
    if (!address || !size) return false;
    if (!Win32_InGuestRange(address)) return false;
    return Win32_InGuestRange(address + size - 1u);
}

bool WriteGuest(std::uint32_t address, const void* src, std::uint32_t size) {
    if (!GuestWritable(address, size)) return false;
    std::memcpy(Win32_GuestToHost(address), src, size);
    return true;
}

bool WriteGuest32(std::uint32_t address, std::uint32_t value) {
    return WriteGuest(address, &value, 4);
}

bool GuidEqualGuest(std::uint32_t guestGuid, const std::uint8_t guid[16]) {
    if (!GuestWritable(guestGuid, 16)) return false;
    return std::memcmp(Win32_GuestToHost(guestGuid), guid, 16) == 0;
}

bool GuidEqualLocal(const std::uint8_t* a, const std::uint8_t* b) {
    return std::memcmp(a, b, 16) == 0;
}

// ---------------------------------------------------------------------------
// Registro de dispositivos publicado pela camada de plataforma
// ---------------------------------------------------------------------------
struct DeviceDesc {
    std::uint32_t type = 0;
    std::uint8_t instance[16] = {};
    std::uint8_t product[16] = {};
    std::string instanceName;
    std::string productName;
    std::uint16_t vendorId = 0, productId = 0, usagePage = 0, usage = 0;
};

std::mutex g_deviceMutex;
std::vector<DeviceDesc> g_devices;

const DeviceDesc* FindByGuid(const std::uint8_t guid[16]) {
    for (const DeviceDesc& device : g_devices)
        if (GuidEqualLocal(device.instance, guid)) return &device;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Objeto IDirectInput8
// ---------------------------------------------------------------------------
struct DInput8Object : Win32ComObject {
    bool wide = false;
};

DInput8Object* InputOf(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object || object->cls->count != 11) return nullptr;
    return static_cast<DInput8Object*>(object);
}

void NarrowToWide(const std::string& in, WCHAR* out, std::uint32_t capacity) {
    const std::uint32_t count = static_cast<std::uint32_t>(in.size());
    for (std::uint32_t i = 0; i < count && i + 1 < capacity; ++i)
        out[i] = static_cast<WCHAR>(static_cast<unsigned char>(in[i]));
    out[(count < capacity) ? count : capacity - 1] = 0;
}

// DIDEVICEINSTANCEA/W: dwSize, guidInstance, guidProduct, dwDevType,
// tszInstanceName, tszProductName, guidFFDriver, wUsagePage, wUsage.
std::uint32_t BuildDeviceInstance(std::uint32_t out, const DeviceDesc& device, bool wide) {
    const std::uint32_t nameBytes = wide ? 520u : 260u;
    const std::uint32_t size = wide ? 1100u : 580u;
    if (!GuestWritable(out, size)) return 0;
    std::uint8_t* p = static_cast<std::uint8_t*>(Win32_GuestToHost(out));
    std::memset(p, 0, size);
    std::uint32_t dwSize = size;
    std::memcpy(p, &dwSize, 4);
    std::memcpy(p + 4, device.instance, 16);
    std::memcpy(p + 20, device.product, 16);
    std::uint32_t type = device.type;
    std::memcpy(p + 36, &type, 4);
    if (wide) {
        NarrowToWide(device.instanceName, reinterpret_cast<WCHAR*>(p + 40), 260);
        NarrowToWide(device.productName, reinterpret_cast<WCHAR*>(p + 40 + nameBytes), 260);
    } else {
        std::snprintf(reinterpret_cast<char*>(p + 40), 260, "%s", device.instanceName.c_str());
        std::snprintf(reinterpret_cast<char*>(p + 40 + nameBytes), 260, "%s", device.productName.c_str());
    }
    std::uint8_t* tail = p + 40 + 2 * nameBytes;   // guidFFDriver
    std::memcpy(tail + 16, &device.usagePage, 2);
    std::memcpy(tail + 18, &device.usage, 2);
    return size;
}

bool DeviceMatchesType(const DeviceDesc& device, std::uint32_t type) {
    if (type == 0) return true;                     // DI8DEVCLASS_ALL
    if (type == 1) return true;                     // DI8DEVCLASS_DEVICE
    if (type == 2) return device.type == 0x12u;     // DI8DEVTYPE_MOUSE
    if (type == 3) return device.type == 0x13u;     // DI8DEVTYPE_KEYBOARD
    return device.type == type;
}

// ---------------------------------------------------------------------------
// Metodos IDirectInput8 (11)
// ---------------------------------------------------------------------------
std::uint32_t di_QueryInterface(std::uint32_t self, std::uint32_t riid, std::uint32_t out) {
    Win32ComObject* object = Win32Com_Host(self);
    if (!object) return DIERR_INVALIDPARAM_;
    if (!GuestWritable(out, 4)) return DIERR_INVALIDPARAM_;
    if (GuidEqualGuest(riid, kIID_IUnknown) || GuidEqualGuest(riid, kIID_IDirectInput8A) ||
        GuidEqualGuest(riid, kIID_IDirectInput8W)) {
        Win32Com_AddRef(object);
        return WriteGuest32(out, self) ? DI_OK_ : DIERR_INVALIDPARAM_;
    }
    WriteGuest32(out, 0);
    return E_NOINTERFACE_;
}

std::uint32_t di_AddRef(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_AddRef(object) : 0u;
}

std::uint32_t di_Release(std::uint32_t self) {
    Win32ComObject* object = Win32Com_Host(self);
    return object ? Win32Com_Release(object) : 0u;
}

std::uint32_t di_CreateDevice(std::uint32_t self, std::uint32_t guid, std::uint32_t out) {
    DInput8Object* input = InputOf(self);
    if (!input) return DIERR_INVALIDPARAM_;
    if (!GuestWritable(out, 4)) return DIERR_INVALIDPARAM_;
    WriteGuest32(out, 0);
    std::uint8_t bytes[16];
    const std::uint8_t* guidPtr = nullptr;
    if (GuestWritable(guid, 16)) { std::memcpy(bytes, Win32_GuestToHost(guid), 16); guidPtr = bytes; }
    const DeviceDesc* device = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_deviceMutex);
        device = guidPtr ? FindByGuid(guidPtr) : nullptr;
    }
    if (!device) {
        Win32_Log("[dinput] CreateDevice: GUID nao registrado");
        return DIERR_DEVICENOTREG_;
    }
    Win32_Log("[dinput] CreateDevice(%s): interface IDirectInputDevice8 nao implementada", device->instanceName.c_str());
    return DIERR_UNSUPPORTED_;
}

std::uint32_t di_EnumDevices(std::uint32_t self, std::uint32_t type, std::uint32_t callback,
                             std::uint32_t reference, std::uint32_t flags) {
    DInput8Object* input = InputOf(self);
    if (!input) return DIERR_INVALIDPARAM_;
    (void)flags;
    std::vector<DeviceDesc> snapshot;
    {
        std::lock_guard<std::mutex> lock(g_deviceMutex);
        for (const DeviceDesc& device : g_devices)
            if (DeviceMatchesType(device, type)) snapshot.push_back(device);
    }
    if (snapshot.empty()) return DI_OK_;
    if (!callback) return DIERR_INVALIDPARAM_;

    const std::uint32_t instance = Win32_GuestAlloc(input->wide ? 1100u : 580u);
    if (!instance) return DIERR_DEVICENOTREG_;
    for (const DeviceDesc& device : snapshot) {
        if (!BuildDeviceInstance(instance, device, input->wide)) break;
        const std::uint32_t args[2] = {instance, reference};
        if (!Win32_CallGuest(callback, args, 2)) {
            Win32_Log("[dinput] EnumDevices: callback guest nao pode ser chamado");
            break;
        }
    }
    Win32_GuestFree(instance, input->wide ? 1100u : 580u);
    return DI_OK_;
}

std::uint32_t di_GetDeviceStatus(std::uint32_t self, std::uint32_t guid) {
    if (!InputOf(self)) return DIERR_INVALIDPARAM_;
    std::uint8_t bytes[16];
    if (!GuestWritable(guid, 16)) return DIERR_INVALIDPARAM_;
    std::memcpy(bytes, Win32_GuestToHost(guid), 16);
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    return FindByGuid(bytes) ? DI_OK_ : DIERR_DEVICENOTREG_;
}

std::uint32_t di_RunControlPanel(std::uint32_t self, std::uint32_t hwnd, std::uint32_t flags) {
    (void)hwnd;
    (void)flags;
    return InputOf(self) ? DIERR_UNSUPPORTED_ : DIERR_INVALIDPARAM_;
}

std::uint32_t di_Initialize(std::uint32_t self, std::uint32_t hinst, std::uint32_t version,
                            std::uint32_t outer) {
    (void)hinst;
    (void)version;
    if (!InputOf(self)) return DIERR_INVALIDPARAM_;
    if (outer) return DIERR_INVALIDPARAM_;   // agregacao nao suportada
    return DI_OK_;
}

std::uint32_t di_FindDevice(std::uint32_t self, std::uint32_t guid, std::uint32_t name, std::uint32_t out) {
    (void)name;
    if (!InputOf(self)) return DIERR_INVALIDPARAM_;
    if (!GuestWritable(out, 4)) return DIERR_INVALIDPARAM_;
    std::uint8_t bytes[16];
    if (!GuestWritable(guid, 16)) return DIERR_INVALIDPARAM_;
    std::memcpy(bytes, Win32_GuestToHost(guid), 16);
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    if (const DeviceDesc* device = FindByGuid(bytes)) {
        std::memcpy(Win32_GuestToHost(out), device->instance, 16);
        return DI_OK_;
    }
    std::memset(Win32_GuestToHost(out), 0, 16);
    return DIERR_NOTFOUND_;
}

std::uint32_t di_EnumDevicesBySemantics(std::uint32_t self, std::uint32_t user, std::uint32_t actionMap,
                                        std::uint32_t callback, std::uint32_t reference, std::uint32_t flags) {
    (void)user; (void)actionMap; (void)callback; (void)reference; (void)flags;
    return InputOf(self) ? DI_OK_ : DIERR_INVALIDPARAM_;
}

std::uint32_t di_ConfigureDevices(std::uint32_t self, std::uint32_t callback, std::uint32_t reference,
                                  std::uint32_t flags, std::uint32_t extra) {
    (void)callback; (void)reference; (void)flags; (void)extra;
    return InputOf(self) ? DIERR_UNSUPPORTED_ : DIERR_INVALIDPARAM_;
}

// ---------------------------------------------------------------------------
// Classe e export
// ---------------------------------------------------------------------------
GuestThunkFn g_inputMethods[11];
Win32ComClass g_inputClass;

const char* const kInputNames[11] = {
    "QueryInterface", "AddRef", "Release", "CreateDevice", "EnumDevices", "GetDeviceStatus",
    "RunControlPanel", "Initialize", "FindDevice", "EnumDevicesBySemantics", "ConfigureDevices"};
const std::uint8_t kInputArgs[11] = {3, 1, 1, 3, 5, 2, 3, 4, 4, 6, 5};

void InitInputClass() {
    static bool initialized = [] {
        for (auto& method : g_inputMethods) method = nullptr;
        g_inputMethods[0] = WIN32_COM_THUNK(di_QueryInterface);
        g_inputMethods[1] = WIN32_COM_THUNK(di_AddRef);
        g_inputMethods[2] = WIN32_COM_THUNK(di_Release);
        g_inputMethods[3] = WIN32_COM_THUNK(di_CreateDevice);
        g_inputMethods[4] = WIN32_COM_THUNK(di_EnumDevices);
        g_inputMethods[5] = WIN32_COM_THUNK(di_GetDeviceStatus);
        g_inputMethods[6] = WIN32_COM_THUNK(di_RunControlPanel);
        g_inputMethods[7] = WIN32_COM_THUNK(di_Initialize);
        g_inputMethods[8] = WIN32_COM_THUNK(di_FindDevice);
        g_inputMethods[9] = WIN32_COM_THUNK(di_EnumDevicesBySemantics);
        g_inputMethods[10] = WIN32_COM_THUNK(di_ConfigureDevices);
        g_inputClass.name = "IDirectInput8";
        g_inputClass.count = 11;
        g_inputClass.methodNames = kInputNames;
        g_inputClass.argCounts = kInputArgs;
        g_inputClass.methods = g_inputMethods;
        return true;
    }();
    (void)initialized;
}

std::uint32_t DirectInput8Create(std::uint32_t hinst, std::uint32_t version, std::uint32_t riid,
                                 std::uint32_t out, std::uint32_t outer) {
    (void)hinst;
    if (version != 0x0800u) {
        Win32_Log("[dinput] DirectInput8Create: versao invalida %08X", version);
        return DIERR_INVALIDPARAM_;
    }
    if (!GuestWritable(out, 4)) return DIERR_INVALIDPARAM_;
    if (outer) {
        Win32_Log("[dinput] DirectInput8Create: agregacao nao suportada");
        WriteGuest32(out, 0);
        return DIERR_INVALIDPARAM_;
    }
    const bool wide = GuidEqualGuest(riid, kIID_IDirectInput8W);
    if (!wide && !GuidEqualGuest(riid, kIID_IDirectInput8A)) {
        Win32_Log("[dinput] DirectInput8Create: interface nao suportada");
        WriteGuest32(out, 0);
        return E_NOINTERFACE_;
    }
    InitInputClass();
    auto* object = new DInput8Object();
    object->wide = wide;
    const std::uint32_t guest = Win32Com_Wrap(object, &g_inputClass, 0);
    if (!guest) { delete object; WriteGuest32(out, 0); return DIERR_UNSUPPORTED_; }
    WriteGuest32(out, guest);
    Win32_Log("[dinput] DirectInput8Create(0x%08X, %s) = %08X", version, wide ? "W" : "A", guest);
    return DI_OK_;
}

struct DInput8Registrar {
    DInput8Registrar() {
        Win32_RegisterExport("dinput8.dll", "DirectInput8Create",
                             reinterpret_cast<void*>(WIN32_COM_THUNK(DirectInput8Create)));
        // GUIDs de dispositivo de sistema (para GetDeviceStatus de jogos que so
        // consultam teclado/mouse: sem backend de leitura ainda).
        DeviceDesc keyboard;
        keyboard.type = 0x13u;
        std::memcpy(keyboard.instance, kGUID_SysKeyboard, 16);
        std::memcpy(keyboard.product, kGUID_SysKeyboard, 16);
        keyboard.instanceName = "Keyboard";
        keyboard.productName = "Keyboard";
        keyboard.usagePage = 0x01;
        keyboard.usage = 0x06;

        DeviceDesc mouse;
        mouse.type = 0x12u;
        std::memcpy(mouse.instance, kGUID_SysMouse, 16);
        std::memcpy(mouse.product, kGUID_SysMouse, 16);
        mouse.instanceName = "Mouse";
        mouse.productName = "Mouse";
        mouse.usagePage = 0x01;
        mouse.usage = 0x02;

        std::lock_guard<std::mutex> lock(g_deviceMutex);
        g_devices.push_back(keyboard);
        g_devices.push_back(mouse);
    }
};

DInput8Registrar g_dinput8Registrar;

} // namespace

// ---------------------------------------------------------------------------
// API para a camada de plataforma (Android) publicar dispositivos reais
// ---------------------------------------------------------------------------
extern "C" bool Win32Input_RegisterDevice(const Win32InputDeviceDesc* desc) {
    if (!desc || !desc->instanceName) return false;
    DeviceDesc device;
    device.type = desc->type;
    std::memcpy(device.instance, desc->instance, 16);
    std::memcpy(device.product, desc->product, 16);
    device.instanceName = desc->instanceName;
    device.productName = desc->productName ? desc->productName : desc->instanceName;
    device.vendorId = desc->vendorId;
    device.productId = desc->productId;
    device.usagePage = desc->usagePage;
    device.usage = desc->usage;
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    g_devices.push_back(device);
    Win32_Log("[dinput] dispositivo registrado: %s", device.instanceName.c_str());
    return true;
}

extern "C" void Win32Input_ClearDevices() {
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    g_devices.clear();
}

extern "C" std::uint32_t Win32Input_DeviceCount() {
    std::lock_guard<std::mutex> lock(g_deviceMutex);
    return static_cast<std::uint32_t>(g_devices.size());
}
