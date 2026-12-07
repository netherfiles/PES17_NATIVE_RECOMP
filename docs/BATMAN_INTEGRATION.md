# Batman Arkham City Recomp — experimental compatibility integration

Branch: `batman-compat-experiment`. Base: `publish-opcodes` @ `5e648f3`.

## Cloned reference

- https://github.com/Plastiquewind/BatmanArkhamCityRecomp (cloned to `/tmp/batman`; host under `ext/android-win32-d3d9-host`).
- Copied into this repo at `compat/batman/` (host + runtime + template + reference).

## Reusable components mapped

| Batman host component | PES17 module | Status |
|---|---|---|
| `host/memory.c` (VirtualAlloc/heap) | `runtime/win32` (already ours) | reference only |
| `host/files.c` | `runtime/win32/win32_file_stubs.cpp` | reference only |
| `host/threads.c`, sync | `win32_file_stubs.cpp` | reference only |
| `host/kernel32.c`, `user32.c` | `win32_stubs.cpp` | reference only |
| `host/crt_compat.c` | `crt_stubs.cpp` | reference only |
| `host/d3d9_*`, `d3dx9.c` | pending (DirectX) | reference available |
| `host/dinput8.c`, `dsound.c`, `xinput.c` | pending (input/audio) | reference available |
| `host/pe*.c` | `runtime/pe` (ours) | reference only (game-specific generated tables excluded) |

Our own recompiler engine (decoder, IR, verifier, codegen, machine state, PE loader, Win32/CRT already implemented) is preserved. Batman is an accelerator/reference, not a replacement.

## Build

Optional CMake target:

```
cmake -DPES17_BATMAN_COMPAT=ON ..
cmake --build . --target pes17_batman_compat
```

Compiles 47 of 53 host files (excludes game-specific generated includes: d3d9_dxvk, hlsl_vkd3d, openal, pe, pe_builtin, pe_images). Not linked into the main `pes17` library by default.

## Next steps

- Compare Batman's D3D9/DirectInput/DirectSound host implementations against our pending imports (d3d9, d3dx9_43, dinput8, dsound).
- Adapt selected functions to our `Win32_RegisterExport`/`GuestThunk` ABI rather than replacing ours.
- License/credit: GPL-3.0-or-later upstream-derived portions retain their licenses (see `compat/batman/THIRD_PARTY_NOTICES.md`).

## Status of the COM bridge phase (branch `batman-compat-experiment`)

The first COM phase is implemented and tested: guest 32-bit COM bridge on the
`MachineState` memory, `Direct3DCreate9` → `IDirect3D9` → `CreateDevice` →
`IDirect3DDevice9` → swapchain/backbuffer/`Present`, and `DirectInput8Create`
with `EnumDevices`. Details, what is real vs. shim, and the next blockers are
in [`docs/COM_BRIDGE.md`](COM_BRIDGE.md).

Host tests (7 suites, 154 checks in the new ones) run in CI before the APK is
built; the APK artifact is only produced when they pass.
