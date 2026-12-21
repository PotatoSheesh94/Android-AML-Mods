# CJ AI

CJ AI is an AndroidModLoader plugin for Grand Theft Auto: San Andreas Classic Android.

## Supported target

- Game package: `com.rockstargames.gtasa`
- Exact game version: `2.11.311`
- Game library: `libGame.so`
- AML API: pinned 1.5.0 headers
- Runtime target ABI: `arm64-v8a`
- CI also compiles `armeabi-v7a` as a cross-ABI check, but that artifact is not loadable into the 2.11.311 arm64-only game package

This project targets 2.11.311 only and resolves runtime symbols from `libGame.so`. Some stable ARM64 structure layouts are referenced from the AML PSDK definitions, which currently document Android 2.10 ARM64. Those structure offsets still require live validation against 2.11.311 before they can be considered runtime-confirmed.

## Controls

- **CJ AI** enables FAM2 native gang-member behavior.
- **STOP AI** disables CJ AI and restores normal manual control.
- **EDIT BUTTONS** enables an on-screen layout editor. Drag each CJ AI overlay button independently, then tap DONE EDITING. Button positions are saved on the device and clamped to the visible screen after display-size or orientation changes.
- **MANUAL CONTROL** is ON by default. CJ AI can run its gang behavior system while you still move and control FAM2 yourself. Turn it OFF to let native gang wandering take over. WALK, RUN, and WANDER also switch to autonomous movement automatically. The social, prop, and group buttons remain available in either mode while CJ AI is enabled.
- **WALK**, **RUN**, and **WANDER** select GTA's native gang-wander movement state without simulating joystick input or changing camera control.
- **GREET** starts a paired native Grove Street greeting with a nearby available member.
- **TALK** starts GTA's paired partner-chat interaction and original FAM2 voice lines.
- **GANG SIGNS** starts the original Families hand-signal task.
- **SMOKE** and **DRINK** immediately create the selected original gang prop and request its native smoking or drinking animation. The matching CIGAR or BEER option must be ON.
- **HANG OUT** approaches a nearby Grove Street cluster from the side instead of following one member's footsteps.
- **JOIN GROVE GROUP** joins a nearby NPC-led Grove Street group as a non-leader member. The mod does not attach `CTaskComplexBeInGroup`, so CJ keeps independent gang wandering instead of trailing one leader.
- **LEAVE GROUP** removes CJ from the tracked Grove Street group and resumes independent gang wandering.
- **RIDE WITH GROVE** lets FAM2 CJ enter an available passenger seat in a nearby Grove Street member's vehicle. Passenger occupancy is read from the Android 2.11.311 ARM64 `CVehicle` passenger array. The selected free passenger-array slot is passed as the native timed passenger task's target seat index. This constructor argument is a seat index, not a door ID. Seat index 0 is GTA's 'any passenger seat' selector. Passing a door ID here can make GTA interpret the value incorrectly and report a car-stealing crime. The backend also checks that CJ is still present in the vehicle's driver or passenger slots before treating a non-null vehicle pointer as proof that CJ remains inside. If GTA has already removed CJ from every seat but leaves the ped's vehicle pointer set during the exit transition, CJ AI now yields to the native exit task, waits for the safe recovery window, clears only that stale vehicle reference, and resumes on-foot wandering. Mission and unrelated GTA tasks remain untouched. CJ resumes on-foot AI after GTA finishes vehicle or other temporary tasks.
- **CIGAR** and **BEER** independently enable or disable CJ's matching native hand prop. OFF also blocks NPC-to-CJ handoffs for that prop and removes an already-held matching prop. Ambient Grove Street NPC props remain unaffected. GTA's original holding, smoking, and drinking animations are used.
- Touching or clicking elsewhere in the game does not stop CJ AI. Gamepad input also does not automatically stop it.
- After leaving a vehicle, CJ AI waits for GTA's normal exit task to finish. If one of the known ordinary vehicle-exit tasks, including GTA's passenger-specific leave-car wait task (type 730), remains stuck for 180 frames while CJ is already on foot, the backend aborts only that recognized exit task and restarts pedestrian AI. Unknown mission, combat, and scripted tasks are left untouched. Every explicit CJ AI enable also advances an activation generation. The game-thread backend uses it to discard stale internal task and suppression tracking even if OFF and ON are tapped between game frames. Re-enabling never clears an unrelated GTA mission, combat, or scripted task.

## Implemented gameplay

The 2.11.311 gameplay backend resolves the game's exported pedestrian, task, and player functions from `libGame.so`. It hooks `CPedIntelligence::Process` on the game thread and filters the callback to the local CJ ped. It does not hook player controller axes or read the camera.

