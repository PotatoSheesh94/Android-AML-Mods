# Compatibility policy

## Current mod targets

### FightBlock

- Game: classic GTA San Andreas Android 2.11.311
- Android package: `com.rockstargames.gtasa`
- AML runtime minimum: 1.2.1
- AML development headers: `IAML_VER 01050000`
- CI ABI targets: `armeabi-v7a` and `arm64-v8a`

### CJ AI

- Game: classic GTA San Andreas Android 2.11.311
- Android package: `com.rockstargames.gtasa`
- AML runtime minimum: 1.5.0 because the project uses the current DEX injection and app-version APIs
- AML development headers: `IAML_VER 01050000`
- CI ABI targets: `armeabi-v7a` and `arm64-v8a`
- Current feature status: in-game UI prototype only. Autonomous gameplay is not implemented.

## Important distinctions

The AML upstream Releases page currently identifies 1.2.1 as its latest published release, while the current main-branch documentation and vendored headers identify API 1.5.0. This repository pins the 1.5.0 development header snapshot. The installed AML runtime still needs to be identified and tested. CJ AI requires a runtime that actually provides the 1.5.0 API. FightBlock retains its separate 1.2.1 minimum.

The GTA version string does not identify the APK's CPU ABI or binary hash. Different modified APKs may package different native libraries or modifications even when they report version 2.11.311.

## What CI can prove

- Repository layout and pinned-header checks pass.
- Native mods compile for each ABI in the CI matrix.
- CJ AI's Java overlay source can be compiled and converted into DEX before native compilation.

## What requires the user's device

- The installed APK reports the expected package and version.
- The installed APK contains the ABI selected for installation.
- The user's AML runtime loads the library successfully.
- The CJ AI buttons appear and respond to touches.
- Game-specific AI behavior works without crashes.

Never claim full runtime compatibility from a compile-only CI result.
