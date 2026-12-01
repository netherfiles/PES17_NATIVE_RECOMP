# PES 2017 Custom App Architecture

Date: 2026-12-01
Branch: `winxclipse-engine`
Runtime source: WinXclipse v0.9.6 submodule at `engine/WinXclipse`
Upstream pin: `cb50f19e7a83867a6678de96fa36c831d76c6045`

## Product boundary

The project will have its own PES 2017 Android application experience. WinXclipse is the embedded runtime foundation, not the product UI to be rebranded or launched as a separate installed app.

We will own:
- PES-specific home screen, setup flow, branding, navigation and settings entry points.
- Game-folder selection and validation.
- Dedicated PES profile/container lifecycle.
- One-tap launch and PES-specific status/diagnostics.

We will reuse, with license notices preserved:
- Android ImageFS/runtime installation and payload management.
- Container and Wine-prefix implementation.
- FEX/Box64/WoW64 launch plumbing.
- X server/display, Vulkan/DXVK, audio and input infrastructure.
- Existing launch pipeline where it can be invoked through a narrow internal API.

## Verified upstream launch path

Pinned-source files inspected:

- `MainActivity.java`: initializes the runtime-facing UI, `SaveManager`, and `ContainerManager`; calls `continueStartup()` after initial navigation. It is not a suitable PES-specific home screen as-is.
- `ContainerManager.java`: owns container discovery and creation. Container storage is rooted under the ImageFS home directory; containers are loaded from `home/user-<id>` and `.container` metadata. It exposes `createContainerAsync(...)`, `getContainers()`, `getNextContainerId()`, and `getContainerById(...)`.
- `ShortcutsFragment.java`: reads shortcuts and launches them by creating an intent for `XServerDisplayActivity` with `container_id`, `shortcut_path`, and `shortcut_name` (or the XR equivalent).
- `container/Shortcut.java`: parses the `.desktop` file, including its `Exec` entry, and stores the container association and shortcut metadata.
- `XServerDisplayActivity.java`: creates the X environment and selects `BionicProgramLauncherComponent` for the Wine/Windows launch.
- `xenvironment/components/BionicProgramLauncherComponent.java`: performs the actual Wine guest-program startup, translator selection, prefix preparation and process lifecycle.

This confirms the safe integration seam: the custom PES front end should create/manage a dedicated runtime container and a valid shortcut, then enter the existing display/guest-launch pipeline. It should not implement a second Wine launcher.

## Important storage constraint

A Storage Access Framework tree URI is not automatically a POSIX path visible to Wine. A selected game folder must be persisted with Android URI permissions, then exposed to the runtime through a verified bridge/mount/copy strategy. We must not put a `content://` URI directly into a Wine command line or assume `DocumentFile` paths are ordinary filesystem paths.

Before enabling launch, prove how the chosen folder is visible from the guest environment. Prefer a safe, reversible mapping or a user-visible import/copy into an app-managed game directory only if the user explicitly accepts the storage cost. Never silently copy or modify the user's game files.

## Implementation sequence

1. Add a separate PES application identity/flavor and a custom launcher activity without changing the upstream WinXclipse identity or overwriting its installed app.
2. Keep upstream runtime bootstrap/installer behavior intact behind the custom entry flow.
3. Build the PES home screen and SAF folder selection/validation.
4. Add a narrow runtime service/facade around container creation and shortcut launch; avoid direct duplicated Wine startup code.
5. Implement and test guest-visible game-folder mapping.
6. Generate the PES shortcut using the existing shortcut format and launch through the existing X server activity.
7. Validate on the Galaxy S24 FE against the user's known-working WinXclipse 0.9.6 configuration.

## Non-goals and safeguards

- Do not copy the WinXclipse interface and merely change its branding.
- Do not launch the separately installed WinXclipse app through an Android intent.
- Do not change `main` or `runtime-integration`.
- Do not hardcode container IDs, runtime versions, translator versions, driver selections or absolute user paths.
- Do not overwrite the user's existing WinXclipse installation or data.
- Do not claim the custom app launches PES until verified on-device.
- Preserve GPL-3.0, Winlator MIT notices, third-party notices and source headers. Review redistribution rights for every bundled runtime payload separately.
