## Police AI 0.9.49: SA:COOP synchronization and native wanted levels

- Emergency backup and escort/convoy drivers both use GTA native driving style 2.
- Removed the LAPD1 zero-wanted override. Police AI no longer clears wanted stars or changes the game's maximum wanted level. SA:COOP can now transmit the normal wanted level while the player is on foot or driving.
- Compared SA:COOP's player state code. Its in-car `WireCommon` and on-foot `WireOnFoot` states both include the current wanted level.
- Compared SA:COOP's `Peds::ScanOwned` and `Vehicles::ScanTraffic` paths. Nearby Police AI mission peds and supported police vehicles are eligible for the existing SA:COOP replication system. Police AI adds no custom protocol fields.
- All manually created Police AI backup officers, including the patrol-cruiser driver and Maverick pilot, use managed mission ped type 27. This avoids treating the mod's own driver as an ordinary native COP ped and reserves the correct mission-ped mirror path.
- Police AI's custom script commands run outside SA:COOP's active mission-script context. Its tick hook chains with SA:COOP's ELF PLT/GOT tick interposition, so Police AI entities are not accidentally classified as story-script-owned entities.
- LAPD1 recognition and voice scans exclude SA:COOP player copies and mirrored Police AI backup models (LAPD1, SWAT, and military). SWAT rappeller discovery is bounded to the local Maverick and player deployment area so another nearby player's SWAT crew is not claimed.
- Centralized native vehicle position and heading reads. GTA getter opcodes that only write output values are no longer treated as conditional success checks. The same correction applies to ground-height, road-node, vehicle-model, and SWAT landing-height reads.
- Maverick air support uses native `POLICE_HELI_CHASE_ENTITY` with the player's current vehicle handle when driving, and the player ped when on foot. The follow state no longer depends on the script condition flag returned by a task command. Its pursuit order refreshes when the target changes and periodically while active.
- Removed the helicopter's unrelated recorded-path speed command. The helicopter uses GTA's native flight task and cruise-speed setting.
- CI must pass source validation and both Police AI ABI builds. Multiplayer entity visibility, seat transitions, damage, and disconnect behavior still require a two-player SA:COOP in-game test on GTA SA Android 2.11.311.

## Previous Police AI 0.9.48 changes


- Emergency backup and escort/convoy drivers both use GTA native driving style 2. Both avoid cars and pedestrians, ignore traffic lights, and retain native reverse recovery when blocked.
- Maverick air support now uses GTA's native `POLICE_HELI_CHASE_ENTITY` task against the local player and their current vehicle. It no longer switches away from the player to chase a separate attacker, so the helicopter keeps tracking the player on foot or while driving.
- Maverick spawn candidates are sampled around the player at several distances. Each candidate uses GTA's ground-height query and spawns above the sampled terrain, with the off-screen check performed at the actual spawn height. This avoids using the player's elevation for a distant hill or valley.
- If no safe off-screen spawn point is available, the request remains pending and retries instead of being cancelled immediately.
- SA:COOP's Android player code confirms the local player remains the native game player ped and carries the current vehicle state, while its vehicle code synchronizes helicopter vehicle state and searchlight data. The Police AI continues to issue tasks only to its own managed Maverick and pilot.
- In-game checks are still required on GTA SA Android 2.11.311 with SA:COOP, especially in hilly areas and at 3-4 wanted stars.

- Ground backup requests can be made from interiors and any exterior map location. Interior requests remain queued and automatically begin when the player returns to the exterior world, where GTA road nodes and safe vehicle spawn coordinates are valid.
- Maverick air-support requests can also be made indoors. The accepted request remains pending instead of being cancelled, then launches automatically when the player exits to the exterior world.
- Requests are not restricted to a city, district, police station, or wanted-level area. Safe off-screen spawn checks remain enabled to avoid creating vehicles inside buildings or around the player.


## Police AI 0.9.46: emergency traffic-light override and native obstacle avoidance

- Convoy dismount now checks GTA's native `IS_CHAR_IN_ANY_CAR` state as well as the ped's vehicle pointer. A stale SA:COOP vehicle pointer can no longer make an officer appear already on foot while still seated.
- When the assigned vehicle link is available, officers receive `TASK_LEAVE_CAR`. If the link is temporarily missing but GTA still reports the officer in a car, the controller issues `TASK_LEAVE_ANY_CAR` and keeps retrying until both checks confirm the officer is out.
- The same native occupancy check is used for pending officers who must leave their original backup transport before receiving a convoy assignment.
- Failed-entry vehicle exclusions now expire after 12 seconds instead of blocking an otherwise empty police vehicle for the whole convoy session.
- The existing police fleet search radius is expanded from 60m to 120m. It still accepts only LSPD Cruiser, SWAT Enforcer, FBI Rancher, and Military Patriot vehicles, and never commandeers occupied civilian cars.
- Rush backup and escort drivers continue to use GTA's original `TASK_CAR_DRIVE_TO_COORD` task. Emergency response vehicles use native driving style 2, which steers around cars and pedestrians, ignores traffic lights, and uses GTA's own reverse-when-stuck recovery. This allows emergency backup to cross red lights while keeping native obstacle avoidance.
- Escort and convoy vehicles use native driving style 5, which steers around cars and pedestrians and stops for red lights. This keeps the normal follow convoy less aggressive than emergency response.
- Rush backup cruise speed is reduced from 60 to 45 so the original road AI has more time to steer and brake around traffic. The slower near-destination approach is retained.

This is a source-level fix. Test by exiting the player's vehicle with officers driving their own escort cars, then confirm they all dismount. Also leave an unoccupied FBI Rancher and LSPD Cruiser nearby with a pending officer and confirm one is assigned after the cooldown. Live game behavior is not established by CI alone.

## Police AI 0.9.44: reliable convoy dismount and vehicle reassignment

- Convoy dismount now checks GTA's native `IS_CHAR_IN_ANY_CAR` state as well as the ped's vehicle pointer. A stale SA:COOP vehicle pointer can no longer make an officer appear already on foot while still seated.
- When the assigned vehicle link is available, officers receive `TASK_LEAVE_CAR`. If the link is temporarily missing but GTA still reports the officer in a car, the controller issues `TASK_LEAVE_ANY_CAR` and keeps retrying until both checks confirm the officer is out.
- The same native occupancy check is used for pending officers who must leave their original backup transport before receiving a convoy assignment.
- Failed-entry vehicle exclusions now expire after 12 seconds instead of blocking an otherwise empty police vehicle for the whole convoy session.
- The existing police fleet search radius is expanded from 60m to 120m. It still accepts only LSPD Cruiser, SWAT Enforcer, FBI Rancher, and Military Patriot vehicles, and never commandeers occupied civilian cars.

This is a source-level fix. Test by exiting the player's vehicle with officers driving their own escort cars, then confirm they all dismount. Also leave an unoccupied FBI Rancher and LSPD Cruiser nearby with a pending officer and confirm one is assigned after the cooldown. Live game behavior is not established by CI alone.

## Police AI 0.9.43: stable police-fleet-only escort selection

- Escort drivers now select only supported police and military fleet vehicles: LSPD Cruiser, SWAT Enforcer, FBI Rancher, or Military Patriot.
- The officer's agency vehicle model is preferred first. Another supported fleet vehicle is considered only when the preferred model is unavailable.
- Ordinary pedestrian traffic cars are no longer eligible. If no supported unoccupied police vehicle is available, the officer remains pending and follows on foot instead of taking a random car.
- A selected vehicle is reserved in the convoy assignment list before the entry task is issued, preventing another officer from selecting the same vehicle.
- Existing assigned drivers retain their vehicle reservation and are not re-selected by the vehicle search.

This is a source-level change. Verify in-game with multiple backup officers and a mixture of parked police vehicles and ordinary traffic cars. Officers should only board eligible police fleet vehicles and should keep their assigned cars.

## Police AI 0.9.42: prevent escort driver enter/exit loops

