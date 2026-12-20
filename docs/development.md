# Development guide

## 1. AML compatibility first

Use the official [Android Mod Loader repository](https://github.com/AndroidModLoader/AndroidModLoader) as the source of truth for its API and build template.

The upstream project provides a native mod template using the Android NDK build system. Follow that template for the initial native mod integration rather than assuming that a generic CMake project is compatible with AML.

## 2. Mod isolation

Every mod belongs in `mods/<ModName>/` and should own its:

- Native source files
- AML module declaration and metadata
- Build configuration
- Mod-specific documentation
- Tests or validation scripts

A mod must not rely on another mod being installed unless that dependency is explicitly declared and documented through AML.

## 3. ABI and game support

Declare the ABIs actually built by the mod. Do not advertise universal ABI support unless CI produces artifacts for those ABIs and they have been tested.

Record the exact game build and AML version used for testing. GTA San Andreas Android and SA-MP Android must be treated as separate compatibility targets.

## 4. Safe native development

- Verify function signatures and offsets for each supported game build.
- Check pointers and library handles before use.
- Avoid unbounded memory writes and unverified hooks.
- Keep optional integrations from preventing the base mod from loading.
- Log useful errors without crashing the game.
- Do not package or redistribute copyrighted game libraries or APK files.

## 5. Build process

The first mod should follow the official AML `template_of_mod` structure and Android NDK configuration. Build automation will be expanded once the template and supported ABI matrix are pinned in this repository.

The current workflow validates repository structure only. A passing validation workflow is not evidence that a native mod compiles or works in-game.
