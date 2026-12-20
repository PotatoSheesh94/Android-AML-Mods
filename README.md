# Android AML Mods

A collection of independent mods for [Android Mod Loader (AML)](https://github.com/AndroidModLoader/AndroidModLoader).

This repository is intended to host multiple AML mods. Each project lives in its own directory under `mods/`. **FightBlock** and **CJ AI** are independent GTA San Andreas mods. This repository remains open to unrelated AML mods as well.

## Repository layout

```text
Android-AML-Mods/
├── mods/
│   ├── FightBlock/
│   ├── CJAI/
│   └── README.md
├── shared/
│   ├── include/
│   └── src/
├── docs/
│   ├── development.md
│   └── installation.md
└── .github/
    └── workflows/
        └── validate.yml
```

Each mod should remain independently maintainable and should document its own requirements, supported games, Android versions, and CPU architectures.

## Compatibility principles

- Target AML rather than modifying the original game APK.
- Keep game-specific code isolated inside the relevant mod.
- Reuse code from `shared/` only when it is genuinely common.
- Declare and test supported ABIs explicitly.
- Treat GTA San Andreas and SA-MP Android compatibility as separate claims that must be verified for each mod.
- Do not assume that every mod works with every game or AML installation.

## Development

Read the [development guide](docs/development.md), [compatibility policy](docs/compatibility.md), and [installation notes](docs/installation.md) before adding or installing a mod.

## Upstream project

- [Android Mod Loader](https://github.com/RusJJ/AndroidModLoader)
- [Pinned AML template snapshot](shared/aml/README.md)

## Initial compatibility target

FightBlock and CJ AI target classic GTA San Andreas Android 2.11.311 (`com.rockstargames.gtasa`). CJ AI adds an in-game button prototype using AML's DEX injection API. Its autonomous gameplay controller is not implemented until the game's task and input functions are verified for this exact binary. GitHub Actions builds each native mod for ARM32 and ARM64. Native compilation does not replace testing with the actual game APK and installed AML runtime.

## Project status

The repository contains separate FightBlock and CJ AI project scaffolds. No mod should be described as release-ready until its build and in-game behavior have been tested.
