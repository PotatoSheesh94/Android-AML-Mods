# Installation notes

The mods in this repository are intended for an existing compatible AML installation. They do not patch, replace, or redistribute the GTA San Andreas APK.

## Target game

- Game: GTA San Andreas Classic for Android
- Package: `com.rockstargames.gtasa`
- Required version for current GTA SA mods: `2.11.311`

## Install a mod

1. Confirm that the installed game reports package `com.rockstargames.gtasa` and version name `2.11.311`.
2. Confirm which native ABI the APK supports.
3. Install an AML runtime version that meets the selected mod's minimum dependency.
4. Download the native library artifact matching the APK ABI.
5. Place the mod folder and library in the AML mods directory for the target game, following the installed AML build's directory convention.
6. Launch the game and inspect AML logs for the mod load message or a version/package rejection.

The documented AML external mods directory is:

```
/sdcard/Android/data/com.rockstargames.gtasa/mods/
```

Some AML builds also support the internal AML mods directory. Follow the path exposed by the AML installation in use.

Do not copy source files into the mods directory. Install the compiled `.so` artifact for the correct ABI.

## CJ AI status

CJ AI currently provides an in-game UI prototype with **CJ AI** and **STOP AI** buttons. It requires AML 1.5.0 or newer. The enable button currently reports that the gameplay controller is not ready. A touchscreen tap outside the mod buttons requests a stop and passes through to the game, but this behavior still needs in-game testing. Physical controller and keyboard override, autonomous wandering, combat, blocking, dodging, and vehicle behavior are not implemented yet.

A successful CI build is not proof of in-game operation. Do not treat the current CJ AI artifact as a finished autonomous gameplay mod.