- Once an escort officer has successfully boarded and become an assigned driver, temporary disagreement between the GTA ped-to-vehicle link and vehicle driver lookup no longer triggers another TASK_ENTER_CAR_AS_DRIVER command.
- The controller now preserves the confirmed vehicle reservation through the 15-second seat-state recovery grace period. It does not interrupt an already-seated driver by repeatedly asking them to enter the same car.
- If the assignment remains genuinely lost after the grace period, the existing recovery path releases the stale assignment and only queues the officer again when the officer is confirmed on foot.
- Removed the old periodic re-entry retry policy because it could restart the enter-car task for an officer who was already seated.

This is a source-level fix. Verify in-game with a full player vehicle and multiple backup cars, checking that assigned officers remain seated and continue following without repeatedly exiting or entering.

## Police AI 0.9.41: stable escort vehicle assignments

- Escort drivers retain their original LSPD cruiser or SWAT Enforcer assignment while GTA and SA:COOP vehicle-seat references briefly disagree.
- If an assigned driver is genuinely on foot and the reserved car is empty, the controller retries that same vehicle for up to 15 seconds before considering another assignment. It no longer immediately sends the officer back to the vehicle-selection queue.
- Passenger assignments receive the same 15-second recovery grace after a confirmed boarding, preventing brief seat-state desynchronization from ejecting passengers into another vehicle assignment.
- The player must remain detected as on foot for three seconds before the escort team is ordered to dismount. This avoids unnecessary exit and re-entry cycles during short SA:COOP vehicle transitions.
- Added regression checks for the assignment recovery and player vehicle-detection grace periods.

These changes are source-level and require in-game testing with a full escort vehicle and multiple backup agencies to confirm that officers keep their assigned seats and do not switch between available police vehicles.

## Police AI 0.9.40: emergency driving and SA:COOP player defense

- Ground backup response vehicles and player-following escort vehicles now use GTA driving style 4, which ignores traffic lights while still reacting to blocking vehicles. The emergency speed remains high, with the existing slower approach near the destination.
- PvP retaliation is gated by the host's SA:COOP Friendly fire setting. A remote player copy is considered an attacker only when the local player is the victim, SA:COOP reports Friendly fire enabled through its native no-player-targets state, and GTA confirms damage attribution against that player.
- Nearby players are not treated as hostile merely for being nearby. The PvP path does not target other players when the host has Friendly fire disabled. Managed officers and native cops are excluded from hostile NPC response.
- SA:COOP CPlayerPed copies are identified through the verified `CPed::m_pPlayerData` field at `+0x540`, avoiding a dependency on SA:COOP's hidden C++ symbols. If the host PvP state symbol is unavailable or SA:COOP falls back to plain civilian copies without this field, PvP retaliation fails closed. Normal local-player and managed-officer protection remains active.
- Protection of other players from NPC attackers is not claimed in this AML-only build. SA:COOP forwards damage to a remote player's copy through its G_DAMAGE message for the owning player's game to apply. SA:COOP already hooks CWeapon::GenerateDamageEvent, and AML's Dobby-based inline hook does not support stacking a second hook on that same address. Correct shared protection needs a dedicated SA:COOP callback or protocol integration. It must not be approximated by targeting nearby pedestrians.
- PvP retaliation still requires live two-player testing with the host's Friendly fire setting both disabled and enabled.

## Police AI 0.9.39: protection-only officers and faster backup

- Removed automatic criminal scanning and the old Investigate, Pursuit, and Arrest side-quest behavior. Backup officers no longer abandon the protection detail to hunt unrelated pedestrians.
- Removed the patrol-cruiser suspect pursuit order. The patrol cruiser is escort-only and follows the player.
- Removed automatic wanted-level SWAT dispatch. Backup units are requested through the player's backup controls.
- Air support no longer scans for hostile gangs or criminal pedestrians. It only engages attackers confirmed by damage attribution against the player or a managed officer.
- Officers respond to confirmed damage against the player, backup officers, and the patrol-cruiser officer. The response no longer depends on whether the team is currently in Follow, Guard, or Hold mode.
- Added per-pedestrian respect toward PLAYER1 for managed officers. This avoids global ped-type changes and prevents a managed SWAT officer from treating an accidental punch as a reason to kill the player.
- LAPD backup count is fixed at two officers and no longer scales up by scanning for nearby criminals.
- SWAT uses Standard weapon skill for a single Micro SMG. Accuracy and shoot rate remain at 100.
- Vehicle, pedestrian, and weapon models are requested in parallel. Ground response spawn points are closer, emergency driving speed is increased, and the vehicle route refreshes more often.
- Passenger entry retries every 2.5 seconds. Vehicle route tasks are refreshed when the target moves or after seven seconds, while duplicate active task suppression remains enabled.
- The backup request debounce is reduced to 2.5 seconds.

These are source-level changes. Actual SWAT retaliation, weapon animation, arrival timing, and SA:COOP mission stability still require in-game verification on GTA SA Android 2.11.311.

### SA:COOP compatibility audit

- Compared the Police AI backend with `Karimov-Akbar/sa-coop-android` `main` at commit `6c8e3bda3dd9e6eb4d7e6356f6f425c09033a168fd2ec47727ad348825e44f57`.
- Confirmed the ARM64 `libGame.so` GNU build ID used by Police AI matches the build ID pinned by SA:COOP for GTA SA Android 2.11.311.
- Cross-checked the `CRunningScript` size and key offsets, the 128-entry scripted-task record size and ped-pointer offset, CPed position/health/type/vehicle offsets, pool handle encoding, and the CPed speech entity layout against SA:COOP source.
- SA:COOP's `Peds::ScanOwned` scans nearby non-player peds, including mission peds, and excludes player peds and remote player copies. Police AI-created officers use mission ped type 27 and are eligible for this scan.
- SA:COOP's `Vehicles::ScanTraffic` scans nearby supported vehicle models, including the Police AI fleet and Police Maverick. SA:COOP updates vehicles before peds so replicated occupants can reference the vehicle network ID.
- SA:COOP includes wanted level in both in-car and on-foot player state. Police AI no longer suppresses wanted stars for LAPD1.
- SA:COOP uses ELF PLT/GOT interposition for its `OS_ApplicationTick` wrapper. Police AI uses AML's function hook. The SA:COOP interposer preserves the original slot target, allowing the two tick paths to chain rather than replacing one another.
- Police AI-created peds and vehicles are left to SA:COOP's normal owned-entity scanning and replication. Police AI does not add or change SA:COOP protocol fields.
- ARMv7 currently compiles in CI but Police AI deliberately refuses to activate there. Runtime support is limited to the verified ARM64 game build.
- Source inspection cannot prove that every task, vehicle seat transition, combat event, or multiplayer mission remains synchronized in a live session. Test with at least two SA:COOP players before treating multiplayer behavior as verified.

## Police AI 0.9.38

- Corrected the AML mod metadata version to 0.9.38 so the installed-mod listing and runtime session header identify the same build.
- Corrected the local player's native speech entity layout to the Android 2.11.311 CPed layout verified in SA:COOP: speech entity at +0x340, size 0x130, initialized flag +0xB8, voice type +0xBA, and voice ID +0xBC. The earlier +0x294 / 0x100 layout was incorrect for this target and could read or overwrite unrelated player memory.
- Corrected the mangled `CAEPedSpeechAudioEntity::Initialise(CEntity*)` symbol to `_ZN23CAEPedSpeechAudioEntity10InitialiseEP7CEntity`, matching SA:COOP's player-model initialization. The previous `EP8CEntity` symbol could never resolve on this build, which explains why the player voice initialization path remained unavailable.
- Added a five-second retry throttle for speech initialization failures and corrected the native generic-shoot context ID to 184. This avoids retrying native initialization every game tick and uses the documented emergency-ped shoot context.
- Split fatal native crash reports into a persistent append-only `Download/policeai_crash.log`. The normal `policeai.log` remains a fresh per-session runtime log and no longer gets its crash report erased on the next launch.
- Added SA:COOP-aware scripted task-record monitoring using the same 128-entry `CPedScriptedTaskRecord::ms_scriptedTasks` table and record layout used by SA:COOP. Identical active tasks are not issued repeatedly, task refresh intervals were lengthened to match their lifetimes, and logs report task-record pressure and duplicate task suppression.
- Kept Police AI's game-thread update after the original `OS_ApplicationTick`, outside active mission script execution. No SA:COOP source files or protocol fields are modified.
- This is source-level compatibility work. ARM64/ARMv7 CI and actual multiplayer mission testing are required before calling the crash issue resolved.

