# CJ AI

CJ AI is an AndroidModLoader plugin for Grand Theft Auto: San Andreas Classic Android.

## Supported target

- Game package: `com.rockstargames.gtasa`
- Exact game version: `2.11.311`
- Game library: `libGame.so`
- AML API: pinned 1.5.0 headers
- Runtime target ABI: `arm64-v8a`
- CI also compiles `armeabi-v7a` as a cross-ABI check, but that artifact is not loadable into the 2.11.311 arm64-only game package

This project targets 2.11.311 only. It does not use GTA SA 2.10 offsets, `libGTASA.so`, or compatibility fallbacks.

## Controls

- **CJ AI** enables autonomous movement.
- **STOP AI** is the only control that disables autonomous movement.
- Touching or clicking elsewhere in the game does not stop CJ AI. Gamepad input also does not automatically stop it.

## Implemented gameplay

The 2.11.311 gameplay backend resolves the game's exported player and pad functions from `libGame.so`. It hooks `CPad::GetPedWalkLeftRight` and `CPad::GetPedWalkUpDown` and supplies autonomous walking values only when the game requests input for the local player's pad. Calls for other pads and normal player input are passed through to the original game functions.

The current movement behavior is a basic wandering prototype with changing steering and short idle periods. It avoids writing guessed offsets into the pad structure, but it is not yet a complete NPC brain.

The accessor names and calling signatures are cross-checked against the public [SA:COOP Android source](https://github.com/Karimov-Akbar/sa-coop-android), which documents its target as GTA SA 2.11.311 for arm64. The reference is used for symbol and interface verification, not as a substitute game binary.

## Vehicle threat prediction core

A standalone, unit-tested prediction component now evaluates relative vehicle position and velocity, predicts the closest point of approach, checks a configurable time horizon and safety radius, and selects a lateral escape side. It rejects invalid observations and vehicles that are stationary, receding, too distant, or predicted to miss CJ. This is currently a tested decision component only. The ARM64 backend optionally hooks the game's own vehicle potential-collision scanner. When that hook and the required player/pad functions resolve, it evaluates the nearby vehicle list, applies a brief lateral walking input, and attempts a native `CTaskComplexJump` through the player's physical-response task slot. The task symbols are optional. If they are missing, lateral evasion remains available. If the collision scanner is not exported or cannot be hooked, the mod safely falls back to basic wandering. This path has passed compilation and static regression checks, but still requires live 2.11.311 gameplay testing to confirm the scanner is invoked for CJ and that the evasive task behaves correctly.

## Not implemented yet

- Obstacle and pathfinding awareness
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
- No 2.10 address tables or guessed code offsets are used.
- The controller overrides only the local player's two walk-axis accessor results while enabled.
- CI compilation verifies build compatibility, not live gameplay behavior.

## Regression tests

The repository validation job compiles and runs `tests/ai_controller_test.cpp` with warnings treated as errors. It checks that the controller cannot start before backend readiness, backend readiness alone does not start it, explicit enable works, STOP AI disables it, and loss of backend readiness fails closed. These host-side tests validate controller state transitions only, not game-memory layout or live gameplay.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The artifact names are `cjai-arm64-v8a` and `cjai-armeabi-v7a`.
