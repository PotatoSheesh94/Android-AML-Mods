# Installation notes

FightBlock is intended for an existing compatible AML installation. It does not patch, replace, or redistribute the GTA San Andreas APK.

## Target game

- Game: GTA San Andreas classic for Android
- Package: com.rockstargames.gtasa
- Required version: 2.11.311

## Install

1. Confirm that the installed game reports package com.rockstargames.gtasa and version name 2.11.311.
2. Confirm which native ABI the APK supports.
3. Install a compatible AML build for that game installation.
4. Download the FightBlock native library artifact matching the APK ABI.
5. Place the mod folder and library in the AML mods directory for the target game, following the installed AML build's directory convention.
6. Launch the game and inspect AML logs for the FightBlock load message or a version/package rejection.

The documented AML external mods directory is:

    /sdcard/Android/data/com.rockstargames.gtasa/mods/

Some AML builds also support the internal AML mods directory. Follow the path exposed by the AML installation in use.

Do not copy source files into the mods directory. Install the compiled .so artifact for the correct ABI.

## Important

The current FightBlock scaffold only performs package, version, and game-library checks. It does not implement the blocking feature yet. A successful CI build is not proof of in-game operation.