## Police AI 0.9.37

- Corrected the runtime session version and build marker in `policeai.log`. The previous source still wrote 0.9.34 at startup even though later backend messages reported 0.9.36, making the log misleading.
- Changed LAPD1 ambient walking comments to native `CTX_GLOBAL_SOLO` (199), the relaxed emergency-ped solo/patrol context, instead of the search context. Reduced the movement threshold to include slow walking and wandering, shortened the successful-playback cooldown to 30 seconds, and no longer consumes the cooldown when GTA rejects a speech request.
- Added fatal-crash stage diagnostics to `policeai.log`. The stage identifies whether a crash occurred during player/wanted processing, LAPD1 recognition, gang relationship handling, voice playback, queued actions, backup voice, backup AI/convoy processing, or air support.
- Fixed fatal-signal chaining so a previously installed crash handler receives the original machine context instead of a null context. This is important when another multiplayer component has its own signal handler.
- This improves diagnostics and corrects the source-level voice context selection. It does not establish the cause of every SA:COOP crash or prove the relaxed lines are audible in-game. The crash stage and the SA:COOP crash logs are needed to isolate any remaining conflict.

## Police AI 0.9.36

- Added an ENTER PATROL CAR overlay button. When Police AI is enabled, it searches within 55 metres for the nearest occupied LAPD police cruiser (model 596) whose living driver is a native COP ped and which has an available passenger seat.
- Uses GTA's native TASK_ENTER_CAR_AS_PASSENGER command (05CA) to board the player without taking control away from the patrol officer. The officer remains the driver and continues normal driving behavior.
- The action does not require backup officers to be assigned. It rejects attempts while the player is already inside a vehicle, and reports when no eligible occupied patrol cruiser or free passenger seat is nearby.
- Existing overlay button positions are preserved. The new button receives its own saved position slot after the existing controls.
- Source-level implementation only. Actual patrol-car detection, passenger boarding, driver behavior, and SA:COOP synchronization require in-game testing on GTA SA Android 2.11.311.

## Police AI 0.9.35

- Added LAPD1 gang-challenge suppression. While model 280 is active, GTA's native gang ped-type relationships for GANG1 through GANG10 are temporarily changed to respect PLAYER1. This targets the native relationship table used by gang behavior, rather than relying only on per-ped relationship changes.
- The original native relationship category for each gang ped type is snapshotted and restored when the player changes away from LAPD1 or the mod unloads. A CPedType::Save hook temporarily restores the untouched relationship table during serialization, then reapplies the LAPD1 runtime override so saving while in uniform does not permanently change the save data. If the save hook or native relationship functions cannot be resolved, the global override stays disabled.
- Retains LAPD1 virtual pedestrian recognition for nearby ambient pedestrians within 80 metres, using native per-character relationship commands (077A/077B). Neither feature changes the local player's actual ped type or converts CPlayerPed into CCopPed.
- Uniform recognition and gang-challenge suppression run independently of the POLICE AI toggle because they are tied to the LAPD1 skin. Mission systems that explicitly require a real COP ped type still see PLAYER1.
- This is a source-level implementation. Confirm that Ballas and other gangs stop issuing hood challenges, that ordinary gang behavior remains intact, and that relationships restore correctly in-game on GTA SA Android 2.11.311. SA:COOP multiplayer behavior also remains unverified.

## Police AI 0.9.32

- Replaced the military backup Barracks with the four-seat Patriot (model 470). It carries one soldier driver and up to three M4-armed passengers.

## Police AI 0.9.31

- Added a dedicated MILITARY BACKUP control. It dispatches a Patriot military truck (model 470) with Army soldiers (model 287), filling its available passenger seats and equipping each soldier with an M4 rifle. The GTA SA Patriot has four seats total, carrying a driver and up to three passengers.
- Added a pedestrian-pool reserve check based on the actual vehicle occupant capacity before creating backup peds, preventing a large requested squad from exhausting the native ped pool.
- Ride With Me overflow officers can now take nearby unoccupied civilian world vehicles. Police AI response vehicles, escort-assigned vehicles, the military truck, and air-support vehicles are excluded from borrowing.
- Removed the automatic escort dismount cycle when the player leaves their vehicle. Assigned escort drivers remain in their own cars instead of repeatedly exiting and re-entering when the player changes between on-foot and driving.
- Changed emergency and convoy driving to GTA's native cautious driving style 5, which still routes around traffic and pedestrians while respecting traffic lights. Increased response cruise speed to 45 so units continue to hurry without using the previous more aggressive light-ignoring style.
- This is a source-level implementation. Vehicle model capacity, military soldier seating, M4 loadout, and convoy behavior still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.30

- Replaced the Maverick's repeated fixed-coordinate inbound orders with GTA's native HELI_FOLLOW_ENTITY (0726) task. The helicopter now follows the live player ped and the player's current vehicle, keeping a 70-unit follow radius instead of repeatedly resetting a waypoint that can leave it climbing in place.
- The native follow task is maintained while no hostile target is available and is reassigned only when the player changes vehicles or the support state changes. Hostile target acquisition still switches to native POLICE_HELI_CHASE_ENTITY (0727), then returns to following the player when the hostile target is no longer available.
- Reworked dismissal to calculate a waypoint from the helicopter's actual current position, extending 450 units farther away from the player. Reduced the departure altitude band from 200..280 to 80..110 to avoid a large vertical climb before horizontal travel.
- Added departure position, player-distance, origin-distance, and target-distance diagnostics every five seconds so a stationary or vertically climbing helicopter can be distinguished from one making horizontal progress.
- Departure completion now measures horizontal XY clearance only. A vertical climb above the player can no longer be mistaken for a successful departure or trigger premature helicopter removal.
- This is a source-level correction. Actual inbound movement, arrival positioning, dismissal, and SA:COOP synchronization still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.29

- Added native LAPD1 player speech initialization. When the local player uses model 280, the mod rebuilds the player's speech audio entity from the model's configured emergency-police voice data instead of leaving the speech entity initialized for CJ. If the native speech symbols are unavailable or the model has no initialized voice, the previous speech entity is preserved.
- Added contextual native LAPD1 voice reactions while walking or patrolling, pursuing nearby hostile gang members or criminal pedestrians on foot, and after a pedestrian death is confirmed as caused by the player.
- Uses GTA's native global speech contexts and native `CPed::Say` playback. Patrol comments are throttled to 45 seconds and pursuit comments to 14 seconds to avoid repetitive chatter. Speech is local-player-skin-specific and does not change the player's ped type, movement, camera, weapon selection, or wanted-level logic.
- Added diagnostics for native speech symbol availability, initialized voice type and ID, and each triggered speech context. Actual voice audibility and SA:COOP replication still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.28

- Corrected Maverick flight setup to match a working GTA helicopter autopilot sequence. The pilot receives `SET_CAR_TO_NORMAL_DRIVER` (00A9) after a 300ms seating delay, then the helicopter receives both `SET_CAR_MAX_SPEED` (00AD) and `SET_CAR_SPEED_ON_PATH` (06FD) at 300.
- Changed the `HELI_GOTO_COORDS` (04A2) altitude band from 45–65 to 200–280, matching the established GTA helicopter-control script pattern. Applied the same altitude and speed settings to approach and departure orders.
- Added periodic flight-position and player-distance logging, plus command-condition diagnostics for the approach order. These logs will distinguish a helicopter that is stationary from one that is moving but not reaching the player.
- This is a source-level correction. Actual flight, arrival, combat, and SA:COOP synchronization still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.27

