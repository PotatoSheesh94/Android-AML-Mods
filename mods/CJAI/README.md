# CJ AI

CJ AI is an AndroidModLoader plugin for Grand Theft Auto: San Andreas Classic Android.

## Supported target

- Game package: `com.rockstargames.gtasa`
- Exact game version: `2.11.311`
- Game library: `libGame.so`
- AML API: pinned 1.5.0 headers
- Runtime target ABI: `arm64-v8a`
- CI also compiles `armeabi-v7a` as a cross-ABI check

This project targets 2.11.311 only. It does not use GTA SA 2.10 offsets, `libGTASA.so`, or compatibility fallbacks.

## Controls

- **CJ AI** enables autonomous movement.
- **STOP AI** is the explicit control that disables autonomous movement.
- Touching or clicking elsewhere in the game does not stop CJ AI. Gamepad input also does not automatically stop it.

## Implemented gameplay

The 2.11.311 gameplay backend resolves the game's exported player and pad functions from `libGame.so`. It hooks `CPad::GetPedWalkLeftRight` and `CPad::GetPedWalkUpDown` and supplies autonomous walking values only when the game requests input for the local player's pad. Calls for other pads and normal player input are passed through to the original game functions.

The live game backend still runs the previously validated basic wandering prototype. A new standalone navigation and behavior core has now been added and is compiled into the plugin. It includes A* route planning over a supplied pedestrian-node graph, nearest-node lookup, waypoint arrival checks, obstacle-avoidance states, and stuck-recovery decisions. Host-side tests cover route selection, unreachable destinations, invalid positions, obstacle response, arrival, and recovery.

**Important integration boundary:** the standalone planner is not yet connected to GTA's live pedestrian path-node database or obstacle sensors. The exact 2.11.311 native interfaces and their calling conventions still need verification before the planner can safely drive CJ in-game. Until that adapter exists, the live AI remains basic wandering. No unverified pathfinding symbols, game-memory offsets, or native task injection have been added to the active runtime path.

The accessor names and calling signatures are cross-checked against the public [SA:COOP Android source](https://github.com/Karimov-Akbar/sa-coop-android), which documents its target as GTA SA 2.11.311 for arm64. The reference is used for symbol and interface verification, not as a substitute game binary.

## Experimental vehicle avoidance

A standalone, unit-tested prediction component evaluates relative vehicle position and velocity, predicts the closest point of approach, checks a configurable time horizon and safety radius, and selects a lateral escape side. It rejects invalid observations and vehicles that are stationary, receding, too distant, or predicted to miss CJ.

**This feature is disabled in standard builds.** Its experimental ARM64 path hooks the game's vehicle collision scanner, reads game entity and task fields, applies lateral evasion input, and may inject a native `CTaskComplexJump`. Those operations depend on game structures and task behavior that have not been verified in a live 2.11.311 process. The code is retained for isolated development, but the standard build does not install the scanner hook. The path can only be enabled explicitly at compile time with `CJAI_ENABLE_EXPERIMENTAL_VEHICLE_AVOIDANCE`. Do not enable it in a normal gameplay build until it has separate runtime validation.

The user has reported that CJ AI no longer crashes after testing the build with experimental vehicle avoidance disabled. This is encouraging runtime feedback, but longer sessions and edge-case testing are still needed.

## Not implemented yet

- Live GTA path-node and obstacle-sensor adapter for the new tested navigation core
- Threat detection and autonomous weapon selection
- NPC-style combat reactions
- Defensive blocking and dodging
- Vehicle selection, entry, and autonomous driving
- Mission-state detection and automatic mission safety gating
- Keyboard manual-input override

Mission automation is out of scope. Until mission-state detection is implemented, use STOP AI before starting or during missions. Touchscreen and gamepad input do not automatically disable CJ AI. Press STOP AI whenever you want to return full control to the player.

## Compatibility and safety

- The package and version are checked before installing the gameplay hooks.
- Only exported symbols from the exact 2.11.311 `libGame.so` are resolved.
- Missing required symbols or a failed hook leaves autonomous movement disabled.
- No 2.10 address tables or guessed code offsets are used for the active movement path.
- The controller overrides only the local player's two walk-axis accessor results while enabled.
- Experimental vehicle-avoidance code is compile-time opt-in and disabled by default.
- CI compilation verifies build compatibility, not live gameplay behavior.

## Regression tests

The repository validation job compiles and runs controller, vehicle-threat, navigation, and behavior tests with warnings treated as errors. The navigation tests exercise A* route selection and nearest-node lookup. Behavior tests cover walking, obstacle avoidance, stuck recovery, and waypoint arrival. Host-side tests do not validate GTA path-node extraction, game-memory layout, hook ABI, or live gameplay.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The artifact names are `cjai-arm64-v8a` and `cjai-armeabi-v7a`.
