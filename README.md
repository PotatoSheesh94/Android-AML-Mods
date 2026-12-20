# Android AML Mods

A collection of independent mods for [Android Mod Loader (AML)](https://github.com/AndroidModLoader/AndroidModLoader).

This repository is intended to host multiple AML mods. Each project lives in its own directory under `mods/`. **FightBlock** is the first planned mod, not the purpose or limit of this repository.

## Repository layout

```text
Android-AML-Mods/
├── mods/
│   ├── FightBlock/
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

The first mod, FightBlock, is being built for classic GTA San Andreas Android 2.11.311 (`com.rockstargames.gtasa`). The AML 1.5.0 development headers are pinned to a specific upstream commit. GitHub Actions builds FightBlock for ARM32 and ARM64. Native compilation does not replace testing with the actual game APK and installed AML runtime.

## Project status

The repository scaffold is being established. Individual mods will be added and built in separate steps. No mod should be described as release-ready until its build and in-game behavior have been tested.