FAM2 model 106 uses GTA's native `CTaskComplexWanderGang` task. WALK and RUN re-create that task with the selected native movement state, while WANDER restores the default walk-style ambient movement. These tasks are assigned from `CPedIntelligence::Process` on the game thread and only for the player's own intelligence object. The player remains in control of camera, aiming, combat, and normal movement input. CJ AI never replaces the camera or rewrites player movement input. STOP AI removes only CJ AI's task when it is still active, restores manual control, and releases any tracked Grove Street group membership. Higher-priority mission, vehicle, and native GTA tasks retain control.
### SA:COOP launcher compatibility

CJ AI hooks `CPedIntelligence::Process` rather than `CPlayerPed::ProcessControl` or the controller pad accessors. This avoids competing with SA:COOP Android's player-copy controller hook. The callback only acts when the processed intelligence object belongs to the local CJ ped. It leaves SA:COOP's copy-player inputs, local camera state, and pad functions untouched. The hook still needs a live launcher test to confirm coexistence with the exact installed SA:COOP build.

### Native pedestrian awareness

CJ AI now reads the nearby pedestrian and vehicle lists maintained by GTA's own `CPedIntelligence` scanners instead of treating a full pedestrian-pool radius scan as perception. The scanner's 16-entry entity lists, counts, and closest-entity field follow the AML PSDK ARM64 `CEntityScanner` layout. Before GTA processes CJ's intelligence, CJ AI copies the live hearing and seeing ranges from an active Grove Street member into CJ's `CPedIntelligence`, allowing GTA's own scanner to use the same gang-member perception range. Valid decision-maker scan settings are copied too, and CJ's original values are restored when AI is stopped, the player changes skin, or the player ped changes. Awareness reports nearby Grove Street allies, hostile Los Santos gangs, police, other pedestrians, armed pedestrians, and nearby vehicles. Fear reactions, gang combat decisions, passenger-driver selection, group discovery, greetings, and hangout selection are constrained to pedestrians present in CJ's native nearby-ped scanner, so they do not react to every entity elsewhere in the world. GTA continues to own scanner population, event generation, visibility decisions, and normal pedestrian perception. The scanner structure offsets are based on AML PSDK Android ARM64 definitions and still require live 2.11.311 gameplay validation.

## FAM2 social and ally behavior

FAM2 uses GTA's paired partner-chat events so CJ and a nearby Grove Street member both perform the native conversation tasks. The FAM2 general chat speech context is requested for CJ first and the Grove Street member as a delayed reply. While the player wears model 106, CJ AI updates each active Grove Street pedestrian's individual acquaintance mask so that the native NPC decision system respects the player. It does not change CJ's PEDTYPE_PLAYER classification or the global relationship table, and it preserves each NPC's original relationship masks so they can be restored when the player changes skin. Rival-gang relationships are not modified. CJ can explicitly join a nearby NPC-led Grove Street group as a non-leader member. The mod keeps his native independent gang-wander task and does not attach `CTaskComplexBeInGroup`, avoiding the rigid leader-following chain. Group membership enables the existing group-aware ambient prop, gesture, and conversation behavior. JOIN and LEAVE are separate overlay actions. Cigarette and beer props remain independently controlled for CJ, while ambient Grove Street NPC prop behavior remains native to the existing gang system. Combat assistance can engage a Ballas when a nearby Grove Street member's native gun-use task explicitly targets that Ballas. Melee-only ally engagement detection is not yet implemented.

## Vehicle threat prediction core

A standalone, unit-tested prediction component now evaluates relative vehicle position and velocity, predicts the closest point of approach, checks a configurable time horizon and safety radius, and selects a lateral escape side. It rejects invalid observations and vehicles that are stationary, receding, too distant, or predicted to miss CJ. This is currently a tested decision component only. The experimental ARM64 vehicle collision-scanner hook and native jump-task injection are deliberately disabled while the reported runtime crash is isolated. Native GTA pedestrian wandering remains enabled. Random sprint injection and camera-relative movement overrides have been removed. Vehicle evasion will only be re-enabled after its hook ABI, entity access, and task lifecycle are verified in live 2.11.311 gameplay.

## Crash diagnostics

CJ AI registers AML's `OnGameCrash` callback and writes a native crash report to `cjai_crash.log` in the game's Android app data files directory, resolved through AML's `GetAndroidDataPath()` API, with app-private and config-path fallbacks. The report records the crashing library, signal number and code, reported library base, whether CJ AI was enabled, the last CJ AI lifecycle stage, and ARM64 fault address, PC, SP, LR, PSTATE, frame pointer, and argument registers. The crash callback uses a pre-opened file descriptor and low-level writes rather than the normal AML logger, avoiding formatted logging and allocation inside the fatal-crash callback. The file is append-only so multiple reports are retained. If AML does not deliver its crash callback, such as after a force-stop or power loss, no report can be guaranteed.

