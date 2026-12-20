# Development guide

## 1. Official AML source and API

The vendored AML mod template is pinned to official upstream commit:

`RusJJ/AndroidModLoader@69451dcf99c00b25a666e40cebf990551bb6d145`

The snapshot is stored under `shared/aml/`. Its `iaml.h` declares `IAML_VER 01050000` (AML 1.5.0 API headers). This follows the current upstream main branch documentation and avoids silently compiling against an old or moving header set.

Important release distinction: the upstream GitHub Releases page currently identifies 1.2.1 as its latest published release, while the current main-branch documentation and headers identify the 1.5.0 API. We pin the source snapshot and API explicitly. Do not assume the 1.5.0 API header level is the same thing as the latest published binary release. FightBlock declares AML 1.2.1 as its minimum runtime dependency. CJ AI declares AML 1.5.0 because it uses the current DEX injection and app-version interface methods.

Official sources:
- https://github.com/RusJJ/AndroidModLoader
- https://github.com/RusJJ/AndroidModLoader/blob/main/docs/DOCUMENTATION_EN.MD
- https://github.com/RusJJ/AndroidModLoader/tree/69451dcf99c00b25a666e40cebf990551bb6d145

## 2. Native build system

Use the upstream Android NDK `ndk-build` template, not CMake by default. Each native mod owns its `Android.mk` and `Application.mk`. Shared AML headers and helper sources are stored in `shared/aml/`.

FightBlock and CJ AI compile for `armeabi-v7a` and `arm64-v8a` in GitHub Actions. CJ AI first compiles its Java control surface, converts all generated Java class files into DEX, embeds that DEX into a generated C++ header, and then builds the native AML library. This proves compilation for both ABIs, not that both ABIs exist in every GTA SA APK.

## 3. Game-version targeting

Both current mods target classic GTA San Andreas Android:

- Package: `com.rockstargames.gtasa`
- App version name: `2.11.311`

Each mod must check its own target package and version before installing game-specific behavior. Do not assume the game version code from the marketing version. Record the actual versionCode, APK architecture, and native library hash from the user's installed APK before using build-specific addresses.

## 4. CJ AI control surface

CJ AI uses AML's documented `InjectSmaliDEX` API to load a small Java class into the game process. The class attaches two Android buttons to the current Activity. The buttons call a registered native callback. AML's text overlay is not used as a button because overlay text is touch-through.

The first milestone verifies UI injection and callback delivery. A touchscreen touch outside the two mod buttons requests an immediate stop and is passed through to the game. This listener still needs in-game testing and does not detect physical controller or keyboard input. The mod deliberately does not control CJ yet. The controller remains disabled until movement, task, combat, vehicle, mission-state, and player-input functions are verified for the exact 2.11.311 binary. Never substitute guessed offsets.

## 5. Mod isolation

Every mod belongs in `mods/<ModName>/` and owns its native source, AML declaration, build configuration, documentation, tests, and compatibility claims. Shared code belongs in `shared/` only when it is genuinely reusable.

## 6. ABI and binary compatibility

AML supports ARM32 (`armeabi-v7a`) and ARM64 (`arm64-v8a`) mod builds. CI compiles both. A particular game APK may contain only one ABI. Runtime support must be limited to the ABIs actually present and tested in the target APK.

## 7. Safe native development

- Verify function signatures and offsets against the exact target binary.
- Do not reuse GTA SA 2.10 hard-coded addresses for 2.11.311.
- Prefer verified symbols or pattern checks where available.
- Check pointers and library handles before use.
- Avoid unbounded memory writes and unverified hooks.
- Keep unsupported game builds inactive.
- Stop autonomous control immediately on manual override.
- Keep mission automation disabled.
- Do not package or redistribute copyrighted game libraries or APK files.

## 8. Validation levels

A passing CI run has distinct meanings:

1. Repository validation checks expected files and API pinning.
2. Native CI builds check that the `.so` compiles for each matrix ABI.
3. Device testing checks AML loading and actual in-game behavior.

Only level 3 can establish runtime compatibility with GTA SA 2.11.311.
