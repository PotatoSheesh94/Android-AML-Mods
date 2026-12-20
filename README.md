# Android AML Mods

A collection of independent mods for [Android Mod Loader (AML)](https://github.com/AndroidModLoader/AndroidModLoader).

Each project lives in its own directory under `mods/`. **FightBlock** and **CJ AI** are independent GTA San Andreas mods. The repository can host unrelated AML mods as well.

## Repository layout

```text
Android-AML-Mods/
├── mods/
│   ├── FightBlock/
│   ├── CJAI/
│   └── README.md
├── shared/
│   └── aml/
├── docs/
└── .github/workflows/
```

## Compatibility principles

- Target AML rather than modifying the original game APK.
- Keep game-specific code isolated inside the relevant mod.
- Reuse code from `shared/` only when it is genuinely common.
- Declare and test supported ABIs explicitly.
- Treat GTA San Andreas and SA-MP Android compatibility as separate claims.
- Do not assume that every mod works with every game or AML installation.

## Development

Read the [development guide](docs/development.md), [compatibility policy](docs/compatibility.md), and [installation notes](docs/installation.md) before adding or installing a mod.

## Upstream project

- [Android Mod Loader](https://github.com/RusJJ/AndroidModLoader)
- [Pinned AML template snapshot](shared/aml/README.md)

## Current compatibility target

FightBlock and CJ AI target classic GTA San Andreas Android 2.11.311 (`com.rockstargames.gtasa`). CJ AI includes an in-game control overlay and a basic autonomous wandering prototype. Its current movement backend hooks the two player walk-axis accessors in `libGame.so`. Experimental vehicle avoidance remains disabled in standard builds while its scanner hook, game-structure reads, and task injection receive separate runtime validation.

GitHub Actions builds the native libraries for ARM32 and ARM64. The ARMv7 build is a cross-ABI compile check unless a compatible game package and runtime are verified. Native compilation does not replace testing with the actual game APK and installed AML runtime.

## Project status

The repository contains working mod implementations at different maturity levels. CJ AI's basic movement has been reported to run without the earlier crash after disabling experimental vehicle avoidance. This is user-reported runtime feedback, not a guarantee of long-session stability. FightBlock and all other features still require their own in-game verification before being described as release-ready.
