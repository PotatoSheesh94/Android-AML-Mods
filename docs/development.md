# Development guide

## 1. Official AML source and API

The vendored AML mod template is pinned to official upstream commit:

RusJJ/AndroidModLoader@69451dcf99c00b25a666e40cebf990551bb6d145

The snapshot is stored under shared/aml/. Its iaml.h declares IAML_VER 01050000 (AML 1.5.0 API headers). This follows the current upstream main branch documentation and avoids silently compiling against an old or moving header set.

Important release distinction: the upstream GitHub Releases page currently identifies 1.2.1 as its latest published release, while the current main-branch documentation and headers identify the 1.5.0 API. We pin the source snapshot and API explicitly. Do not assume the 1.5.0 API header level is the same thing as the latest published binary release. FightBlock declares AML 1.2.1 as its minimum runtime dependency. To avoid calling the newer GetAppVersionName vtable entry, it reads the installed package version through Android PackageManager using GetJNIEnvironment and GetAppContextObject, which are present in the 1.2.1 interface. The 1.5.0 header's older virtual-method prefix is retained for the methods used by this scaffold.

Official sources:
- https://github.com/RusJJ/AndroidModLoader
- https://github.com/RusJJ/AndroidModLoader/blob/main/docs/DOCUMENTATION_EN.MD
- https://github.com/RusJJ/AndroidModLoader/tree/69451dcf99c00b25a666e40cebf990551bb6d145

## 2. Native build system

Use the upstream Android NDK ndk-build template, not CMake by default. Each native mod owns its Android.mk and Application.mk. Shared AML headers and helper sources are stored in shared/aml/.

The FightBlock CI build compiles both armeabi-v7a and arm64-v8a with Android NDK 27.2.12479018. This proves compilation for both ABIs, not that both ABIs exist in every GTA SA APK.

## 3. Game-version targeting

FightBlock's explicit target is classic GTA San Andreas Android:

- Package: com.rockstargames.gtasa
- App version name: 2.11.311

The mod checks the real package and exact app version name before proceeding. It must not install hooks for a different version.

Do not assume the game version code from the marketing version. Record the actual versionCode, APK architecture, and native library hash from the user's installed APK before using build-specific addresses.

## 4. Mod isolation

Every mod belongs in mods/<ModName>/ and owns its native source, AML declaration, build configuration, documentation, tests, and compatibility claims. Shared code belongs in shared/ only when it is genuinely reusable.

## 5. ABI and binary compatibility

AML supports ARM32 (armeabi-v7a) and ARM64 (arm64-v8a) mod builds. CI compiles both. A particular game APK may contain only one ABI. Runtime support must be limited to the ABIs actually present and tested in the target APK.

## 6. Safe native development

- Verify function signatures and offsets against the exact target binary.
- Do not reuse GTA SA 2.10 hard-coded addresses for 2.11.311.
- Prefer verified symbols or pattern checks where available.
- Check pointers and library handles before use.
- Avoid unbounded memory writes and unverified hooks.
- Keep unsupported game builds inactive.
- Do not package or redistribute copyrighted game libraries or APK files.

## 7. Validation levels

A passing CI run has distinct meanings:
1. Repository validation checks expected files and API pinning.
2. Native CI builds check that the .so compiles for each matrix ABI.
3. Device testing checks AML loading and actual in-game behavior.

Only level 3 can establish runtime compatibility with GTA SA 2.11.311.
