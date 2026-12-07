#pragma once
// ============================================================================
// dinput8_guest.h - DirectInput 8 sobre a ponte COM guest
//
// A camada de plataforma (JNI/Android) publica os dispositivos que realmente
// existem; o EnumDevices do IDirectInput8 percorre esse registro.
// ============================================================================

#include <cstdint>

// DI8DEVTYPE_* usados pelo registro (dinput.h)
constexpr std::uint32_t DI8DEVTYPE_MOUSE = 0x12u;
constexpr std::uint32_t DI8DEVTYPE_KEYBOARD = 0x13u;
constexpr std::uint32_t DI8DEVTYPE_JOYSTICK = 0x14u;
constexpr std::uint32_t DI8DEVTYPE_GAMEPAD = 0x15u;

struct Win32InputDeviceDesc {
    std::uint32_t type = 0;           // DI8DEVTYPE_*
    std::uint8_t instance[16] = {};   // GUID da instancia
    std::uint8_t product[16] = {};    // GUID do produto
    const char* instanceName = nullptr;
    const char* productName = nullptr;
    std::uint16_t vendorId = 0;
    std::uint16_t productId = 0;
    std::uint16_t usagePage = 0;
    std::uint16_t usage = 0;
};

extern "C" bool Win32Input_RegisterDevice(const Win32InputDeviceDesc* desc);
extern "C" void Win32Input_ClearDevices();
extern "C" std::uint32_t Win32Input_DeviceCount();