- Fixed Maverick air support spawning without actually beginning its flight. The pilot is now initialized with GTA's native `SET_CAR_TO_NORMAL_DRIVER` (00A9) command before receiving the helicopter autopilot order, matching the stock vehicle-autopilot setup used by GTA scripts.
- Increased the helicopter's native maximum flight speed to 300 so the 250m off-screen spawn can close on the player in a reasonable time. The same speed limit is applied to the native police-helicopter pursuit behavior.
- This is a source-level flight-task initialization fix. Actual helicopter movement, arrival, combat, and SA:COOP synchronization still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.26

- Fixed Maverick pilot creation being rejected when `CREATE_CHAR_INSIDE_CAR` (0129) returned a false script condition flag despite creating a valid pilot. Pilot seating is now verified directly through the native pedestrian-to-vehicle pointer and the vehicle's driver-seat pointer, with the opcode result retained only for diagnostics.
- Added detailed diagnostics for the opcode condition, vehicle handle and pointer, pilot handle and pointer, pilot vehicle pointer, native driver pointer, and GTA's queried driver handle. Failed creations clean up only the newly created pilot and helicopter.
- Maverick creation and seating still require in-game verification, including multiplayer testing with SA:COOP.

## Police AI 0.9.25

- Fixed Maverick Air Support being rejected when GTA's `CREATE_CAR` (00A5) opcode returned a false script condition flag despite creating a valid vehicle. The air-support path now validates the returned vehicle handle and `CPools::GetVehicle` lookup, matching the established ground-backup creation path. The opcode condition result is retained only as a diagnostic.
- Improved failure logging with the condition result, returned handle, pool lookup, model ID, spawn coordinates, and available vehicle-pool capacity. A failure toast now points to `policeai.log`.
- This corrects the source-level false-negative. Maverick spawning, pilot seating, combat, and SA:COOP multiplayer synchronization still require in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.23

- Moved the Police AI game-thread scheduler from `CRunningScript::Process` to `OS_ApplicationTick`. This prevents Police AI script commands from running while SA:COOP has an active `CurrentScript()` context, which could cause its ped and vehicle creation hooks to misclassify Police AI backup units as mission-script entities.
- This is a source-level compatibility fix based on SA:COOP's script ownership hooks. Multiplayer crash prevention and normal gameplay still require in-game verification.

## Police AI 0.9.15

- Made Ride With Me and Use Cruiser mutually exclusive. Selecting Ride With Me releases the convoy controller before passenger tasks are issued, preventing the cruiser scheduler from ordering newly boarded officers back out.
- Ride With Me now handles officers who are still seated in a previous response or escort vehicle. It issues a timed, retried native exit task, then boards the officer into the player's current vehicle. Officers already seated in the player's vehicle are retained as passengers. Officers remain inside an arriving backup response vehicle until it reaches its arrival state, preventing premature exits while it is still driving.
- Use Cruiser now creates an agency-appropriate escort vehicle on a nearby road node when no suitable empty police vehicle is available. The officer is assigned as its driver and receives the native vehicle-entry task.
- Officers waiting for an escort vehicle are held in place instead of continuing to run after the player. Created escort vehicles are retired and removed only after they become empty. Borrowed world vehicles are never deleted.
- Added diagnostics for escort vehicle creation, assignment, passenger transfer, and retired vehicle cleanup. In-game behavior still requires testing on GTA SA Android 2.11.311.

## Police AI 0.9.14

- Fixed a remaining USE CRUISER entry-point mismatch. The button previously checked only FindPlayerVehicle plus the script driver handle, while the recurring convoy controller had a separate ped-vehicle fallback. It now shares one resolver that checks both the player's native ped vehicle pointer and FindPlayerVehicle, preferring the candidate whose GTA driver query confirms the player. The same resolver is used by the button and convoy tick.
- Added a button-time diagnostic with the player ped handle, selected vehicle handle/model, driver handle, bike state, and final driver-confirmation result. If the action is rejected, the log now records exactly why instead of leaving the team apparently idle.

## Police AI 0.9.13

- Fixed a second vehicle-anchor failure path found after the 0.9.12 motorcycle change. USE CRUISER now resolves ordinary cars through the game's native FindPlayerVehicle function first, then falls back to the ped's native vehicle pointer for motorcycles. This keeps the button's car detection and the per-frame convoy controller aligned.
- Added a five-second vehicle-anchor diagnostic recording the native player-vehicle pointer, ped vehicle handle, selected vehicle handle/model, driver handle, bike state, pending officer count, assigned cruiser count, and vehicle-pool symbol availability. This makes any remaining scan failure identifiable from `policeai.log` instead of silently holding officers.

## Police AI 0.9.12

- Fixed USE CRUISER stalling when the player rides a motorcycle. The convoy controller now resolves the player's current vehicle from the ped's native vehicle pointer instead of relying on FindPlayerVehicle, which can fail to return motorcycles on this Android build. It uses GTA's native IS_CHAR_DRIVING_BIKE opcode (047A) to recognize the LAPD motorcycle.
- LAPD backup officers now use GTA's dedicated COP Colt .45 weapon skill (3), not PRO/Hitman skill (2), preventing the dual-wield Colt animation while retaining the native single-pistol police animation. Their GTA native accuracy and shoot rate remain set to 100. FBI and SWAT retain PRO weapon skill.
- Added diagnostic logging when a motorcycle is accepted as the convoy anchor and when the combat profile applies single-wield LAPD skill.

## Police AI 0.9.11

- Replaced escort-vehicle spawning with a scan of the existing GTA vehicle pool. USE CRUISER now searches nearby vehicles and accepts only LAPD cruisers (model 596), FBI Ranchers (model 490), and SWAT Enforcers (model 427).
- A candidate vehicle is rejected if it has a driver or any occupied passenger seat. The nearest available vehicle matching the officer's agency is preferred, with the other two supported police vehicle types as fallback.
- Each discovered vehicle is reserved to one officer before issuing native TASK_ENTER_CAR_AS_DRIVER. Boarding is retried if the entry task does not complete, and a vehicle taken by another driver is released and the officer is returned to the queue.
- Officers waiting for a vehicle are held in place. The normal on-foot Follow task is suppressed for queued and boarding officers so it cannot replace the vehicle-entry task.
- USE CRUISER no longer creates vehicles or deletes/changes the borrowed world vehicles when Police AI is stopped. If no eligible empty vehicle is nearby, the officer stays queued and the scan retries.
- Native boarding, ambient vehicle availability, and convoy driving still require in-game verification on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.10

- Fixed Ride With Me disembarkation when GTA still reports the player's previous vehicle after the player has exited. Passenger exit tasks now target the actual ride-along vehicle and retry if an officer remains seated.
- Disembarkation does not finish while passenger-entry tasks are still pending, so late-entering officers remain tracked and receive an exit order.
- Fixed USE CRUISER transport switching so it can take over from an existing ride-along session. Queued officers are ordered out of their current vehicles and monitored until they are on foot before they search for an available police vehicle.
- Improved escort spawn recovery by widening safe road-node search bounds and logging when a safe spawn node cannot be found. Officers remain queued instead of silently standing idle.
- In-game exit timing, vehicle entry, and road spawning still require device verification.

## Police AI 0.9.9

