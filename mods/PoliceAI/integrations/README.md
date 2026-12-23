# SA:COOP native backup officer blip integration

These patches move remote backup blip creation into SA:COOP. Players who only need to see another player's police backups do not need the Police AI AML mod. They do need an SA:COOP client built with the matching source patch.

## Source revisions

The patches were prepared against these public source revisions:

- Android launcher: `Karimov-Akbar/sa-coop-android`, source revision `6c8e3bda3dd9e6eb4d7e6356f6f425c09033a168fd2ec47727ad348825e44f57`.
- PC client: `Karimov-Akbar/sa-coop`, source revision `020fce879efec5fcf8ee993bada953a9cd657cd7`.

The Android launcher README identifies GTA San Andreas Android 2.11.311 as its target. The Android source already serializes an `extra` byte in `WirePedState`, and the PC source serializes the corresponding `PedSyncState::extra` byte. The server relays game messages without parsing their payloads. The patch reserves bit 1 in that existing byte, so it does not add a field, packet, or message ID.

## Apply the Android patch

From a checkout of `Karimov-Akbar/sa-coop-android` at the revision above, copy `sa-coop-android-backup-blips.patch` from this directory into the repository root, then run:

```sh
git apply --check sa-coop-android-backup-blips.patch
git apply sa-coop-android-backup-blips.patch
```

Build the Android SA:COOP project using its existing build workflow and install the resulting updated launcher on every Android client that should display remote backup blips.

## Apply the PC patch

For PC clients, use a checkout of `Karimov-Akbar/sa-coop` at the revision above. Copy `sa-coop-pc-backup-blips.patch` into its repository root, then run:

```sh
git apply --check sa-coop-pc-backup-blips.patch
git apply sa-coop-pc-backup-blips.patch
```

Build and distribute the updated PC client to players who should display the blips. Android and PC clients use the same existing `extra` bit.

## Marker policy

SA:COOP marks a ped only when all of these match:

| Agency | GTA model | Required active weapon |
| --- | ---: | ---: |
| LAPD1 | 280 | Colt .45, 22 |
| SWAT | 285 | Micro SMG, 28 |
| FBI | 286 | MP5, 29 |
| Soldier | 287 | M4, 31 |

The source owner must also classify the ped as `PEDTYPE_MISSION4` (27), which is how this Police AI build creates managed backup officers. The mirrored ped's local civilian class does not replace the owner type stored in the network ped record.

On a receiving client, SA:COOP creates a native GTA blip attached to the mirrored pedestrian, colors it blue, uses scale 2, and displays it on both radar and pause map. The existing gang-war wave blip behavior remains supported. SA:COOP removes the blip when the marker clears, the officer dies, or the mirror is deleted.

## Important limits

- Every client that needs to display these blue markers must run the patched SA:COOP build. Stock SA:COOP clients will still receive and show the pedestrians, but will ignore the new meaning of the existing extra bit.
- Police AI remains required only on the player device that creates and controls the backup officers.
- No use is made of `CPed::bDontDragMeOutCar` or `F_NO_DRAG` for identification. Those retain their original gameplay meaning.
- The Android and PC source patches must be kept in sync because both clients share the same pedestrian state format.
- Automated source checks and successful builds do not replace a live two-player test. Verify the markers on both clients while officers walk, enter vehicles, die, and despawn.

## Upstream access

The upstream SA:COOP repositories were readable but this GitHub integration did not have permission to create branches or push changes there. These patches are included in the AML repository so they can be applied to a fork or submitted by a maintainer. No upstream change is claimed until the patches are actually merged and the updated SA:COOP builds are distributed.

## Additional development references

These repositories are also useful when maintaining Police AI for the exact Android game and loader:

- [GTA SA Android 2.11.311 reference fork](https://github.com/sampzone/GTA_2.11.311/tree/bcdb741cc0ff3bdd5d90fac58d005a11c94df7d0): use for version-specific Android integration and native reference material. It is not a complete decompilation of Rockstar's pedestrian AI or task manager.
- [AndroidModLoader source and documentation](https://github.com/AndroidModLoader/AndroidModLoader): use for AML 1.5.0 lifecycle, hooks, symbol resolution, memory patching, and ARM32/ARM64 build requirements.
- [SA:COOP Android source](https://github.com/Karimov-Akbar/sa-coop-android): use for Android pedestrian pools, network ped state capture, mirrored peds, and native blip handling.
- [SA:COOP PC source](https://github.com/Karimov-Akbar/sa-coop): use to keep the shared pedestrian wire state and PC mirror behavior compatible with the Android client.

Police AI remains an AML plugin for GTA SA Android 2.11.311. These references do not justify borrowing addresses or object layouts from a different GTA build. Verify each target-specific address, symbol, structure offset, and calling convention against the 2.11.311 ARM64 or ARMv7 binary and the current SA:COOP source before using it.
