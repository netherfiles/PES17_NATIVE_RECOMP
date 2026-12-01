# PES 2017 Android Launcher Integration Plan

Date: 2026-12-01
Target branch: `winxclipse-engine`
Runtime base: WinXclipse v0.9.6, pinned as submodule at `engine/WinXclipse`
Pinned upstream commit: `cb50f19e7a83867a6678de96fa36c831d76c6045`

## Product objective

Create a dedicated Android application for PES 2017 on the user's Galaxy S24 FE (Exynos 2400e / Xclipse 940) by adapting the existing WinXclipse runtime. Do not build another Windows emulator and do not merely launch the separately installed WinXclipse app.

## What is already proven

- The upstream WinXclipse v0.9.6 source builds successfully in GitHub Actions.
- The exact upstream source is pinned in this repository as a Git submodule.
- The user's S24 FE has already run PES 2017 through WinXclipse 0.9.6, giving us a real game/device compatibility reference.
- The runtime already contains container management, Wine launch, CPU translation, DXVK/Vulkan, audio, input, controller, and diagnostics components.

## Implementation gates

### Gate 1 — Reproducible build from the repository submodule

- Checkout this repository with recursive submodules.
- Verify the WinXclipse submodule commit before building.
- Apply the duplicate `libfakeinput.so` packaging workaround only in the CI workspace.
- Produce the same upstream baseline APK from `engine/WinXclipse`.
- Keep upstream runtime files and payloads unchanged.

### Gate 2 — Map the existing launch path before modifying it

Inspect and document the current upstream flow through:
- `MainActivity` startup and navigation.
- `ContainersFragment` / `ContainerManager.createContainerAsync`.
- `ShortcutsFragment` and the `.desktop` shortcut format.
- `Shortcut` metadata and launch intent handling.
- `XServerDisplayActivity` and `BionicProgramLauncherComponent`.

Do not create a parallel Wine launcher. Reuse the existing container and shortcut launch path.

### Gate 3 — PES-specific first-run and home screen

Implement a small PES-specific front end that:
- identifies the game folder selected by the user using Android's Storage Access Framework;
- keeps the URI permission persistently and validates that `PES2017.exe` and essential game data exist;
- displays clear setup status and actionable errors;
- creates or selects one dedicated PES container/profile;
- exposes a clear "Iniciar PES 2017" action and a way to open runtime settings/diagnostics.

Do not copy or modify the user's game files. Do not assume the SAF URI can be passed directly to Wine; first verify how the selected folder can be exposed inside the existing container without breaking Android scoped-storage rules.

### Gate 4 — Build the PES shortcut safely

- Reuse the existing `.desktop` shortcut representation and launch path where possible.
- Preserve the selected container's existing runtime and driver settings.
- Point the shortcut at the verified game executable and required working directory.
- Keep a recoverable configuration and never overwrite another container.
- Do not hardcode a container ID, Wine version, FEX/Box64 version, DXVK version, or graphics driver setting.

### Gate 5 — Test in increasing scope

1. Install and launch the submodule baseline APK on the S24 FE.
2. Confirm first-run runtime setup and create a dedicated test container.
3. Launch a trivial 32-bit Windows executable.
4. Validate PES 2017 executable discovery and game-folder visibility.
5. Launch PES 2017 and compare against the user's known-working WinXclipse 0.9.6 configuration.
6. Measure frame pacing, input latency, audio, touch controls, and controller behavior.

## App identity and branding

Do not choose a new package ID, app signing identity, or final product name until the dedicated flavor and upgrade/migration implications have been reviewed. The CI debug signing key is temporary and must not be reused for a public release.

## Safety and preservation

- Keep `main` and `runtime-integration` untouched.
- Keep the WinXclipse upstream submodule pinned; do not silently track upstream `main`.
- Preserve GPL-3.0, Winlator MIT notices, THIRD_PARTY_NOTICES, source headers, and required corresponding-source obligations.
- Review licensing separately before redistributing bundled/downloaded Wine, Proton, FEX, Box64, DXVK, Vulkan drivers, or other binary payloads.
- Do not require root, alter Android's system driver, or change screen resolution.
- Never claim PES launches from the custom APK until it is tested on the device.
