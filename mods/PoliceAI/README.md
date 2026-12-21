# Police AI

Police AI is a separate Android Mod Loader (AML) project for Grand Theft Auto: San Andreas Classic Android. It is designed around the LAPD1 player model and NPC-style police behavior while preserving direct player control.

## Target

- Game package: `com.rockstargames.gtasa`
- Exact game version: `2.11.311`
- Game library: `libGame.so`
- AML API headers: pinned 1.5.0
- Runtime target ABI: `arm64-v8a`
- CI compile checks: `armeabi-v7a` and `arm64-v8a`

This mod does not patch or redistribute the game APK or game libraries.

## Non-negotiable player-control rule

The local player remains directly controlled. Police AI must never silently replace player movement, camera, weapon, vehicle, steering, accelerator, brake, or handbrake input. Joining a police team must not recruit the player as an AI-controlled follower. AI tasks are intended for surrounding police officers and explicitly requested contextual actions only.

The first gameplay release must verify the active player model is LAPD1 (model ID 280) before enabling LAPD1-specific behavior. Until the exact 2.11.311 player-ped accessor and model-check path are verified, the prototype does not install gameplay hooks or issue game tasks.

## Planned systems

1. **Player-safe police profile** - LAPD1 identity detection, police animation/voice profile, and contextual reactions without replacing player controls.
2. **Officer teamwork** - join/leave a nearby officer team, partner spacing, follow-partner and hold-position commands, and natural regrouping.
3. **Dispatch and backup** - radio call state, nearby officer discovery, backup request queue, response coordination, and cancellation.
4. **Police routines** - patrol, observation, radio gestures, greetings, conversations, investigation, and return-to-duty behavior.
5. **Incident response** - contextual warnings, suspect pursuit, arrest interactions, threat reactions, and officer protection. Mission automation is out of scope.
6. **Police vehicles** - officer passenger/driver coordination and safe vehicle entry/exit, with manual player driving preserved.
7. **Voice system** - contextual police voice events, cooldowns, anti-repeat logic, volume controls, and optional voice mute.

## Voice assets and authenticity

An original LAPD1 dialogue script is maintained in [VOICE_LINES.md](VOICE_LINES.md). It provides the initial line IDs and contextual phrases for future recording and playback integration.

Use game-owned audio already present in the installed game where it can be safely referenced through verified runtime interfaces. New LAPD1-specific lines must be original recordings or user-provided assets. Do not redistribute extracted Rockstar audio, game banks, APK contents, or copyrighted game libraries. Voice event IDs and playback functions must be verified for this exact game build before use.

## Current implementation status

The first commit is an isolated UI and AML loading prototype only:
- Validates the exact package, version, and presence of `libGame.so`.
- Injects an independent Police AI control panel.
- Provides independently draggable buttons with saved screen positions.
- Registers action callbacks but deliberately does not issue gameplay tasks.
- Does not yet verify the live player ped model, control officer AI, request backup, or play voice audio.

The UI labels are a roadmap, not claims that these gameplay features are implemented. The prototype reports that gameplay is not active when a control is pressed.

## Safety and compatibility

- No guessed game offsets or unverified function signatures.
- No player-control hooks in the UI milestone.
- No mission automation.
- Missing or unverified game interfaces must leave gameplay disabled.
- CI compilation does not prove live in-game behavior. Device testing on the exact 2.11.311 build is required.
