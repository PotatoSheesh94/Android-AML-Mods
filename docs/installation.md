# Installation notes

The mods in this repository are intended for an existing compatible AML installation. They do not patch, replace, or redistribute the GTA San Andreas APK.

## Target game

- Game: GTA San Andreas Classic for Android
- Package: \`com.rockstargames.gtasa\`
- Required version for current GTA SA mods: \`2.11.311\`

## AML runtime requirements

- **FightBlock:** AML 1.4.0 or newer for injected Java touch controls.
- **CJ AI:** AML 1.5.0 or newer for its current API usage.

## Install a mod

1. Confirm that the installed game reports package \`com.rockstargames.gtasa\` and version name \`2.11.311\`.
2. Confirm which native ABI the APK supports.
3. Install an AML runtime version that meets the selected mod's minimum dependency.
4. Download the native library artifact matching the APK ABI.
5. Place the mod folder and library in the AML mods directory for the target game, following the installed AML build's directory convention.
6. Launch the game and inspect AML logs for the mod load message or a version/package rejection.

The documented AML external mods directory is:

\`\`\`
/sdcard/Android/data/com.rockstargames.gtasa/mods/
\`\`\`

Some AML builds also support the internal AML mods directory. Follow the path exposed by the AML installation in use.

Do not copy source files into the mods directory. Install the compiled \`.so\` artifact for the correct ABI.

## FightBlock

FightBlock adds a **HOLD TO BLOCK** button. Hold it during melee combat to request the game's native defensive block input. Release it to return to normal input. It targets the exported \`CPad::GetBlock()\` symbol in \`libGame.so\`. Modified APKs that do not export this symbol will leave the mod inactive.

The overlay and hook still require in-game testing on the target device. A successful CI build is not proof that the installed APK exports the expected symbol or that the block animation plays correctly.

## CJ AI status

CJ AI currently has a basic autonomous wandering prototype with **CJ AI** and **STOP AI** buttons. It is not a complete NPC brain. Obstacle awareness, combat reactions, defensive behavior, vehicle behavior, and full hardware-controller override remain incomplete. Mission automation is out of scope.