- Reworked USE CRUISER into a coordinated escort formation. Each available backup officer can drive an agency-matched escort vehicle, with vehicles assigned to a rear, left-wing, or right-wing road position behind the player's vehicle.
- RIDE WITH ME now fills available passenger seats first. Officers who cannot fit are queued to search for an available police vehicle instead of being left behind.
- Escort cars use GTA's native road-node lookup and TASK_CAR_DRIVE_TO_COORD with the native avoid-cars driving style (2), a conservative 20.0 cruise speed, and limited task refreshes to reduce traffic collisions and navigation jitter.
- Escort vehicles are created only when the player is driving. If the player stops driving, active escort cruisers are idled instead of continuing toward stale coordinates.
- Vehicle-pool limits and failed road-node lookups leave officers queued for retry. Native driving still requires in-game testing, especially around unusual road geometry and dense traffic.

## Police AI 0.9.8

- Added a shared elite combat profile to every LAPD, FBI, and SWAT backup officer. GTA's native `SET_CHAR_ACCURACY` is set to 100, `SET_CHAR_SHOOT_RATE` is set to 100, and `SET_CHAR_WEAPON_SKILL` is set to PRO (2). Each officer selects the firearm matching their agency: Colt .45, MP5, or Micro SMG.
- Resolve and call the game's native `CPed::SetPedDefaultDecisionMaker` for managed backup officers so they use the standard GTA event and decision response instead of remaining passive mission peds. If that optional symbol is unavailable, the explicit threat scanner remains active and the log records the fallback.
- Expanded automatic threat awareness to all backup agencies. In Follow, Guard, and Hold modes, the team scans for criminal pedestrians within 65 metres and coordinates a native `TASK_KILL_CHAR_ON_FOOT` response. Officers still assist teammates when GTA confirms that an attacker damaged them. Damage-confirmed attacks on the player take priority over passive criminal scanning.
- Explicit Patrol, Investigate, Pursuit, and Arrest orders are not interrupted by automatic criminal acquisition.
- Accuracy, shoot rate, and weapon skill use verified GTA SA SCM opcodes. In-game combat balance and target acquisition still require device testing.

## Police AI 0.9.6

- Fixed a false-completion condition where `allLanded` started true and only checked the officers currently tracked. A single landed officer could therefore trigger the completion toast and send the Maverick away. Completion now requires four distinct tracked, live, grounded officers.
- Removed the partial-team timeout path that could release a one-to-three-officer deployment as complete. The Maverick stays on station while the native helicopter still has SWAT occupants to deploy.
- The controller no longer takes over a rappeller at 2.5m above ground. It waits until the native `abseil` animation has ended and the officer is within 0.35m of ground before changing ped type or issuing follow tasks.
- Follow orders now refresh at 900ms instead of 4 seconds, with a 1.5m arrival radius and no task restart when the officer is already close.
- Runtime animation and deployment still require in-game verification.

## Police AI 0.9.5

- Convert each native SWAT rappeller from COP ped type to the same managed mission-officer type used by ground backup, but only after confirming it has landed. This prevents the native cop AI from taking back control of the officer's follow and combat tasks during the escort phase.
- Reassert the Micro SMG loadout and selected weapon during SWAT follow updates, and immediately before the SWAT combat task.
- The conversion is deliberately not performed while the native rope task is active.
- Runtime behavior remains unverified until tested in GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.4

- Removed the airborne `0A1A TASK_PLAY_ANIM` fallback. It could replace the native `CTaskComplexUseSwatRope` task and interrupt the actual helicopter rappel. GTA's `CHeli::SendDownSwat` is now left in control of both the rope task and its original `ANIM_STD_ABSEIL` animation.
- Deferred Micro SMG grant and selection until each rappeller is confirmed on the ground, avoiding task changes during descent.
- Reasserted Micro SMG weapon 28 immediately before assigning the native SWAT combat task.
- Reduced the post-detection landing monitor delay so the Maverick can begin departure promptly once all tracked officers are grounded.
- This is source-level correction only. In-game rappel, combat, following, and helicopter departure still require runtime verification on GTA SA Android 2.11.311 with SA:COOP.

# LAPD1 Native Police Behavior

**Mod version:** 0.9.26

### 0.9.3 SWAT pool-handle and deployment-count fix
- Fix both SWAT pedestrian-pool scans to construct GTA's generation-encoded ped handle as `(slot << 8) | poolReference` before calling `CPools::GetPed`. Passing the raw pool slot to `GetPed` caused the mod to miss newly created native rappellers, leaving them without the animation fallback, weapon selection, follow registration, and protection behavior.
- Capture pre-existing model-285 peds with the same correct handle encoding so existing SWAT peds are not mistaken for newly deployed officers.
- Request exactly four officers for SWAT dispatch, matching the four-person native `CHeli::SendDownSwat` team instead of the previous three-officer request count.
- Correct the startup log version to 0.9.3 so runtime logs identify the actual installed build instead of incorrectly reporting 0.8.9.

### 0.9.2 SWAT deployment release, escort, and combat corrections
- Apply the original PED/abseil secondary animation fallback immediately when the native blend is not visible. Do not suppress the fallback just because the officer is already close to the ground.
- Release each grounded rappeller independently so one delayed rope task cannot keep the other officers out of the follow and protection controller.
- Add a bounded 30-second landing grace after all four native SWAT peds have been tracked. If a rope task remains stuck, the Maverick departs without clearing the remaining officer's native rope task.
- Replace the previous footstep-trail task with GTA's native TASK_GOTO_CHAR_ON_FOOT targeting the player. This makes officers move toward the player's current position instead of following stale footsteps.
- Keep the Micro SMG selected after landing and let the SWAT team acquire nearby criminal peds for protection. The existing native TASK_KILL_CHAR_ON_FOOT task is used to engage those threats.
- Avoid re-clearing and re-issuing the landing task every frame. Each grounded SWAT officer is released once, then normal follow orders take over.

### 0.9.1 SWAT animation, weapons, follow, and helicopter gun safety
- Request and wait for the Micro SMG weapon model (model 352) before dispatching the SWAT Maverick. Explicitly grant weapon type 28 and select it for every native model-285 rappeller, then re-apply the loadout after landing.
- Keep GTA's native `CHeli::SendDownSwat` rope sequence as the primary movement task. If the original `abseil` blend is not active while a rappeller is airborne, request the original `PED/abseil` animation as a secondary task without replacing rope movement.
- Clear the native post-rappel cop-wander task after the officer is confirmed on the ground, assign `TASK_FOLLOW_FOOTSTEPS`, and refresh the follow task during normal Follow orders so default cop behavior cannot leave the team behind.
- Confirm landing with GTA's native height-above-ground query rather than comparing the officer's Z coordinate with the player's. This supports rooftops, slopes, and different ground elevations.
- Temporarily enable `SET_POLICE_IGNORE_PLAYER` only while the Maverick is using the native police-heli insertion mission. This prevents the original searchlight gun from firing at the player. Restore normal wanted behavior when the helicopter switches to its departure waypoint.

### 0.9.0 SWAT rappel animation, follow behavior, and helicopter safety
- Wait for the original PED animation block to be loaded before enabling native SWAT deployment. The game's abseil task uses the original `PED/abseil` animation.
- Track every newly-created model-285 SWAT ped during the active deployment instead of requiring it to remain within 25 metres of the helicopter during a polling interval. This prevents fast-descending officers from being missed and avoids a false deployment-failure result after they have already spawned.
- Do not give the model-285 helicopter pilot the SWAT minigun loadout. The pilot remains an unarmed transport pilot, preventing the police-heli chase mission from making the Maverick attack the player.
- After the rappellers are confirmed landed, replace the native post-rope cop-wander task with native `TASK_FOLLOW_FOOTSTEPS` for each living officer. They join the normal Follow and damage-confirmed Protect controller, and the helicopter is then sent away.

