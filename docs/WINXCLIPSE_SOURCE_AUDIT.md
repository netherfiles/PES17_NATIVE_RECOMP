# WinXclipse v0.9.6 Source Audit

Audit date: 2026-12-01
Upstream repository: https://github.com/avavo/WinXclipse
Pinned source commit: cb50f19e7a83867a6678de96fa36c831d76c6045
Target integration branch: winxclipse-engine

## Scope and reproducibility

The pinned Git tree was inspected recursively. It contains 1,910 entries: 1,717 blobs and 191 trees, plus two git submodules. The submodules are pinned by the upstream git tree to:
- OpenXR-SDK: 977f6675bc0057d5a54ed290cb5c71c699b1c0ab
- SDL2: 79de30a3455a815791ef9b008ecc6f05bd98aa9a

The baseline workflow clones the exact upstream commit and runs `git submodule update --init --recursive`; it builds in a temporary checkout and does not copy upstream files into this repository yet.

## Android build configuration verified

- Root Gradle wrapper: Gradle 8.10.2.
- Android Gradle Plugin: 8.8.0 (version catalog).
- Kotlin Android plugin: 2.2.21.
- JDK target: Java 17.
- compileSdk: 34.
- buildToolsVersion: 35.0.0.
- NDK: 27.0.12077973.
- CMake minimum: 3.22.1.
- Native ABI filter: arm64-v8a.
- Android namespace: com.winlator.cmod.
- Original app ID: com.win.xclipse.
- Product flavor: winxclipse.
- Intended baseline task: :app:assembleWinxclipseDebug.
- Android targetSdk is deliberately 28 in upstream because the runtime executes binaries from app data; do not raise it without a dedicated compatibility investigation.

## Native/runtime composition

The native CMake build includes OpenXR-SDK, SDL2, patchelf, Vulkan/display renderers, guest memory, audio bridges, Vulkan/driver probes, Xclipse policy and memory modules, input interposer, and a Vulkan performance-cache layer. This is a real Android runtime application, not a standalone FEXCore library.

The Java launcher source selects and installs FEXCore or Box64 runtime content and prepares the Wine guest launch environment. The exact WoW64 bridge and runtime selection must be kept aligned with the upstream implementation.

## Payload and submodule implications

The pinned tree contains 117 paths under app/src/main/assets. At least five tracked asset archives exceed 10 MB (approximately 10–42 MB each). These include container templates, Direct3D components, graphics-driver extras, and DXVK payloads. This explains why a full APK build may be resource-intensive.

Do not remove or replace these payloads during the baseline build. Before redistributing a derived APK, review THIRD_PARTY_NOTICES.md and each bundled/downloaded component's license and source obligations separately.

## Licensing and attribution

Preserve the upstream GPL-3.0 LICENSE, LICENSES/MIT-Winlator.txt, THIRD_PARTY_NOTICES.md, upstream copyright headers, and the original WinXclipse/Winlator/GameNative/other contributor credits. Mark every local modification with date and clear change notices. Do not present the project as independently authored from scratch.

## First CI run

Workflow: .github/workflows/winxclipse-upstream-baseline.yml
Commit: 0603afb9149ad526c6cae7fa51fb9fe0e640e027
Run: https://github.com/netherfiles/PES17_NATIVE_RECOMP/actions/runs/46757448464

At audit time:
- Source checkout and both submodule checkouts completed.
- Java 17 setup completed.
- Android SDK setup was in progress.
- Gradle/native compilation had not started; no APK success is claimed.

## Next gates

1. Complete the untouched upstream build.
2. Fix only CI/environment issues, without changing upstream runtime code.
3. Archive the successful baseline APK and record its checksum, package ID, version and native libraries.
4. Only then import/fork the source into this repository and start PES-specific launcher work on this isolated branch.
5. Keep main and runtime-integration untouched.

## CI correction after first attempt

The first run (46757448464) completed source checkout, submodule checkout, and Java 17 setup, then failed in android-actions/setup-android@v3 because that action's default package list requests the obsolete SDK package named `tools` (sdkmanager reported: Failed to find package 'tools'). This failure occurred before Android SDK package installation, Gradle configuration, or native compilation; it says nothing yet about WinXclipse source compatibility.

The workflow was corrected in commit 9d8d91723c90f25c823b5c000aafa12e3cc66d9e to request only `platform-tools` from setup-android. The next run is 46757681692. At the time of this update it was queued/in progress before Android SDK setup; compilation has still not been attempted.


## Baseline success — 2026-12-01

The exact pinned upstream source now builds successfully in GitHub Actions.

- Successful run: https://github.com/netherfiles/PES17_NATIVE_RECOMP/actions/runs/46764355203
- Upstream commit: `cb50f19e7a83867a6678de96fa36c831d76c6045`
- Gradle task: `:app:assembleWinxclipseDebug`
- Result: `BUILD SUCCESSFUL in 3m 43s`
- CI compiled the `arm64-v8a` native target and completed Kotlin, Java, DEX, packaging, and APK upload steps.
- Artifact: `winxclipse-v0.9.6-upstream-baseline` (temporary CI-signed debug APK ZIP).
- Artifact SHA-256: `92f3c7215d42801cf743ef0fc63c4acdd46e981b08d9acdb2cb62f61559e7852`
- Artifact retention: 7 days from upload.

The upstream repository is now pinned as a Git submodule at `engine/WinXclipse` in the isolated `winxclipse-engine` branch. The submodule points to the exact commit above. CI checks out nested upstream submodules recursively and verifies the pinned commit before building.

The duplicate `libfakeinput.so` packaging issue is handled only in the CI workspace by adding a Gradle `pickFirsts` packaging rule. This does not modify the upstream source commit or the checked-in submodule. The original upstream runtime code and payloads remain intact.

The successful baseline is still not a PES-specific app and has not yet been installed/launched on the user's phone from this artifact. The next gate is to build from the repository submodule, then implement and test the PES-specific launcher flow.
