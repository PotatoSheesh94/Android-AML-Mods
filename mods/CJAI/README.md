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

The ARM64 runtime now uses GTA's native pedestrian path graph instead of timer-based steering. It reads the loaded pedestrian nodes from `ThePaths`, chooses reachable nearby pedestrian-node destinations, asks `CPathFind::DoPathSearch` for a route using pedestrian path type 1, and follows the returned waypoints using camera-relative walk axes. It only uses path-node areas already loaded by the game. It does not take over the shared path-node streaming request, which could conflict with missions or SA:COOP's GPS. When no valid pedestrian route is available, movement input is zero rather than falling back to random steering. Route planning is throttled and refreshed as CJ moves. The movement controller now varies the analog input magnitude to produce slower walking and a quicker light jog, then occasionally presses GTA's native sprint input for short running bursts. Sprint bursts have recovery gaps and end before the final approach to a waypoint. The game still controls the actual locomotion animations and stamina response. It pauses briefly between destinations to make the wandering less mechanical. The AI pauses its movement override while CJ is dead, in a vehicle, or in a cutscene.

The path-node layout and function signatures are based on SA:COOP's own 2.11.311 GPS implementation. Its GPS uses the same `ThePaths` object, node arrays, and native path-search functions, but requests vehicle road nodes. CJ AI uses the pedestrian node range and pedestrian path type instead.

The movement and sprint accessor names and calling signatures are cross-checked against the public [SA:COOP Android source](https://github.com/Karimov-Akbar/sa-coop-android), which documents its target as GTA SA 2.11.311 for arm64. In particular, its player-copy implementation hooks `_ZN4CPad9GetSprintEi` with a `(pad, int)` signature. The reference is used for symbol and interface verification, not as a substitute game binary.

### SA:COOP launcher compatibility

SA:COOP's copy-player hooks intercept the same walk-axis functions through its own ELF relocation interposer. AML's `Hook` API installs an inline hook at the function entry. CJ AI only substitutes the local `GetPad(0)` axes. SA:COOP's remote-copy hook returns synchronized input directly for its active copy, so those remote-copy axes do not need to pass through CJ AI's local-player override. This design is based on both projects' source code. It still needs a live online-session test to confirm the hook order and behavior in the launcher.

## Vehicle threat prediction core

A standalone, unit-tested prediction component now evaluates relative vehicle position and velocity, predicts the closest point of approach, checks a configurable time horizon and safety radius, and selects a lateral escape side. It rejects invalid observations and vehicles that are stationary, receding, too distant, or predicted to miss CJ. This is currently a tested decision component only. Vehicle-threat prediction is currently a standalone, unit-tested decision component. The experimental ARM64 vehicle collision-scanner hook and native jump-task injection are deliberately disabled while the reported runtime crash is isolated. Pedestrian path navigation, variable walking/jogging, and sprint control remain enabled. Vehicle evasion will only be re-enabled after its hook ABI, entity access, and task lifecycle are verified in live 2.11.311 gameplay.

## Crash diagnostics

CJ AI registers AML's `OnGameCrash` callback and writes a native crash report to `cjai_crash.log` in the game's Android app data files directory, resolved through AML's `GetAndroidDataPath()` API, with app-private and config-path fallbacks. The report records the crashing library, signal number and code, reported library base, whether CJ AI was enabled, the last CJ AI lifecycle stage, and ARM64 fault address, PC, SP, LR, PSTATE, frame pointer, and argument registers. The crash callback uses a pre-opened file descriptor and low-level writes rather than the normal AML logger, avoiding formatted logging and allocation inside the fatal-crash callback. The file is append-only so multiple reports are retained. If AML does not deliver its crash callback, such as after a force-stop or power loss, no report can be guaranteed.

After a crash, retrieve `cjai_crash.log` from the game's `Android/data/<game-package>/files` directory and share it for diagnosis. Do not share unrelated private files.

## Not implemented yet

- Dynamic obstacle avoidance and automatic rerouting around moving pedestrians or vehicles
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
- Pedestrian path searches use loaded path nodes and do not overwrite the game's shared path-node streaming request.
- Missing pedestrian pathfinding or cutscene symbols keep the AI disabled.
- CI compilation verifies build compatibility, not live gameplay behavior.

## Regression tests

The repository validation job compiles and runs `tests/ai_controller_test.cpp` with warnings treated as errors. It checks that the controller cannot start before backend readiness, backend readiness alone does not start it, explicit enable works, STOP AI disables it, and loss of backend readiness fails closed. The navigation-math tests verify camera-relative steering and fail-closed handling of invalid vectors. These host-side tests do not validate game-memory layout or live gameplay.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The artifact names are `cjai-arm64-v8a` and `cjai-armeabi-v7a`.