### 0.8.9 original native SWAT helicopter deployment
- Replaced manual SCM opcode 0503 rappeller creation with the game's original CHeli::ProcessControl and CHeli::SendDownSwat path. With POLICE_HELI_CHASE_ENTITY active, GTA itself creates the four SWAT officers, attaches each rope to the helicopter, disables ped collision during descent, starts the original abseil animation, and assigns the native rope task followed by normal cop wandering.
- This restores the original deployment safety checks: helicopter within 50 metres of its target, total 3D movement speed no greater than 0.1 m/s, ground below the rope point within 2.5 metres of the target's height, and no water beneath the rope. The native function also checks rope registration before creating each officer.
- Matched CHeli::GenerateHeli response settings: initial spawn 250 metres away and 50 metres above the player, minimum terrain clearance 12 metres, and cruise speed 70. This replaces the previous 35-metre clearance and 100 cruise speed that kept the helicopter unnecessarily high and fast.
- The mod now detects the four newly created native SWAT peds and waits for their descent before sending the helicopter away. It no longer creates generic rope tasks or manually positions officers outside the helicopter's own rope system.
- The original wanted-level code marks SWAT as required at exactly four stars and requests two helicopters at wanted levels four through six. This standalone SWAT backup action manages the Police Maverick only. It does not create the separate News Chopper that the full wanted-level helicopter manager may add.

### 0.8.7 SWAT helicopter command argument correction
- Corrected the original POLICE_HELI_CHASE_ENTITY command to pass all four required parameters: helicopter handle, target pedestrian handle, target vehicle handle (-1), and minimum flight height. The previous call omitted the target-vehicle parameter.
- Replaced direct calls to CAutomobile::TellHeliToGoToCoors with the original SCM HELI_GOTO_COORDS command (1186 / 0x04A2), which performs the native flight-waypoint operation through the game's own script interpreter.

### 0.8.5 earlier SWAT crash correction
- Earlier versions avoided the native helicopter rappel method because of concerns about direct C++ ABI calls and instead used SCM opcode 0503. That opcode creates a generic rope task and does not reproduce the complete helicopter-attached sequence used by CHeli::SendDownSwat.
- Version 0.8.9 replaces that workaround. The game now runs its own CHeli::ProcessControl and SendDownSwat implementation, including native helicopter rope IDs, attached rope updates, collision disablement, abseil animation, and the post-descent cop task.
- The dedicated off-screen aerial spawn search remains. Ground backup vehicles continue to require a valid off-screen road node.
- On-foot backup officers use native TASK_FOLLOW_FOOTSTEPS opcode 0850, issued once per officer instead of repeatedly replacing movement tasks.
- After native rappellers descend, the Maverick receives the original SCM HELI_GOTO_COORDS command (1186 / 0x04A2) to leave the area.

### 0.8.2 group behavior and vehicle exit correction
- Ground backup officers begin the staggered native exit sequence immediately when the response cruiser reaches its stopped arrival point.
- Ride With Me remains available after officers have exited. If the player leaves the ride-along vehicle, seated managed officers exit one at a time and regroup on foot.
- Follow behavior now uses GTA's native TASK_FOLLOW_FOOTSTEPS for continuous, path-aware movement without scripted coordinate snapping.
- Damage-confirmed self-defense checks each managed officer. When an enemy damages one officer, nearby managed officers assist against that same attacker.
- If the player exits before passenger-entry tasks finish, those pending officers remain tracked until they enter and exit or the native boarding task times out.
- Existing passenger task ownership and anti-reentry protections remain in place.


### 0.8.0 combat behavior correction
- Backup officers now spawn as isolated `PEDTYPE_MISSION4` actors instead of native `PEDTYPE_COP` actors. Their police models, uniforms, weapons, and vehicle seats are unchanged, but GTA's ambient `CCopPed` criminal-hunting behavior no longer assigns them unrelated gang or criminal targets.
- Automatic defense is now damage-confirmed. Officers retaliate only when GTA's `HAS_CHAR_BEEN_DAMAGED_BY_CHAR` query identifies a pedestrian that damaged the player. Nearby criminals and unrelated gunfire do not trigger attacks.
- Automatic defense still requires confirmed damage. An officer attacked by an enemy triggers team assistance against that attacker. Player damage protection remains limited to Follow, Guard, or Hold behavior.
- Removed the broken per-ped relationship routine. It passed ped handles into `SET_RELATIONSHIP` and `CLEAR_RELATIONSHIP`, whose arguments are relationship and ped-type IDs, not actor handles.

### 0.7.8 stability changes
- Passenger-entry tasks now expire after 12 seconds. The monitor waits 14 seconds before allowing a manual retry, preventing an old task from overlapping a new attempt.
- Backup officers stay inside their response vehicle until a transport option is selected.
- Ride With Me remains active after officers leave the response cruiser to board a different player vehicle.
- The mod relinquishes a backup vehicle if another driver takes control and preserves any backup, patrol, or SWAT vehicle occupied by a player or another non-mod pedestrian.
- The Colt .45 COP skill override waits for the COLT45 animation block to load.
- Removed high-volume per-frame diagnostics and added a CI regression test for unsigned timer underflow.
- Backup seat-recovery retries now refuse to pull an officer back into the response cruiser after Ride With Me has assigned that officer to the player's vehicle. Manual vehicle-exit orders also preserve ride-along passengers.


An AML mod for GTA San Andreas Android Classic 2.11.311. LAPD1 is model 280. The goal is to keep police behavior, weapons, animations, and speech inside the original GTA SA systems.

## Target and player control

- Package: `com.rockstargames.gtasa`
- Version: `2.11.311`
- Game library: `libGame.so`
- Runtime gameplay remains ARM64-only until the exact ARMv7 game build is verified.
- LAPD1 is checked by model ID 280.
- The local player remains directly controlled. The mod does not take over movement, camera, aiming, shooting, or vehicle controls.
- The local player always remains `PEDTYPE_PLAYER`. When Police AI is enabled, the mod grants the player the native nightstick and Colt .45 once per player ped, then restores the weapon that was selected before the grant. This means unarmed stays selected if it was selected, and weapon switching remains manual.
- The player remains `PEDTYPE_PLAYER`. LAPD1 virtual recognition uses native per-character relationship commands for nearby ambient pedestrians. It does not rewrite the global pedestrian relationship table or access private acquaintance-memory offsets.

## LAPD1 wanted-level and pedestrian response

- Police AI does not clear the player's wanted level or change GTA's maximum wanted level. LAPD1 model 280 can receive the normal wanted stars.
- SA:COOP includes the current wanted level in both its in-car and on-foot player state, so wanted stars remain synchronized with other players.
- Backup and air-support requests remain controlled by the Police AI overlay. Removing the zero-wanted override does not add automatic SWAT dispatch or a custom wanted-level system.
- No player ped-type mutation or global relationship-table modification is performed. Nearby ambient pedestrians can receive a reversible per-character respect relationship toward PLAYER1 while LAPD1 is active. Backup officers use a reserved mission ped type so native COP criminal-hunting behavior does not take over their tasks.

## Native police loadout and animation

- The player receives the original GTA SA nightstick (weapon 3) and Colt .45 (weapon 22). Backup officers receive agency-specific weapons: LAPD uses the Colt .45 (22), SWAT uses the Micro SMG (28), and FBI uses the MP5 (29). All backup officers receive 100 weapon accuracy, 100 shooting rate, and PRO weapon skill through GTA's native SCM commands. Their standard native decision maker is restored for world-event awareness. The player keeps the previously selected weapon and manually chooses when to equip either police weapon.
- LAPD1 uses the game's SWAT animation group from its original model definition. No replacement aiming or firing animation is injected.
- While model 280 is active, a narrow hook on `CPed::GetWeaponSkill` returns GTA's hidden COP skill level (3) only when the local LAPD1 player requests the Colt .45 weapon skill. The mod requests the original `COLT45` animation block and waits until GTA confirms it is loaded before enabling the override. The weapon task then receives the native COP `CWeaponInfo` and selects the original `colt_cop` aiming and firing animations. This does not modify player statistics, play scripted animations over the player's controls, change the player's ped type, or affect other weapons.
- LAPD backup uses model 280 officers in the native LSPD cruiser (model 596). FBI backup uses model 286 agents in the black FBI Rancher (model 490). SWAT backup uses four model 285 officers in the Enforcer SWAT truck (model 427). SWAT uses the same native ground-vehicle response route as the other agencies. All four officers are created directly in the truck, receive Micro SMGs (weapon 28), and exit in the normal staggered ground-arrival sequence. The dispatch is cancelled rather than reported as complete if all four officers cannot be seated. Ground vehicles use native `TASK_CAR_DRIVE_TO_COORD` with GTA's `DRIVING_STYLE_STOP_FOR_CARS_IGNORE_LIGHTS` style (4) and a 28.0 cruise speed. Ground vehicles are routed to a nearby road node, and the driver is not ordered to move until every created officer is seated. The siren is enabled during response and disabled after ground arrival. The mod does not teleport officers or take over the player's vehicle.

