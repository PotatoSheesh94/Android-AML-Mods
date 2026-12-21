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
- LAPD1 is treated as a native COP ped, and COP-to-COP respect is configured.
- Police-ignore and wanted-level clearing remain active while LAPD1 is selected.

## Native police loadout and animation

- The player receives the original GTA SA nightstick (weapon 3) and Colt .45 (weapon 22).
- The player and backup officers receive both weapons with a very large ammunition reserve. The game still handles weapon selection, aiming, firing, and weapon animations.
- LAPD1 uses the game's SWAT animation group from its original model definition. No replacement aiming or firing animation is injected.
- Backup officers use LAPD1 model 280 and native COP pedestrian type. The response vehicle is created with GTA's original vehicle and pedestrian commands. The driver uses the native car-driving task, passengers use the native enter-car task, and officers use the native leave-car and follow tasks when they arrive. Officers receive the original nightstick and Colt .45.

## Controls

- **POLICE AI** enables or disables the LAPD1 officer support behavior.
- **STOP AI** removes officers created by this mod.
- **CALL BACKUP** sends a native GTA police vehicle with 2, 3, or 4 LAPD1 officers. Nearby criminal-type pedestrians determine the initial response size. Zero or one nearby criminal requests two officers, two request three, and three or more request four. A standard police cruiser carries two, while the Enforcer carries three or four. Vehicle backup is requested outdoors.
- **JOIN TEAM** asks the officers to stay with your position.
- **LEAVE TEAM** asks the officers to hold their current positions.
- **EDIT BUTTONS** moves and saves the overlay controls.

The overlay intentionally contains only these basic controls. Custom patrol, arrest, pursuit, traffic-control, ride-along, TTS, and voice-volume features are not part of the intended feature set.

## Native speech

The LAPD1 model definition uses the original `VOICE_EMG_LAPD1` voice group. The mod no longer uses Android TextToSpeech or custom written dialogue. Speech is left to GTA SA's native pedestrian speech and AI events. No Rockstar audio is extracted, copied, or redistributed.

The local player is a player-ped rather than an ordinary ambient ped. Rebinding the player's existing speech-audio entity to the LAPD1 voice requires a verified Android 2.11.311 native audio initialization entry point. Desktop offsets from unrelated PC references are not used as Android addresses. Until that Android entry point is verified, this build does not claim that every player-spoken line has switched from CJ's original voice. Backup LAPD1 peds use their model's native LAPD1 voice.

## Diagnostics and build

Diagnostics are written to `Download/policeai.log` when Android permits access. The CI workflow compiles the AML native library and Java overlay. CI does not prove in-game behavior. Device testing is still required.