After a crash, retrieve `cjai_crash.log` from the game's `Android/data/<game-package>/files` directory and share it for diagnosis. Do not share unrelated private files.

## FAM2 Grove Street behaviour

FAM2 is the Grove Street Families model (ID 106). CJ uses GTA's native `CTaskComplexWanderGang` task for independent ambient movement instead of following one selected pedestrian.

The AML mod uses original GTA SA gang interactions and animations:

- Native paired greetings using `CTaskComplexPartnerGreet`.
- Native paired conversations using the original `CEventChatPartner` event. GTA's event handler creates the paired `CTaskComplexPartnerChat` tasks and handles facing, turn-taking, pauses, and speech animation sequences.
- Original `ANIM_GANG_TALK_A` through `ANIM_GANG_TALK_H` gestures.
- Original `CTaskComplexPlayHandSignalAnim` for random native hand signals.
- Original smoking and drinking animations with GTA's `CJ_CIGGY` and `CJ_BEAR_BOTTLE` held props. Props are assigned only while CJ is unarmed and are released when he becomes armed or CJ AI stops.

The gang animation group is `ANIM_GANG_PED`. CJ AI requests and references GTA's original `gangs` animation block while ambient gang behavior is active. No custom animation assets are added. These behaviors use GTA's own task manager and secondary partial-animation slot so ambient gestures do not replace CJ's native gang-wander task.

CJ is not assigned `CTaskComplexGangLeader`, is not made a group leader, and does not recruit, command, or manage nearby gang members. STOP AI restores manual control and releases any cigarette or bottle prop created by CJ AI.

## Not implemented yet

- Dynamic obstacle avoidance and automatic rerouting around moving pedestrians or vehicles
- Threat detection and autonomous weapon selection
- NPC-style combat reactions
- Defensive blocking and dodging
- Autonomous vehicle driving
- Mission-state detection and automatic mission safety gating
- Keyboard manual-input override

Mission automation is out of scope. Until mission-state detection is implemented, use STOP AI before starting or during missions. Touchscreen and gamepad input do not automatically disable CJ AI. Press STOP AI whenever you want to return full control to the player.

## Compatibility and safety

- The package and version are checked before installing the gameplay hooks.
- Only exported symbols from the exact 2.11.311 `libGame.so` are resolved.
- Missing required symbols or a failed hook leaves autonomous movement disabled.
- No 2.10 address tables or guessed code offsets are used.
- The native wander task is assigned only to CJ's primary task slot.
- The player joins a nearby NPC-led Grove Street group only when JOIN GROVE GROUP is pressed. The rigid BeInGroup follower task is not attached, preserving independent gang wandering.
- Passenger seat discovery uses the target 2.11.311 ARM64 `CVehicle` layout and is bounded to the eight inline passenger slots.
- CJ AI uses GTA's native ordinary gang-pedestrian wander task for the FAM2 profile. It never assigns gang leadership or recruits or commands nearby members. Group membership is opt-in and CJ is always added as a non-leader.
- Missing native wander task, allocator, task-manager, or cutscene symbols keep the AI disabled.
- CI compilation verifies build compatibility, not live gameplay behavior.

## Regression tests

The repository validation job compiles and runs `tests/ai_controller_test.cpp` with warnings treated as errors. It checks that the controller cannot start before backend readiness, backend readiness alone does not start it, explicit enable works, STOP AI disables it, and loss of backend readiness fails closed. The navigation-math tests remain as isolated helper tests only. They are no longer part of the runtime movement controller. Host-side tests do not validate native task construction or live gameplay.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The artifact names are `cjai-arm64-v8a` and `cjai-armeabi-v7a`.


## Wanted-level diagnostics

CJ AI optionally hooks GTA's native `CCrime::ReportCrime` and `CWanted::SetWantedLevelNoDrop` functions when their symbols are available. These diagnostic hooks do not change or suppress crimes or wanted levels. The log records crime types and every requested wanted-level increase alongside CJ's current vehicle and driver or passenger state. This is intended to identify the exact cause of a wanted star before changing wanted-level behavior.

## Runtime logs

CJ AI automatically creates or reuses `Download/cjai.log` in shared internal storage on Android 10 and newer, using Android MediaStore so Android 15 scoped-storage restrictions are respected without requesting broad storage permissions. Open `/storage/emulated/0/Download/cjai.log` with any text editor or file manager. The file is append-only and contains readable UTF-8 diagnostic lines with timestamps, mod startup, target validation, individual required and optional symbol checks, backend and hook initialization, overlay attachment, button actions, native task activation, task allocation or installation failures, task yielding, and shutdown. The initial startup messages are also written to logcat before the public Downloads file is opened. If MediaStore access is unavailable or the device is older than Android 10, CJ AI keeps writing to the AML app-private log and Android logcat. This is separate from `cjai_crash.log`, which is reserved for fatal crash reports.