## Controls

- **POLICE AI** enables or disables the LAPD1 officer support behavior.
- **STOP AI** removes officers created by this mod. A backup or patrol vehicle is preserved if the player or another non-mod pedestrian is occupying it.
- **CALL BACKUP** requests 2 to 4 LAPD1 officers in an LSPD cruiser. All backup types share a five-second cooldown, and accepted requests wait in a queue until the active dispatch vehicle clears.
- **SWAT BACKUP** sends an Enforcer SWAT truck (model 427) carrying four model 285 SWAT officers. They arrive by road, exit normally, and join the on-foot SWAT team.
- **FBI BACKUP** sends FBI model 286 agents in a black FBI Rancher.
- **CALL AIR SUPPORT** requests a separate Police Maverick helicopter (model 497). It approaches from a safe off-screen aerial spawn and uses GTA's native `POLICE_HELI_CHASE_ENTITY` mission to engage the nearest hostile criminal pedestrian within 220 metres with the helicopter's mounted gun. It does not replace SWAT's Enforcer truck or occupy the ground-backup dispatch slot.
- **DISMISS HELICOPTER BACKUP** sends the Maverick to a distant departure waypoint. The controller reissues the waypoint if needed and removes the empty helicopter only after it has cleared at least 160 metres from the player. If another person takes control or occupies it, the mod releases tracking and preserves the vehicle.
- Air support shares the existing five-second backup request cooldown. Both air-support buttons work independently of whether ground officers are assigned. STOP AI also orders an active Maverick to depart.
- All ground dispatch types use original GTA vehicle and pedestrian models. Vehicle backup is requested outdoors.
- **JOIN TEAM** assigns GTA's native follow behavior to on-foot officers. While in Follow, Guard, or Hold, all backup agencies automatically scan for criminal pedestrians within 65 metres and engage them as a coordinated team. Officers also assist a teammate after GTA confirms that an attacker damaged that officer. Automatic threat acquisition does not interrupt explicit Patrol, Investigate, Pursuit, or Arrest orders. **RIDE WITH ME** is the separate vehicle-transport command. It uses GTA's native passenger-entry task, gives each officer a reserved available passenger seat, and does not retry timed-out entry tasks automatically.
- **LEAVE TEAM** asks the officers to hold their current positions.
- **EDIT BUTTONS** moves and saves the overlay controls.

The overlay also includes **RIDE WITH ME** and **USE CRUISER** for ground backup, including the SWAT Enforcer truck. Officers immediately exit the response vehicle in a staggered sequence when it stops at the arrival point, unless Ride With Me was selected for that same response vehicle before arrival. **RIDE WITH ME** fills the player's available passenger seats first. Any officers who do not fit are assigned individual agency-matched escort vehicles and join the escort formation. **USE CRUISER** assigns each available officer an existing unoccupied agency vehicle before considering ordinary traffic: the officer's matching vehicle first, then other nearby LSPD cruisers (596), SWAT Enforcers (427), FBI Ranchers (490), and military Patriots (470). Only when no supported police or military vehicle is available does it use an unoccupied ordinary traffic vehicle. It never commandeers an occupied NPC vehicle and never creates a replacement vehicle. Escort vehicles follow the player's vehicle in rotating rear, left-wing, and right-wing positions using GTA's native road-node and vehicle-driving tasks. When the player exits their vehicle, escort drivers and passengers leave their cars and return to on-foot Follow mode. If the player starts driving again, the officers can be assigned vehicles again. SWAT and military backups use their matching transport models when available. The overlay avoids unrelated police systems and custom player-vehicle control.

## Native speech

The mod does not use Android TextToSpeech or custom written dialogue. On backup requests it resolves and calls the native `CPed::SayScript` symbol with the original scripted speech event 36000. That event maps to SCRIPT Bank_171, sound 0, the original “Officer in need of backup” line. If the native symbol is unavailable, the previous mission-audio-slot playback remains as a fallback. The player's normal speech entity and ped type are not rewritten. No Rockstar audio is extracted, copied, or redistributed.

## Diagnostics and build

Diagnostics are written to `Download/policeai.log` when Android permits access. Each new Police AI session opens the file in truncate mode, so entries from previous versions or previous launches are not mixed into the current session. The first lines identify Police AI version 0.9.26 and the target game version. If file logging cannot be opened, a warning is sent to Android logcat. The native crash logger also records fatal `SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGILL`, and `SIGFPE` signals, including the signal number, fault address, process ID, and thread ID, before handing the signal back to the previous handler. This is a crash marker, not a full tombstone or native stack trace. The `OS_ApplicationTick` update hook has a re-entry guard and runs Police AI updates outside the active `CRunningScript::Process` context. Backup officers use a reserved mission ped type and damage-confirmed retaliation. No global relationship table or acquaintance pointer is modified. The emergency driving style and corrected native passenger task argument order follow GTA's SCM opcode definitions. Ride-along pending timers use monotonic timestamps with an ordering guard to prevent unsigned underflow. Device testing is still required.


## SWAT ground backup replacement (Police AI 0.9.7)

- Removed the SWAT Police Maverick dispatch and native helicopter rappel workflow from active backup behavior.
- SWAT now uses the Enforcer (vehicle model 427) and creates four model 285 officers directly in its seats.
- All four officers must be created successfully. A partial SWAT truck crew is deleted and the dispatch is cancelled rather than showing a false four-officer completion.
- The four officers receive Micro SMGs and use the existing ground-vehicle arrival, staggered exit, follow, combat, and ride-along systems.
- The wanted-level SWAT response also uses the Enforcer truck. LAPD and FBI dispatch behavior is unchanged.

## Backup call animation and voice

- When the player successfully requests backup on foot, Police AI plays the original GTA SA `PED/phone_talk` phone-conversation animation for 2.2 seconds. The `PED` animation block is requested when Police AI is enabled.
- The animation is skipped while the player is in a vehicle so manual driving controls are not interrupted.
- This is a visual phone-call gesture. It does not trigger the original LSPD spoken line “Officer in need of backup”. The phrase exists in the original emergency pedestrian audio content, but its exact native trigger or speech-table mapping for a player-controlled LAPD1 ped remains unverified.
- No dedicated radio-call gesture has been verified in the original `COP_AMBIENT` set. `Coplook_watch` is a watch-checking animation and is not used.


## Native task argument correction (0.5.9)

- Corrected every `05CA TASK_ENTER_CAR_AS_PASSENGER` call to pass timeout before passenger seat index. The previous order supplied an invalid seat value and could cause failed or instant passenger-entry behavior.
- Corrected `0503 CREATE_CHAR_ON_ROPE_WITH_PEDTYPE` to use its original mission ped type 27. This is a special requirement of the SWAT rope opcode and is not the normal cop ped type used when creating ground officers.
- Kept the helicopter pilot aboard and retained the original two-rappeller deployment. The rope behavior still requires in-game confirmation on GTA SA Android 2.11.311.


## Emergency transport and ride-along stability (0.6.0)

