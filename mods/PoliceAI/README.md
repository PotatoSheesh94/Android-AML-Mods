# LAPD1 Native Police Behavior

**Mod version:** 0.5.0

An AML mod for GTA San Andreas Android Classic 2.11.311. LAPD1 is model 280. The goal is to keep police behavior, weapons, animations, and speech inside the original GTA SA systems.

## Target and player control

- Package: `com.rockstargames.gtasa`
- Version: `2.11.311`
- Game library: `libGame.so`
- Runtime gameplay remains ARM64-only until the exact ARMv7 game build is verified.
- LAPD1 is checked by model ID 280.
- The local player remains directly controlled. The mod does not take over movement, camera, aiming, shooting, or vehicle controls.
- The local player always remains `PEDTYPE_PLAYER`. The mod never grants, selects, or repeatedly equips a weapon for the player, so the player's current weapon selection, including unarmed, stays under manual control. Living COP pedestrians currently loaded in the game ped pool are configured through GTA's native acquaintance data to respect the player type. Original COP-to-player acquaintance settings are restored when the player changes away from LAPD1.

## Native police loadout and animation

- Backup LAPD1 officers receive the original GTA SA nightstick (weapon 3) and Colt .45 (weapon 22) with a very large ammunition reserve. The mod does not force either weapon onto the local player. The game still handles the player's weapon selection, aiming, firing, and weapon animations.
- LAPD1 uses the game's SWAT animation group from its original model definition. No replacement aiming or firing animation is injected.
- Backup officers use LAPD1 model 280 and native COP pedestrian type. The response vehicle is created with GTA's original vehicle and pedestrian commands. The driver spawns beside the driver's door and uses GTA's native enter-car-as-driver task. The mod waits for the vehicle's driver seat to confirm entry and retries the native task before falling back to on-foot support. Passengers use the native enter-car task, and officers use the native leave-car and follow tasks when they arrive. Officers receive the original nightstick and Colt .45.

## Controls

- **POLICE AI** enables or disables the LAPD1 officer support behavior.
- **STOP AI** removes officers created by this mod.
- **CALL BACKUP** sends a native GTA police vehicle with 2, 3, or 4 LAPD1 officers. Nearby criminal-type pedestrians determine the initial response size. Zero or one nearby criminal requests two officers, two request three, and three or more request four. The same original four-seat LSPD cruiser (model 596) carries all response sizes. Vehicle backup is requested outdoors.
- **JOIN TEAM** asks the officers to stay with your position.
- **LEAVE TEAM** asks the officers to hold their current positions.
- **EDIT BUTTONS** moves and saves the overlay controls.

The overlay intentionally contains only these basic controls. Custom patrol, arrest, pursuit, traffic-control, ride-along, TTS, and voice-volume features are not part of the intended feature set.

## Native speech

The mod does not use Android TextToSpeech or custom written dialogue. The local player's speech entity is still left untouched because the verified Android 2.11.311 speech-entity refresh path has not yet been established. Backup LAPD1 peds rely on the voice group assigned by their original model definition. Therefore the player's LAPD1-specific voice is not yet confirmed. No Rockstar audio is extracted, copied, or redistributed.

## Diagnostics and build

Diagnostics are written to `Download/policeai.log` when Android permits access. The native crash logger also records fatal `SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGILL`, and `SIGFPE` signals, including the signal number, fault address, process ID, and thread ID, before handing the signal back to the previous handler. This is a crash marker, not a full tombstone or native stack trace. The reported `CPad::GetSteeringMode` crash is being isolated by avoiding direct player ped-type and global script relationship mutations. The player weapon grant has been removed so the mod cannot override manual weapon selection. LAPD1 recognition uses the same native acquaintance API as the working CJ AI, applied to COP pedestrians instead of mutating the player. CI does not prove in-game behavior. Device testing is still required.
