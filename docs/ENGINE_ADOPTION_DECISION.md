# Engine Adoption Decision: WinXclipse as the Runtime Base

Date: 2026-12-01
Project: netherfiles/PES17_NATIVE_RECOMP
Working branch: runtime-integration
Upstream: avavo/WinXclipse
Pinned reference: v0.9.6, commit cb50f19 (verify full upstream SHA before importing)

## Decision

Adopt the WinXclipse/Winlator CMOD Android runtime as the primary execution engine for the PES 2017 project.

Do not continue treating the current from-scratch static x86 recompilation runtime as the main path to first gameplay. Keep its PE32 parser, mapped-image loader and diagnostics as a separate PES-specific research/tooling component until a concrete integration need is demonstrated.

The intended product is a PES-specialized Android launcher/runtime derived from the existing engine, not a new emulator written from scratch and not a wrapper that merely opens the WinXclipse app.

## Why this is the selected route

The user's Galaxy S24 FE has already run PES 2017 successfully through WinXclipse. This provides a real device/game compatibility baseline.

WinXclipse source is an Android application based on Winlator CMOD and already integrates:
- Android container lifecycle and guest filesystem
- Wine/Proton runtime management
- 32-bit Windows-on-ARM64 WoW64 bridge selection
- FEXCore bridge packages and Box64 alternative
- DXVK/VKD3D and selectable graphics wrappers
- Vulkan/Android compositor, audio, input and controller integration
- Runtime package download, installation and validation
- Per-container configuration and diagnostics

The WinXclipse v0.9.6 release notes identify the project as experimental and say it will probably be the maintainer's last contribution. Therefore the project should pin an upstream commit, maintain its own fork/branch, and avoid relying on future upstream changes.

## First implementation strategy

1. Establish a clean upstream source baseline from WinXclipse v0.9.6 (commit cb50f19) in an isolated integration branch or fork. Do not overwrite the existing main branch.
2. Preserve upstream copyright notices, GPL-3.0 license, MIT-derived Winlator notices, and all THIRD_PARTY_NOTICES. Inventory every bundled/downloaded runtime separately; do not assume every binary can be redistributed.
3. Build the unmodified upstream source in GitHub Actions first. This establishes a reproducible baseline before any branding or PES-specific changes.
4. Create a PES-specific app identity and launcher entry that:
   - selects the user's PES 2017 game folder,
   - validates PES2017.exe and required game data,
   - creates a dedicated container/profile,
   - uses the known-good runtime configuration as a starting point,
   - launches PES2017.exe through the existing guest launcher,
   - exposes logs, FPS, wrapper, driver and runtime diagnostics.
5. Keep a pinned, documented known-good profile for the user's S24 FE, but do not guess its FEX/Wine/DXVK/driver settings. Export or inspect the actual working WinXclipse container first.
6. Validate a trivial 32-bit Windows executable, then PES 2017. Preserve the ability to import/export the container and recover user data.
7. Only after the upstream-based APK builds and runs reliably, decide whether to port selected PES-specific PE parser diagnostics from the old project into the new runtime.

## Existing code disposition

Keep in the current repository/history:
- PE32 parser and validation tests
- PE mapped image and relocation tests
- executable inspection JNI prototype
- host runtime experiments and logs

Do not delete these now. They remain useful for understanding PES2017.exe, validating imports/sections, and future static recompilation research. They are not the primary launch path.

## Explicit safeguards

- Never change main as part of this migration.
- Do not blindly merge all upstream files into the existing minimal Android app; first build upstream unmodified.
- Do not bundle Wine, FEXCore, Box64, DXVK, Mesa or driver binaries until each license and redistribution permission is checked.
- Do not require root, replace Android's system Vulkan driver, or modify device resolution.
- Do not claim the new app launches PES until tested on the S24 FE.
- Do not remove original PES 2017 files or user containers.
- Record upstream commit SHA and every local patch.

## Why not simply add FEXCore/DXVK to the current APK?

FEXCore is only a CPU translation library, not a complete Android Windows execution environment. Wine/Proton, the WoW64 bridge, guest filesystem, process launcher, graphics wrapper, Vulkan integration, audio, input and Android surface lifecycle must all work together. WinXclipse already integrates these pieces. Reusing the application/runtime architecture is substantially more realistic than transplanting a few isolated libraries into the current bootstrap APK.

## Immediate next task

Create an isolated upstream-based build branch/fork and make the untouched WinXclipse v0.9.6 source compile in GitHub Actions. Only after that succeeds should PES branding and the PES-specific game-folder/launch flow be added.