- Reworked RIDE WITH ME to use GTA's native vehicle queries for the driver's seat, passenger capacity, seat availability, and officer vehicle occupancy. This removes ARM64-sensitive direct reads of vehicle passenger pointers from the button action that previously crashed.
- Boarding tasks remain native GTA `05CA` tasks, with the Android SA:COOP argument convention of timeout followed by passenger seat index. Boarding requests now have a 30-second timeout and are not reissued while pending.
- SWAT deployment is protected from overlapping backup requests. A second dispatch cannot overwrite the active helicopter's deployment state while rappel deployment is pending.
- Earlier versions used a 35-metre minimum flight height. Version 0.8.9 now uses the original CHeli::GenerateHeli 12-metre minimum terrain clearance and 70 cruise speed.
- If the SWAT helicopter pilot becomes unavailable, the mod aborts the deployment without issuing `TASK_LEAVE_CAR` to any helicopter occupant. This prevents the failure path from making officers jump out of the aircraft.
- Ground response vehicles use native driving style 4, `DRIVING_STYLE_STOP_FOR_CARS_IGNORE_LIGHTS`, with a 28.0 cruise speed. This ignores traffic signals while still yielding to blocking cars, rather than blindly ploughing through traffic.
- SWAT backup now uses the Enforcer ground vehicle instead of any helicopter or rappel behavior.


## Backup arrival and repeated dispatch (Police AI 0.7.1)

- Ground backup officers now receive staggered native exit tasks, one officer at a time, instead of all officers being ordered out during the same game update. The dispatch slot is released after every living officer has left the response vehicle. The patrol cruiser remains parked.
- Additional LAPD or FBI backup calls can be made after the previous ground unit has arrived and its officers have exited. Existing officers remain assigned to the player. The old four-officer team cap has been removed.
- SWAT rappellers deploy sequentially rather than being created together. Their rope start positions are moved farther from the Police Maverick rotor disk, and the next rappeller waits until the previous one has descended clear of the aircraft or a safety interval has elapsed.
- The helicopter remains in the area until living rappellers have descended to ground level. It then receives a departure waypoint and is removed only after it has moved at least 160 metres from the player. If it has not cleared the area, the departure task is reissued rather than deleting it nearby.
- If no safe rappel position is reached, the helicopter leaves without ordering its crew to jump.

These changes are compile-verified by the repository's ARM64 and ARMv7 jobs. In-game timing, rope attachment, rotor clearance, helicopter flight away from the player, and the original crash reproduction still require testing on GTA SA Android 2.11.311 with SA:COOP.


## Ground backup exit crash follow-up (Police AI 0.7.1)

- Replaced the two-argument `TASK_LEAVE_CAR` opcode used during backup arrival with native `TASK_LEAVE_ANY_CAR` (SCM 0633), which only takes the pedestrian handle.
- Ground backup exit tasks remain staggered, now with a 1.2-second interval.
- Normal follow, protect, and other officer task orders are paused while the ground backup exit sequence is active. This prevents Police AI from replacing the exit task while GTA is transitioning the officer out of the vehicle.
- Officer pruning and arrival checks use GTA's native dead-ped query instead of reading ped health memory during the exit sequence.

This is a targeted crash mitigation based on the repeated crash immediately after the backup exit-task logs. ARM64 and ARMv7 CI must pass, and the exit sequence still requires on-device testing on GTA SA Android 2.11.311 with SA:COOP.

## Maverick air support (0.9.26)

- Added separate **CALL AIR SUPPORT** and **DISMISS HELICOPTER BACKUP** overlay actions.
- Air support creates a Police Maverick (model 497) with a managed LAPD pilot from a safe off-screen aerial spawn. It does not reuse the SWAT Enforcer dispatch state or add the pilot to the on-foot officer team.
- When a hostile gang member or criminal pedestrian is within 220 metres, the helicopter uses the original `POLICE_HELI_CHASE_ENTITY` opcode (0x0727) and GTA's native police-helicopter gun behavior. It also passes the target vehicle when that hostile is inside a vehicle, while excluding the player's vehicle and managed police vehicles to avoid friendly fire. Its native follow radius is set to 20 metres. The target is refreshed when the nearest valid hostile changes. When no target is available, the helicopter receives a waypoint near the player rather than being ordered to attack the player.
- Dismissal uses the original `HELI_GOTO_COORDS` opcode (0x04A2), with a waypoint 300 metres away and a native 45 to 65 metre altitude band. The departure order is refreshed if the helicopter has not cleared the area. The vehicle is removed only after it has travelled at least 160 metres from its departure origin and, while the player is outdoors, is also at least 160 metres from the player's current position. Interior coordinates are never compared with outdoor helicopter coordinates. An externally occupied or commandeered helicopter is preserved.
- Air support shares the five-second backup cooldown. Its flight controller continues running after STOP AI so the helicopter can finish departing.
- CI compilation verifies the ARM64 and ARMv7 source builds. Actual gun targeting, flight approach, and departure still require in-game testing on GTA SA Android 2.11.311 with SA:COOP.

## Native 2.11.311 task inspector, AML config, and diagnostics (0.9.50)

- Added modular native bindings in `include/native_gtasa_211311.h` and `include/native_task_inspector.h` / `src/native_task_inspector.cpp`, verified directly against `Karimov-Akbar/sa-coop-android` (`Peds.cpp`, `CopyPed.cpp`) and GTA SA's native `eTaskType` enum:
  - `CTaskManager::FindActiveTaskByType` (`_ZNK12CTaskManager20FindActiveTaskByTypeEi`) via `CPed::m_pIntelligence` (`+0x538`) + `0x08`
  - `CPedIntelligence::GetTaskUseGun` (`_ZNK16CPedIntelligence13GetTaskUseGunEv`)
  - `CPedIntelligence::ClearTasks` (`_ZN16CPedIntelligence10ClearTasksEbb`)
  - `CPed::m_nWeaponSkill` (`+0x8FC`) for LAPD1 mission-ped officers holding Colt .45 (native COP skill `3`), complementing the existing `CPed::GetWeaponSkill` hook for the local player.
- All 2.11.311 ARM64 field offsets are strictly guarded behind `#if defined(__aarch64__) || defined(AML64)`. ARMv7 builds continue to compile cleanly in CI while keeping gameplay and ARM64 offsets disabled at runtime.
- Convoy reassignment now checks live native enter-car tasks (`700`/`701`/`712`/`713`) and matching target vehicle (`+0x18`) before retrying `TASK_ENTER_CAR_AS_DRIVER`, preventing interruption of officers already walking to the assigned cruiser.
- Ride-along timeouts, convoy boarding timeouts, escort assignment-loss warnings, and optional periodic diagnostics now include compact live native task snapshots (`enter_drv`, `enter_pas`, `leave`, `combat`, `gun`, `driveby`, `player_data`).
- Added AML `ICFG` (`AMLConfig`) INI configuration (`net.potatosheesh.policeai.ini`, section `[PoliceAI]`) with safe native bounds clamping in `include/police_ai_config.h`:
  - `VoiceMode`: `say_script` (default, local native `CPed::SayScript(36000)`) or `mission_audio` (native slots 1–4 via `0x03CF`–`0x040D`, synchronized by SA:COOP `MissionSpeech.cpp`)
  - `BackupCooldownMs` (default `2500`, clamped `1000`–`60000`)
  - `BackupCruiseSpeed` (default `45.0`, clamped `10.0`–`100.0`)
  - `BackupDrivingStyle` / `EscortDrivingStyle` (default native style `2`, clamped `0`–`5`)
  - `AirSupportFollowRefreshMs` (default `8000`, clamped `2500`–`30000`)
  - `SyncBackupCopSkillByte` (default `true`)
  - `VerboseDiagnostics` (default `false`)
- **SWAT dispatch clarification:** Active SWAT backup uses the ground-based **Enforcer (model 427)** with four model-285 officers (`g_backupIsHelicopter = false`). The dormant `TrackNativeSwatRappellers` helper remains gated behind `if (g_backupIsHelicopter)` to preserve compatibility with existing PR #27 CI contract assertions.
