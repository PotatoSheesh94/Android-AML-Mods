# LAPD1 Police AI

**Mod version:** 0.4.0

An independent AML mod for GTA San Andreas Android Classic 2.11.311. The player uses LAPD1 (model 280) and retains full direct control. Police AI commands operate only on pedestrians spawned and tracked by this mod, plus a selected criminal pedestrian for investigation, pursuit, or surrender behavior.

## Target and safety checks

- Package: \`com.rockstargames.gtasa\`
- Version: \`2.11.311\`
- Game library: \`libGame.so\`
- Runtime gameplay is currently ARM64-only.
- Runtime requires GNU build ID `84a3af6e60203efe45dc9f06b77ce5ca9e9dacc9`, documented by the SA:COOP Android 2.11.311 source reference. The separately published SHA-256 file checksum is not calculated by this runtime guard.
- LAPD1 player model check: model 280.
- The local player remains directly controlled at all times. The local player ped is never assigned tasks, moved, frozen, or added to an AI-controlled group.
- No camera, pad, steering, accelerator, brake, weapon, or movement input is intercepted.
- The native command queue is drained from the game's script-processing thread, not from the Android overlay callback.

The user-provided SHA-256 reference is a file hash. The runtime check uses the loaded ELF GNU build ID from the 2.11.311 launcher reference. These are different fingerprints and are not interchangeable.

## Automatic LAPD1 police identity

This identity feature activates automatically whenever the local player uses LAPD1 model 280. It does not require the POLICE AI toggle.

- The player pedestrian is temporarily assigned the native COP pedestrian type while LAPD1 is active. This makes ordinary police AI treat the player as another officer for police-to-police reactions.
- The native COP-to-COP relationship is explicitly configured as respect.
- The game is told to ignore the player for police response, regardless of crimes or wanted state.
- The wanted level is cleared continuously while LAPD1 is active, so a star cannot remain visible if another game system briefly sets one.
- When the player changes away from LAPD1, the previous pedestrian type is restored and the police-ignore setting is disabled.
- The identity feature is independent of backup officers and the Police AI enable/disable button.

This intentionally suppresses wanted stars while using LAPD1, including during free roam. Missions that require the player to gain a wanted level may not behave as originally designed.

## Implemented gameplay actions

- **POLICE AI** enables or disables the system after checking that the player model is LAPD1.
- **STOP AI** removes the mod-created officers and stops the system.
- **CALL BACKUP** streams and creates up to four LAPD officers near the player, subject to pedestrian pool capacity.
- **JOIN TEAM** orders the spawned officers to follow the player's position.
- **LEAVE TEAM** orders the officers to hold position.
- **PATROL** gives officers the game's standard wander task.
- **FOLLOW PARTNER** orders officers to maintain a loose walking formation near the player.
- **HOLD POSITION** gives officers a stand-still task.
- **INVESTIGATE** searches the nearby pedestrian pool for a living criminal-type ped and sends officers toward that ped.
- **PURSUIT** assigns the game's on-foot combat task to the nearest living criminal-type ped.
- **ARREST** orders the nearest living criminal-type ped to put their hands up and sends officers to approach and watch them.
- **RADIO** speaks an original dispatch line.
- **VOICE ON/OFF** enables or disables the original spoken lines.
- **VOICE VOLUME** adjusts and saves the TTS volume.
- **RIDE ALONG** orders mod-created officers into available passenger seats while the player is driving. The player remains the driver.
- **EXIT VEHICLE** orders the mod-created officers to leave their current vehicles. Officers also disembark automatically when the player returns on foot.
- **GREET PARTNER** turns officers toward the player and plays an original greeting line.
- **OFFICER CHAT** starts a short original TTS conversation while officers keep watch.
- **GUARD AREA** positions officers around the player and has them maintain a perimeter.
- **TRAFFIC CONTROL** cycles through GTA San Andreas police traffic-stop, come-forward, left-turn, and move-along animations.
- **DISPATCH CRUISER** spawns a Los Santos police cruiser with an AI driver and orders it to approach and follow the player position.
- **DISMISS CRUISER** removes the mod-created cruiser and its driver. Cruiser dispatch is restricted to outdoor areas.
- **VEHICLE PURSUIT** finds the nearest living criminal-type pedestrian who is inside a vehicle and redirects the cruiser to chase their current position.

## Voice lines

The spoken lines are original dialogue delivered through Android TextToSpeech. Voice availability, accent, and quality depend on the device's installed TTS engine and language data. These are not Rockstar voice recordings and are not inserted into the game's audio banks. The included \`VOICE_LINES.md\` contains the dialogue script.

## Current limitations

- Backup officers are on-foot LAPD peds. DISPATCH CRUISER adds one separate AI-driven cruiser. Full multi-unit cruiser convoys, siren/lightbar control, and advanced escort formations are not implemented. Ride-along uses available passenger seats in the player-driven vehicle only.
- Criminal detection currently uses the game's criminal ped type and proximity. It is not a full crime-event scanner.
- ARREST currently orders a suspect to raise their hands and sends officers to approach. It does not yet run a complete cuffing, escort, or police-station booking sequence.
- PURSUIT uses the native on-foot run-to-actor task, so officers chase and approach rather than automatically attacking. VEHICLE PURSUIT uses repeated cruiser drive-to-coordinate orders against a moving criminal vehicle, not a dedicated police pursuit task. Full wanted-level integration, cuffing, escort, booking, and tactical cover are not implemented.
- A dedicated handheld radio animation, tactical cover behind world objects, and automatic traffic detection are not implemented yet. Radio calls use original TTS lines and a police ambient animation.
- CI builds verify compilation only. In-game behavior, task safety, streaming behavior, and crash resistance still require device testing.

## Diagnostics

The mod writes readable diagnostics to `/storage/emulated/0/Download/policeai.log` when Android permits the game process to write to public Downloads. If storage restrictions block that path, use the AML logger or logcat output.

## Build

The repository workflow builds the Police AI native library and Java overlay for both ABIs. The gameplay backend intentionally refuses to activate on ARMv7 until that exact library build is verified for that ABI.
