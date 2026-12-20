# FightBlock

FightBlock is the first planned mod in this general-purpose AML mods repository.

## Target compatibility

- Game: Grand Theft Auto: San Andreas for Android, classic edition
- Package: com.rockstargames.gtasa
- Required game version name: 2.11.311
- AML runtime minimum: 1.2.1
- AML headers: pinned snapshot from official AML commit 69451dcf99c00b25a666e40cebf990551bb6d145
- Header API guard: IAML_VER >= 01050000
- The app version is read through Android PackageManager using AML JNI methods available since 1.2.1
- Build ABIs: armeabi-v7a and arm64-v8a

## Current status

The native AML scaffold now checks the real package name and exact app version before proceeding. It also checks that the GTA game library is present. It does not install hooks or change gameplay yet.

A successful Android NDK build proves that the native library compiles for the selected ABI. It does not prove that the game accepts the library or that the blocking behavior works in-game.

## Compatibility safeguards

- Reject any package other than com.rockstargames.gtasa.
- Reject any app version name other than 2.11.311.
- Do not install game hooks until their signatures and addresses are verified against the target 2.11.311 binary.
- Do not reuse 2.10 offsets for 2.11.311.
- Keep unsupported builds inactive rather than risking a crash.

## Next implementation work

1. Verify the actual ABI(s) present in the user's installed APK.
2. Verify the target game's native library and symbols for 2.11.311.
3. Implement the hold-to-block behavior using verified functions and safe hook handling.
4. Test on the actual game and AML installation before claiming runtime compatibility.
