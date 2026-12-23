# JPatch compatibility audit for Police AI v0.9.76

Audit baseline: `acbcc880bb5e84ba54ac00fec63b766c4e762263` (v0.9.76, workflow #1616)

Target: GTA San Andreas Android v2.11.311, ARM64, including the SA:COOP launcher environment.

## Scope and evidence

The public `AndroidModLoader/JPatch` repository currently exposes a README and license file, but no implementation source files. Its README documents the San Andreas feature set under **GTA:SA v2.10 (64-bit)**. It does not document a GTA:SA v2.11.311 build or provide source code for safely porting the named patches.

Reference: https://github.com/AndroidModLoader/JPatch

This audit therefore records overlap and compatibility risks. It does not copy offsets, binary patches, or undocumented implementation details into Police AI.

## Relevant JPatch features

| JPatch feature | Documented behavior | Relationship to Police AI v0.9.76 | Decision |
| --- | --- | --- | --- |
| `SP_FixRoadblockCopWeapons` | Keeps SWAT, FBI, and Army roadblock officers using their issued weapons. | Police AI grants and selects weapons for its own dispatched backup officers. It does not implement the ambient roadblock weapon fix. | Do not recreate the global roadblock fix in Police AI. Keep backup loadouts limited to mod-managed officers. |
| `SP_FixVehicleChaseHeight` | Uses the target's elevation when calculating vehicle pursuit routes. | Police AI assigns GTA's native `POLICE_HELI_CHASE_ENTITY` task to its SWAT helicopter. This may benefit from a game-level pursuit fix, but the documented patch does not establish its behavior on v2.11.311. | Do not duplicate route calculation. Verify JPatch behavior in the actual target game before making any pursuit changes. |
| `SP_FixBikerCopDriveBy` | Stops biker cops from continuing to shoot after a chase ends. | The v0.9.76 Police AI code does not implement biker-cop chase or drive-by behavior. | No Police AI change required. |
| Enemy accuracy after vehicle use | JPatch documents a SilentPatch fix for enemies becoming too accurate after the player has been in a car. | Police AI explicitly sets accuracy and shoot rate for its own backup officers as part of its custom combat profile. This is separate from the global enemy accuracy bug. | Preserve the intentional backup profile. Do not add a global accuracy hook. Test with and without JPatch to detect unintended interaction. |
| `SP_FixRiotHelicopterPanic` | Prevents ambient police helicopters from making recruited gang members flee during missions. | Not part of Police AI's backup protection or dispatch behavior. | No Police AI change required. |

## Baseline code checks

- Backup officers receive their agency-specific weapon loadout through `GrantBackupAgencyLoadout`.
- Mod-managed backup officers receive their explicit accuracy, fire-rate, and weapon-skill profile through `ApplyBackupCombatProfile`.
- The SWAT helicopter uses GTA's native SCM `POLICE_HELI_CHASE_ENTITY` opcode (`0x0727`) rather than a custom route solver.
- The baseline contains no implementation of JPatch's roadblock weapon fix or biker-cop post-chase drive-by fix.

## Compatibility rules

1. Keep v0.9.76 as the source baseline for any follow-up implementation.
2. Do not copy GTA VC, PC, or GTA SA v2.10 offsets or patches into the v2.11.311 Android AML mod.
3. Do not add duplicate global roadblock, biker-cop, or vehicle-pursuit fixes to Police AI.
4. Keep Police AI's agency-specific backup loadouts and combat profile separate from global ambient-ped fixes.
5. Test the exact GTA SA v2.11.311 ARM64 game build with the current SA:COOP release and its bundled JPatch before treating any JPatch feature as available or compatible.
6. If a reproducible conflict is found, isolate it with logs and a minimal test before changing Police AI.

## Conclusion

No JPatch feature in the public README justifies a code change to Police AI v0.9.76 at this time. The safest result is to preserve the baseline and avoid duplicate global fixes. The native helicopter pursuit path is the main area worth validating in-game because it may be affected by JPatch's vehicle-chase-height fix.
