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

The 2.11.311 gameplay backend resolves the game's exported pedestrian, task, and player functions from `libGame.so`. It hooks `CPedIntelligence::Process` on the game thread and filters the callback to the local CJ ped. It does not hook player controller axes or read the camera.

The ARM64 runtime now gives CJ GTA's native `CTaskComplexWanderStandard` task instead of simulating a joystick. CJ AI allocates the native task, constructs the `CTaskComplexWander` base, installs the standard wander vtable, and assigns it to the player's primary task slot. The task is installed from the game thread through `CPedIntelligence::Process`, filtered to CJ's own intelligence object. STOP AI removes only CJ AI's task when it is still the active primary task, then clears only primary task slot 3. GTA's default player-on-foot task and secondary tasks remain intact, restoring normal manual control. If a mission or native game event has already replaced CJ AI's task, the mod yields and does not flush that new task. It uses GTA's sensible pedestrian wandering behavior and the normal walking move state. GTA controls heading, turning, path following, and locomotion animations. CJ AI does not read the camera basis, change camera state, or override `CPad` movement and sprint inputs. The old random walk, jog, and sprint timer is removed, so CJ no longer runs without a game event or reason. Higher-priority native GTA tasks can replace the wander task. CJ AI yields to those tasks rather than repeatedly forcing wandering over missions, cutscenes, or other game behavior. Cutscenes, vehicle entry, death, and higher-priority game tasks are left to GTA's own task system.
### SA:COOP launcher compatibility

CJ AI hooks `CPedIntelligence::Process` rather than `CPlayerPed::ProcessControl` or the controller pad accessors. This avoids competing with SA:COOP Android's player-copy controller hook. The callback only acts when the processed intelligence object belongs to the local CJ ped. It leaves SA:COOP's copy-player inputs, local camera state, and pad functions untouched. The hook still needs a live launcher test to confirm coexistence with the exact installed SA:COOP build.
## Vehicle threat prediction core

A standalone, unit-tested prediction component now evaluates relative vehicle position and velocity, predicts the closest point of approach, checks a configurable time horizon and safety radius, and selects a lateral escape side. It rejects invalid observations and vehicles that are stationary, receding, too distant, or predicted to miss CJ. This is currently a tested decision component only. The experimental ARM64 vehicle collision-scanner hook and native jump-task injection are deliberately disabled while the reported runtime crash is isolated. Native GTA pedestrian wandering remains enabled. Random sprint injection and camera-relative movement overrides have been removed. Vehicle evasion will only be re-enabled after its hook ABI, entity access, and task lifecycle are verified in live 2.11.311 gameplay.

## Crash diagnostics

CJ AI registers AML's `OnGameCrash` callback and writes a native crash report to `cjai_crash.log` in the game's Android app data files directory, resolved through AML's `GetAndroidDataPath()` API, with app-private and config-path fallbacks. The report records the crashing library, signal number and code, reported library base, whether CJ AI was enabled, the last CJ AI lifecycle stage, and ARM64 fault address, PC, SP, LR, PSTATE, frame pointer, and argument registers. The crash callback uses a pre-opened file descriptor and low-level writes rather than the normal AML logger, avoiding formatted logging and allocation inside the fatal-crash callback. The file is append-only so multiple reports are retained. If AML does not deliver its crash callback, such as after a force-stop or power loss, no report can be guaranteed.

After a crash, retrieve `cjai_crash.log` from the game's `Android/data/<game-package>/files` directory and share it for diagnosis. Do not share unrelated private files.

## FAM2 Grove Street behaviour

FAM2 is the Grove Street Families model (ID 106) and uses gang type GANG1. When CJ AI is enabled with this skin, it attaches GTA's native `CTaskComplexGangLeader` to the actual player group. This task owns the game's gang animation block and ambient behaviour, including hand signals, gang talk gestures, looking toward group members, and group interactions.

The native gang scan normally compares ambient peds against the player's ped type, which is different from a gang member. CJ AI temporarily presents the player as GANG1 only while the native gang scan runs, then immediately restores the real player type. This lets GTA's own scan recognize nearby ambient Grove Street members, recruit eligible random members into the player's existing group, and start native greeting or partner-chat tasks. CJ's player type is not permanently changed. The task does not spawn replacement gang members. Ambient population, streaming distance, and the game's own eligibility checks still apply.

If the 2.11.311 gang-task symbols or scan hook are unavailable, CJ AI safely falls back to the previously tested standard wander task. Other player skins continue using standard wandering.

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
- The native wander task is assigned only to CJ's primary task slot.
- CJ AI uses GTA's native gang wander task for the FAM2 profile, allowing the game's gang-specific ambient scan and interaction logic to run. The mod does not write camera or controller state.
- Missing native wander task, allocator, task-manager, or cutscene symbols keep the AI disabled.
- CI compilation verifies build compatibility, not live gameplay behavior.

## Regression tests

The repository validation job compiles and runs `tests/ai_controller_test.cpp` with warnings treated as errors. It checks that the controller cannot start before backend readiness, backend readiness alone does not start it, explicit enable works, STOP AI disables it, and loss of backend readiness fails closed. The navigation-math tests remain as isolated helper tests only. They are no longer part of the runtime movement controller. Host-side tests do not validate native task construction or live gameplay.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The artifact names are `cjai-arm64-v8a` and `cjai-armeabi-v7a`.


## Runtime logs

CJ AI automatically creates or reuses `Download/cjai.log` in shared internal storage on Android 10 and newer, using Android MediaStore so Android 15 scoped-storage restrictions are respected without requesting broad storage permissions. Open `/storage/emulated/0/Download/cjai.log` with any text editor or file manager. The file is append-only and contains readable UTF-8 diagnostic lines with timestamps, mod startup, target validation, individual required and optional symbol checks, backend and hook initialization, overlay attachment, button actions, native task activation, task allocation or installation failures, task yielding, and shutdown. The initial startup messages are also written to logcat before the public Downloads file is opened. If MediaStore access is unavailable or the device is older than Android 10, CJ AI keeps writing to the AML app-private log and Android logcat. This is separate from `cjai_crash.log`, which is reserved for fatal crash reports.
