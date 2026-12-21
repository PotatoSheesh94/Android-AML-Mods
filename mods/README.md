# Mods

Current projects:

- [FightBlock](FightBlock/README.md) - defensive combat behavior prototype.
- [CJ AI](CJAI/README.md) - in-game CJ AI controls and autonomous free-roam controller prototype.
- [Police AI](PoliceAI/README.md) - LAPD1 player-safe police behavior, officer teamwork, dispatch, and contextual voice systems.

Each immediate subdirectory in this folder represents one independent AML mod.

## Adding a mod

1. Create a directory using a clear mod name.
2. Include the mod source, build files, and a mod-specific README.
3. Document the AML version, game/library requirements, supported ABIs, and known limitations.
4. Keep game-specific hooks and offsets inside that mod.
5. Add a build or validation job when the mod has a reproducible build.

Do not place shared utilities here. Put genuinely reusable code in `shared/`.
