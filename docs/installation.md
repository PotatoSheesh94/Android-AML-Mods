# Installation notes

AML describes the mod directory as:

```text
/sdcard/Android/data/<game-package>/mods
```

The exact path depends on the target application's package name and Android storage access rules.

General process:

1. Install a compatible AML setup for the target game.
2. Obtain the mod's compiled shared library from a release built for the correct ABI.
3. Follow the mod-specific instructions for its configuration files and dependencies.
4. Place the mod files in the target game's AML mods directory.
5. Launch the game and check the mod logs for loading errors.

Do not install source files in place of compiled native libraries. Do not modify or replace the original APK unless a specific, separately documented requirement makes that unavoidable.
