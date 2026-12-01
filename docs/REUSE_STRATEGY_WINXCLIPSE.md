# Reuse Strategy: WinXclipse / Winlator Runtime

Status: architecture decision record, 2026-12-01
Target branch: runtime-integration
Target device: Samsung Galaxy S24 FE (SM-S721B), Exynos 2400e / Xclipse 940

## Decision

Do not continue expanding a from-scratch x86-32 Windows compatibility stack as the primary path to a playable PES 2017 build.

Prioritize reusing an existing Android Windows-game runtime, with WinXclipse as the device-specific reference and Winlator CMOD as its upstream application/runtime lineage. Keep PES17_NATIVE_RECOMP as the PES-specific research and integration project, but do not claim that the current static recompilation prototype executes the game.

## Verified facts

- WinXclipse describes itself as an Android project based on Winlator CMOD and adapted for Samsung Exynos/Xclipse.
- Its published stack includes Wine/Proton (including ARM64EC builds), FEXCore, Box64, DXVK, VKD3D-Proton, graphics wrappers, container management and Android input/display integration.
- WinXclipse manages runtime components separately from the APK; runtime packages can be downloaded/updated without rebuilding the launcher.
- FEX's own FAQ says FEX itself targets Linux-on-Linux and is not an Android target. FEXCore can be built as a library for Android, but that alone does not provide a usable Windows execution environment.
- Hangover is a relevant upstream reference for running Win32/i386 Windows applications on AArch64 Wine through WoW64 and emulator DLLs. Its upstream target is ARM64 Linux, so Android integration must not be assumed.
- DXVK implements D3D9/10/11 over Vulkan, making it a candidate for PES 2017's Direct3D 9 renderer, subject to Android driver feature compatibility.
- Current PES17_NATIVE_RECOMP Android CMake target only compiles jni_bridge.cpp, pe_image.cpp and pe_mapped_image.cpp. Decoder, lifter, executor and code generator are currently host-only. The JNI bridge inspects a PE file; it does not launch the game.

## Additional source-level finding: the 32-bit bridge

Inspection of WinXclipse source at upstream commit `cb50f19e7a83867a6678de96fa36c831d76c6045` found a concrete WoW64/FEX integration:

- `BionicProgramLauncherComponent` selects a FEX bridge DLL from the installed FEXCore package and sets the Wine environment variable `HODLL`.
- The preferred i386/32-bit bridge is `libwow64fex.dll`; the source contains a correction explaining that requesting the legacy `libarm64ecfex.dll` name for Proton 9 ARM64EC can terminate the guest before a window appears.
- The same launcher has a Box64 alternative using `wowbox64.dll`.
- `ContentsManager` validates the presence of `libwow64fex.dll` / `libarm64ecfex.dll` and `wowbox64.dll`, and manages Wine/Proton, FEXCore, Box64 and DXVK packages independently.
- The FEXCore package README documents both bridge DLLs in the package layout.

This is much more actionable than a generic "use FEX" recommendation: for a 32-bit PES2017.exe, the source-level candidate to investigate first is Wine/Proton WoW64 + FEXCore using `HODLL=libwow64fex.dll`, with `wowbox64.dll` as an alternate backend. This is a candidate configuration, not yet proof that the user's PES container used that exact route.

## Proposed reuse architecture

1. Use an existing Android Wine/Proton runtime and its container lifecycle rather than writing Win32 APIs from scratch.
2. Reuse a proven x86-32-on-ARM64 WoW64/emulator integration already shipped and validated in the chosen Android runtime. Investigate WinXclipse's exact FEXCore/Box64/WoW64 package combination before selecting a backend.
3. Reuse DXVK's D3D9 implementation for the game's Direct3D 9 path; validate the exact DXVK version and Vulkan driver on Xclipse 940.
4. Reuse the Android compositor, audio, input, surface and process-lifecycle code from the existing Android runtime where licensing and API boundaries permit.
5. Add a PES-specific front end: select game folder, validate PES2017.exe and required data files, create/import a known-good runtime profile, launch the executable, expose diagnostics and controls.
6. Retain PE parsing and executable diagnostics from PES17_NATIVE_RECOMP as useful PES-specific tooling. Retain the static recompiler as a separate experimental track only where it adds measurable value.

## Immediate investigation sequence

- Inspect WinXclipse source and its upstream Winlator CMOD integration points, not just its APK.
- Reproduce WinXclipse's source-level 32-bit route: Wine/Proton WoW64 + FEXCore bridge (`HODLL=libwow64fex.dll`), then compare the `wowbox64.dll` alternative. Confirm against the user's actual working container/logs.
- Identify the exact D3D9 wrapper and Vulkan driver used by that configuration.
- Compare the relevant Android launch, runtime-download, container, input, audio and surface modules with this repository.
- Produce a dependency/license inventory before copying or vendoring code.
- Build a minimal proof of concept that launches a harmless 32-bit Windows executable before attempting PES 2017.
- Only after that proof succeeds, integrate the PES-specific launcher and test PES 2017.

## Explicit non-goals for the first integration

- Do not copy the entire WinXclipse APK blindly.
- Do not bundle downloaded runtime binaries without checking redistribution terms.
- Do not assume FEX standalone is Android-ready.
- Do not assume Hangover's Linux build works unchanged on Android.
- Do not replace the device's system Vulkan driver or require root.
- Do not delete the existing PE parser/recompiler work.
- Do not modify the main branch.

## Licensing and attribution

WinXclipse is GPL-3.0 and incorporates/depends on multiple separately licensed projects. Any source reuse must preserve required notices, comply with the applicable licenses, and record the exact upstream revision and modifications. Runtime packages downloaded by WinXclipse may have separate licenses and redistribution restrictions. Review each component before vendoring or publishing it.

## Success criteria

The first milestone is not "PES launches". It is:
1. Android APK builds with a documented, reproducible runtime backend.
2. A 32-bit Windows test executable launches on the S24 FE through that backend.
3. Logs prove which emulator/WoW64 path and graphics wrapper are active.
4. The test process exits cleanly and input/audio/surface lifecycle works.
5. Only then proceed to PES 2017 integration.
