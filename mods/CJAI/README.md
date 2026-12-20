# CJ AI

CJ AI is an AndroidModLoader plugin for Grand Theft Auto: San Andreas Classic Android.

## Supported target

- Game package: `com.rockstargames.gtasa`
- Exact game version: `2.11.311`
- Game library: `libGame.so`
- AML API: pinned 1.5.0 headers
- Build ABIs: `armeabi-v7a` and `arm64-v8a`

This project targets 2.11.311 only. It does not use GTA SA 2.10 offsets, `libGTASA.so`, or compatibility fallbacks.

## Controls

- **CJ AI** enables autonomous movement.
- **STOP AI** is the only control that disables autonomous movement.
- Touching or clicking elsewhere in the game does not stop CJ AI. Gamepad input also does not automatically stop it.

## Implemented gameplay

The 2.11.311 gameplay backend resolves the game's exported player and pad functions from `libGame.so`. It hooks `CPad::GetPedWalkLeftRight` and `CPad::GetPedWalkUpDown` and supplies autonomous walking values only when the game requests input for the local player's pad. Calls for other pads and normal player input are passed through to the original game functions.

The current movement behavior is a basic wandering prototype with changing steering and short idle periods. It avoids writing guessed offsets into the pad structure, but it is not yet a complete NPC brain.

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
