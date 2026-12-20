# Compatibility policy

## Current verified build target

FightBlock is being developed for classic GTA San Andreas Android 2.11.311:

- Android package: com.rockstargames.gtasa
- App version name: 2.11.311
- AML runtime minimum: 1.2.1
- AML development headers: IAML_VER 01050000
- AML source snapshot: RusJJ/AndroidModLoader commit 69451dcf99c00b25a666e40cebf990551bb6d145
- CI ABI targets: armeabi-v7a and arm64-v8a

## Important distinctions

The AML upstream Releases page and the AML main-branch development headers do not currently report the same version level. The latest published release is 1.2.1, while the current main-branch documentation and vendored headers identify API 1.5.0. This repository pins the 1.5.0 development header snapshot. The installed AML runtime still needs to be identified and tested.

The GTA version string does not identify the APK's CPU ABI or binary hash. Different modified APKs may package different native libraries or modifications even when they report version 2.11.311.

## What CI can prove

- Repository layout and pinned-header checks pass.
- FightBlock compiles as an Android native shared library for each ABI in the CI matrix.

## What requires the user's device

- The installed APK reports the expected package and version.
- The installed APK contains the ABI selected for installation.
- The user's AML runtime loads the library successfully.
- FightBlock's game hooks and defensive behavior work without crashes.

Never claim full runtime compatibility from a compile-only CI result.
