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

Read [the development guide](docs/development.md) before adding a mod. See [installation notes](docs/installation.md) for the general AML mod location.

## Upstream project

- [Android Mod Loader](https://github.com/AndroidModLoader/AndroidModLoader)
- [AML documentation and mod template](https://github.com/AndroidModLoader/AndroidModLoader/tree/main/template_of_mod)

## Project status

The repository scaffold is being established. Individual mods will be added and built in separate steps. No mod should be described as release-ready until its build and in-game behavior have been tested.
