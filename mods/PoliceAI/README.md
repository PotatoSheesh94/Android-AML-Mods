## Police AI 0.9.166: maximum local player driving skill

- The local player receives GTA San Andreas' native `STAT_DRIVING_SKILL` value of 1000 (maximum).
- This is CJ's own land-vehicle driving skill, which improves the handling of cars and trucks through the game's existing player-driving logic.
- Only the local player's driving skill is changed. Bike, cycling, and flying skills remain untouched.
- The feature does not take control of the vehicle. Steering, acceleration, braking, and all driving inputs remain fully manual.
- The value is set through native `CStats::SetStatValue` after the local player becomes available. It is a normal player stat and can be retained by the game's save system.
- CI checks the exact stat index, maximum value, native symbol, and player-only application path.

## Police AI 0.9.165: professional police NPC driving and vehicle handling

- Keeps GTA's native `DRIVINGSTYLE_AVOID_CARS` style (2) so police drivers use the game's traffic-avoidance steering instead of being told to plough through traffic.
- Raises the normal emergency response cruise target to 42 while reducing the recovery speed to 20 when a cruiser is stalled. Escort vehicles retain their existing 55 maximum speed cap.
- Adds progressive corner-speed control for police response and escort drivers. Sharp turns are slowed earlier, and close parking or escort approaches are capped at 6 or 10 to prevent overshooting.
- Preserves existing pedestrian and vehicle detection, road-node routing, alternate-route recovery, and stop-if-blocked behavior. This is intended to make officers drive more like trained police drivers without making them recklessly aggressive.
- CI checks the native driving style, speed profile, cornering thresholds, and approach braking. Actual traffic behavior, steering, and collision avoidance still require in-game testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.162: automatic emergency siren tones and SA:COOP multiplayer synchronization

### Native emergency siren tone alternation
- When the local player drives a GTA service vehicle that supports a siren and turns the siren on, Police AI now alternates the game's own long/wail and short/yelp siren sounds.
- The native long tone plays first. The native short/yelp tone is selected for 1.1 seconds in each 5.2-second cycle, then the long tone resumes.
- This uses GTA's native `CVehicle::UsesSiren`, siren flag, vehicle horn counter, and `CAEVehicleAudioEntity` sound selection. It does not inject a replacement siren recording.
- Police AI hooks `CVehicle::ProcessSirenAndHorn` after GTA's per-frame input handling. GTA normally clears the horn counter each frame when the player is not pressing the horn, so the hook reasserts the counter only during the scheduled short-tone window. It preserves an actual horn input and lets the native audio entity switch back to the long tone automatically.
- Mr. Whoop is excluded from the fast/yelp tone because GTA's native audio logic excludes that model.
- The temporary horn-counter marker is cleared when the siren is switched off, the driver leaves, the vehicle changes, or Police AI unloads. A real horn input that replaces the marker is preserved.

### SA:COOP synchronization contract
- Target integration reference: [Karimov-Akbar/sa-coop-android](https://github.com/Karimov-Akbar/sa-coop-android) at pinned source revision [`4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8`](https://github.com/Karimov-Akbar/sa-coop-android/commit/4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8).
- **Player voice quotes:** Police AI uses native `CPed::Say` and `CPed::SayScript`. SA:COOP hooks `CAEPedSpeechAudioEntity::AddSayEvent` and `LoadAndPlaySpeech`, then sends the actual speech bank, sound ID, context, volume, and playback data through `G_PED_SPEECH`. This covers LAPD1 patrol, search, chase, and kill quotes, plus the backup request line.
- The old mission-audio fallback for the backup request has been removed. It could play only on the local client and bypass `G_PED_SPEECH`. If the native `CPed::SayScript` entry point is unavailable, the mod logs a warning and skips that line instead of playing unsynchronized audio.
- **Emergency siren tones:** SA:COOP's `G_PLAYER_DRIVER` packet includes vehicle state. Its `F_SIREN` flag carries the siren state and `F_HORN` carries the nonzero horn-counter state. The native game interprets that counter as the short/yelp siren tone while the siren flag is active, so the tone alternation is sent to other players through the existing protocol without changing SA:COOP's packet format.
- **Backup officers and vehicles:** SA:COOP's native pool scan announces locally created peds with `G_PED_CREATE` and mirrors their position, movement, animation, weapon, and aim state with `G_PED_SYNC`. Player-owned vehicles are mirrored through the vehicle state packets and `G_PLAYER_DRIVER`. Police AI keeps its game-thread update inside the original application tick so newly spawned backup entities are available to SA:COOP's scan in the same frame.
- AI decisions and task execution remain on the owning player's game. SA:COOP synchronizes the visible results and state of those NPCs rather than sending the internal GTA task objects as network tasks.
- The native siren reference is pinned to [gta-reversed](https://github.com/gta-reversed/gta-reversed/tree/7beed6d04dc4a113dcce06e096c1d432882896de), which documents the long and short siren samples and the horn-counter selection rule. The new CI contract test downloads the pinned SA:COOP and GTA reference sources and checks the speech, ped, vehicle, siren, and driver packet paths. A separate native siren-cycle unit test checks the exact tone boundaries.

Live confirmation still requires two players in SA:COOP on GTA SA Android 2.11.311. Test that both clients hear each LAPD1 quote, see and hear backup officers and vehicles, hear the long siren tone, hear the short/yelp switch, and hear it return to the long tone.

## Police AI 0.9.161: remove LAPD1 AFK idles and use native driving pose

- Completely removes the LAPD1 AFK idle animation controller. No random on-foot police idle tasks, stationary timers, AFK animation state, or AFK update calls remain.
- While LAPD1 is the vehicle driver, the selected weapon is temporarily switched to unarmed so GTA can use its normal driving and steering pose without the player holding a Micro SMG or another weapon.
- The previously selected weapon is restored after the player leaves the driver seat. The weapon is never removed from inventory.
- The weapon suppression is limited to the LAPD1 player while driving. Passenger behavior and other player models are unchanged.
- Preserves native vehicle animation processing and the existing engine shutdown behavior after the LAPD1 driver exits.
- CI checks that all AFK animation code is absent, driving weapon suppression and restoration are present, and both Android ABIs build successfully. In-game steering and weapon transitions still require testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.160: remove vehicle idle poses and add LAPD1 AFK police idles (superseded by 0.9.161)

- Completely removes the custom `CAR/Sit_relaxed` and `CAR/Tap_hand` vehicle idle animation controller, its animation state, and the `CVehicle::ProcessDrivingAnims` suppression hook. GTA's original vehicle and steering animations now run without Police AI replacing or suppressing them.
- Keeps the existing LAPD1 vehicle engine tracking and engine shutdown behavior when the player exits as the driver.
- Adds a separate on-foot AFK controller for LAPD1 model 280. After 3.5 seconds without meaningful movement, it randomly plays one of five original `COP_AMBIENT` animations: `Coplook_loop`, `Coplook_nod`, `Coplook_shake`, `Coplook_think`, or `Coplook_watch`.
- Each idle animation is a finite native GTA animation task. The controller waits a randomized interval before choosing another, and resets its stationary timer as soon as the player moves.
- The controller does not play while the player is in a vehicle, dead, fighting, or using a gun task. It does not clear the player's task queue to stop an idle animation. GTA's movement and higher-priority tasks can take over naturally.
- The task-layout safety check is enabled only on the verified Android 2.11.311 ARM64 target. The ARMv7 build remains compatible but does not issue these player idle tasks.
- CI checks removal of the vehicle animation hook and poses, the native police animation pool, stationary detection, combat-task protection, and both Android builds. Live animation transitions still require in-game verification with SA:COOP.

## Police AI 0.9.143: remove crash-prone 05F5 movement opcode

**0.9.143:** the user's native crash log recorded `signal=11`, a null fault address, and `script_opcode=0x5F5` inside `libGame.so`. Removed every Police AI invocation and task-record dependency on opcode 05F5. Adaptive follow and tactical repositioning now use opcode 05D3, which is already used by the mod's established GoTo helper. This is a targeted crash mitigation based on the captured opcode, not proof that every possible crash cause is eliminated. Validate on GTA SA Android 2.11.311 with SA:COOP before treating it as confirmed fixed.

## Police AI 0.9.143: backup officers resume movement after combat

**0.9.143:** when the hostile scan finds no active attacker, eligible on-foot backup officers immediately resume their normal adaptive follow behavior during the existing 10-second threat-free security window. The quiet period remains intact, so newly appearing attackers are still detected and can retake the squad with defensive tasks. This prevents officers from standing idle after their shooting task ends while the security scan is still running. Added regression coverage for the quiet-period follow decision. In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.143: task retries respect actual task timeouts

**0.9.143:** corrected the scripted-task duplicate guard so it uses the configured opcode retry interval exactly instead of doubling it for identical commands. Passenger-entry commands can now retry at their 12-second task interval rather than being blocked for 24 seconds. Driver-entry retries use their 10-second interval, and vehicle-exit retries are no longer extended from 3 seconds to 6 seconds by the guard. Added regression tests for the exact retry boundaries. This is a source-level scheduling fix. Live in-game verification is still required on GTA SA Android 2.11.311 with SA:COOP.

**0.9.138:** ground backup now arrives within about 9 m of a player on foot (14 m in a vehicle), slows down on the approach instead of stopping dead, and the exit rule no longer acts on a vehicle that is still driving. The motorcycle aims closer and dismounts within 10 m, or after being stopped nearby for 5 seconds. Not yet tested in game.

## Police AI 0.9.137: fix the exit check that blocked every living officer

**0.9.137:** the guard before each leave-car order used the "is this ped dead" opcode (0118) as if it were "is this ped in a car" (00DF), so no living officer was ever ordered out through it. The log now also reports the real mod version. Not yet tested in game.

## Police AI 0.9.136: one stuck officer no longer freezes the team

**0.9.136:** follow, guard, hold and protect orders now continue for officers on foot while another officer is still seated in the response vehicle. The exit rule also applies when a remote squad owner is away but the local player is on foot nearby, and shows an on-screen message with the version when it orders an officer out. Not yet tested in game.

## Police AI 0.9.135: every ground backup gets out near a player on foot

**0.9.135:** whichever way an officer ended up in a vehicle, if the protected player is on foot within 40 metres for 3 seconds the officer is ordered out, and placed beside the vehicle if the order does not work. Helicopters and boats are excluded. Not yet tested in game.

## Police AI 0.9.134: retry blocked orders, guaranteed vehicle exit

**0.9.134:** an identical drive or exit order is no longer blocked forever while GTA keeps an old task record. Any backup officer still seated 3 seconds after an exit request is placed beside the vehicle on the next retry (not in water). The motorcycle officer uses the same exit path. Not yet tested in game.

## Police AI 0.9.133: crews get out again, Maverick fires at close threats

**0.9.133:** after arrival the response driver's road task is cleared and the vehicle is braked, and officers start exiting after 1.5 seconds even if GTA never reports the vehicle as stopped. The Maverick no longer holds fire just because an attacker is within 6 m of a player on foot; it holds fire only when a protected player is on the bullet path. Not yet tested in game.

## Police AI 0.9.132: stop backup cruisers beside the player's vehicle

**0.9.132:** ground backup arrival now measures the final approach against the actual player vehicle center when the player is seated, rather than the ped's offset seat position. A cruiser can complete its response within 20 metres of the player's vehicle. The existing 12-metre on-foot arrival radius remains unchanged. This prevents GTA's native road-node driving task from continuing to circle an awkward final road-node coordinate when the cruiser is already close to the player. Arrival still runs the normal stop, siren-off, and officer disembark or transport-choice sequence.

Regression tests cover the separate on-foot and vehicle arrival radii. CI checks that the player vehicle's coordinates are used for the vehicle case. Live in-game testing on GTA SA Android 2.11.311 with SA:COOP is still required to confirm the cruiser stops reliably in different road layouts.

## Police AI 0.9.131: staged cruiser disembarkation and LSPD interior ceasefire

**0.9.131:** cruiser backup exits now use three distinct native task stages: `TASK_LEAVE_CAR` (`05CD`), `TASK_LEAVE_CAR_IMMEDIATELY` (`0622`), then `TASK_LEAVE_ANY_CAR` (`0633`) if the officer remains seated. Retries now wait 3.2 seconds to respect the mod's three-second duplicate-task suppression window. The previous coordinate-warp fallback has been removed because moving a seated ped's coordinates is not proof that the ped exited the vehicle. Exact ped and vehicle identity checks remain in place, and officers adopted into the player's ride are excluded.

When the player is inside an interior, nearby ambient COP pedestrians in the same area are periodically reset after the original game tick. Police AI clears their direct hostile task queues, restores GTA's default decision maker, and applies a per-ped Respect relationship toward PLAYER1. Managed Police AI officers are excluded. This specifically addresses scripted police-station hostility that wanted-level suppression alone cannot cancel.

CI now checks all three exit stages, the duplicate-task retry interval, removal of the coordinate warp, and the interior ceasefire boundaries. These are source and compile checks, not proof of live in-game behavior. Test on GTA SA Android 2.11.311 with SA:COOP before treating either issue as confirmed fixed.

## Police AI 0.9.130: ambient patrol recovery and cruiser disembarkation

**0.9.130:** ambient police officers are tracked when they receive a defensive response. When no confirmed attacker remains, officers who have dismounted or fought on foot have their temporary combat task cleared and GTA's native default decision maker restored. Officers still completing a vehicle exit are allowed to finish dismounting before patrol AI is restored.

The first cruiser exit implementation used the normal vehicle-specific exit task and then the immediate-exit fallback. User testing showed that this was not sufficient. Version 0.9.131 adds a separate native leave-any-car escalation and aligns retries with the duplicate-task guard.

CI source contracts cover patrol restoration and the cruiser exit task path. Live in-game verification remains required on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.129: permanent never-wanted mode and police non-hostility

**0.9.129:** the local player is now permanently protected from wanted stars. After the original game tick, Police AI reapplies GTA's native `SET_MAX_WANTED_LEVEL_TO 0` (`01F0`), `SET_PLAYER_IGNORED_BY_COPS 1` (`01F7`), minimum wanted level zero (`010E`), and clears the current wanted level (`0110`). This is independent of the Police AI backup controller and applies indoors and outdoors, including police-station garages and interiors. It prevents normal crime-based wanted levels and asks GTA police to ignore the player. This deliberately suppresses wanted-level mechanics even in missions that normally use them. CI verifies the opcode contract. Live in-game verification is still required on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.128: forced cruiser crew disembarkation fallback

**0.9.128:** fixed the missing fallback when cruiser passengers remain seated after the normal vehicle-specific `TASK_LEAVE_CAR` request. The crew first receives the normal door-exit task. If an officer is still in the response vehicle after the 4.5-second retry window, the mod escalates that officer to GTA's native `TASK_LEAVE_CAR_IMMEDIATELY` command (opcode `0622`). The mod continues checking actual seat occupancy and retries while the officer remains in the assigned response vehicle. The immediate-exit command is not used for officers who have already left or for passengers adopted into the player's ride. Automated regression checks cover the escalation policy and command contract. In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP.

### 0.9.128 CI verification

- Workflow #1872 passed all 7 jobs, including cruiser disembarkation policy/source-contract tests and Police AI ARM64 and ARMv7 builds: https://github.com/PotatoSheesh94/Android-AML-Mods/actions/runs/52044527768.
- Police AI ARM64 and ARMv7 artifacts were generated successfully. CI verifies compilation and the command contract, but live in-game disembarkation still needs confirmation.

## Police AI 0.9.124: arrival and multiplayer squad fixes

**0.9.124:** playing as LAPD1 now uses the normal player walk and run animations, to stop the snap when starting to move.

**0.9.123:** crash fix for damage from vehicles or objects while the officer damage protection is active.

**0.9.122:** officers still seated 4 seconds after arrival are placed outside; following officers ring their player; an officer with a protected player in the line of fire stops and sidesteps; officer damage to protected players is ignored on devices running the mod (arm64).

**0.9.121:** following officers no longer jump onto a player when a movement order times out; they run there and stop beside the player.

**0.9.120:** backup officers hurt by a local or remote player drop any attack on them and re-check shortly after.

**0.9.119:** in SA:COOP, backup now also responds to NPCs aiming a gun toward, or brawling beside, a remote player.

**0.9.118 driving:** escorts and response cruisers ignore cars outside their lane, flow with traffic ahead, creep so they can steer around a long blockage, brake for sharp turns and refresh the follow route sooner while you move.

- A dispatched crew still driving in is no longer ordered out by remote-player squad logic.
- Backup also arrives when it is beside the player or stopped nearby; stuck officers are placed beside the cruiser.
- A crew with remote-player officers gets out instead of escorting the local player.
- Officer self-defence keeps other players' protection assignments.

## Police AI 0.9.116: SA:COOP-safe native CPR target ownership

- Fixed a multiplayer CPR selection problem where the pool scan could treat another player's mirrored pedestrian or a script-owned mission pedestrian as a locally controllable corpse.
- SA:COOP's public Android source explains that each networked pedestrian has one owner and other games keep a local copy. Its Peds.cpp creates mirror copies with CREATE_CHAR, and its Peds.h documents MirrorHandles, NetIdOf, and OwnedByUs. The ownership functions are private to libcoop.so and are not exported as a stable AML API, so Police AI does not call or link against hidden SA:COOP internals.
- Instead, the CPR scan uses the exact 2.11.311 CPed::m_nCreatedBy field at offset 0x548, corroborated by SA:COOP's source. It only gives native CPR tasks to game-created ambient pedestrians (PED_GAME, value 1). Script-created or mirrored peds (PED_MISSION, value 2) are skipped because their AI/task ownership is not local to this mod. Managed Police AI backup officers remain eligible through a temporary creator-type change, and the original value is restored exactly.
- The failure log now distinguishes dead peds in range, rejected script/mirror peds, and locally eligible candidates. The on-screen message now says "No eligible locally controlled dead NPC is within 3 metres" when no safe target exists.
- Added isolated ownership-policy regression tests and CI source-contract checks.
- References: https://github.com/Karimov-Akbar/sa-coop-android/blob/4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8/src/android/entities/ped/Peds.h and https://github.com/Karimov-Akbar/sa-coop-android/blob/4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8/src/android/entities/ped/Peds.cpp.
- In-game multiplayer testing is still required to confirm that local ambient corpses are selected correctly and mirrored corpses are ignored.

## Police AI 0.9.115: distant backup recovery and separated teleport landings

- Increased the shared backup recovery threshold from 150 to 250 metres. Officers now have much more time to catch up naturally before recovery is considered.
- Increased the per-squad recovery cooldown from 8 to 30 seconds to prevent repeated warps while an officer is still far away.
- Recovery now reserves the live positions of all squad officers, not only officers already inside the landing ring. This prevents a teleported officer from being placed on top of a teammate who is still approaching.
- Outdoor landing positions are 14 to 28 metres from the assigned player with at least 10 metres between squad members. Interior landing positions are 5 to 12 metres away with at least 6 metres between squad members.
- If GTA cannot find a valid separated landing position, that officer is left where they are rather than being teleported into an occupied position.
- Updated regression tests and CI source contracts for the higher threshold, cooldown, and spacing.
- In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP to confirm the road-node availability and actual ped collision spacing.

## Police AI 0.9.114: ambient patrol police defend attacked players

- Nearby world-spawned police officers now respond when GTA confirms an NPC damaged a protected player or the verified ARM64 task reader confirms an NPC is actively targeting them.
- The response is independent of spawned Police AI backup squads. It includes ambient COP ped types such as regular foot patrol officers and the model 284 motorcycle officer when present in the world.
- Eligible patrol officers must be alive, in the same interior/area, within 70 metres of the attacked player, and within 90 metres of the confirmed hostile. Nearby unrelated NPCs do not trigger a response.
- Patrol officers already in a police vehicle or on a motorcycle receive GTA's native leave-vehicle task first. Once on foot, they receive the bounded native defensive shooting task against the confirmed attacker.
- Response scans are throttled and shooting tasks are refreshed at the existing defensive-task interval. Managed Police AI backup officers remain handled by their separate squad logic.
- Added CI source-contract checks for ambient COP filtering, attack confirmation, local response range, dismount, and defensive task issuance.
- In-game behavior still requires testing on GTA SA Android 2.11.311 with SA:COOP. On ARMv7, the response relies on native damage attribution because the verified task-target reader is ARM64-only.

## Police AI 0.9.113: nearest-first CPR registration and reliable backup disembarkation

- CPR now gathers eligible dead pedestrians first, sorts them by actual ped distance, and asks GTA's native accident manager to register candidates nearest-first. It no longer registers every nearby corpse in pool order, which could consume the 16 native accident slots before the closest victim was checked.
- Each candidate is accepted only when GTA exposes a matching, unhealed, unreserved native accident record for that exact ped. If GTA cannot register a candidate, the scan tries the next-nearest eligible body.
- Backup arrival exit tasks are now retried every 4.5 seconds for officers that are still physically inside the response vehicle. An accepted task is no longer treated as proof that the officer actually disembarked.
- Added CI source-contract checks for nearest-first registration and the retry lifecycle. Runtime CPR and disembark animations still require testing in GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.111: repeatable native CPR accident records

- Fixed a CPR lifecycle bug where successful treatment left GTA's native accident record marked as reserved. The same pedestrian can now be reported and selected again if it dies after being revived.
- The reservation is released only when the stored accident record still points to the exact target ped, avoiding writes through a stale or recycled record.
- Kept the existing 3-metre range and native GTA CPR task. Managed backup officers remain excluded pending a separate verified mission-ped-compatible registration path.

## Police AI 0.9.110: more reliable nearby NPC CPR selection

- Increased the native CPR candidate search and treatment-distance limit from 1 metre to 3 metres. This accounts for the gap between the visible ragdoll and the ped's stored position, which could cause a body beside CJ to be rejected.
- Kept the same-area, dead-ped, non-player, non-managed-officer, and on-foot eligibility checks. CPR still uses GTA's native accident manager and treatment task rather than faking a health change.
- Added policy regression coverage for bodies within the expanded radius and rejection beyond it. ARM64 and ARMv7 builds and repository validation are pending.

## Police AI 0.9.109: remote-player defense against hostile GTA police

- Shared remote-player protection now scans original GTA police peds separately from ordinary criminal threats. A cop is eligible only while its live native combat task is actively targeting the assigned remote player.
- The controller retains and revalidates that narrow police threat exception when assigning GTA's native bounded shooting task. Generic police nearby, police merely pursuing another player, and managed backup officers are not treated as hostile targets.
- When the police threat clears or leaves the player's response area, the squad returns to its assigned player-follow behavior.
- Added CI source-contract checks for police-only target eligibility, active target-task validation, and exclusions for SA:COOP player copies and managed backup.
- ARM64 and ARMv7 builds plus all repository validation jobs passed. Actual multiplayer combat behavior still requires in-game testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.108: combined LAPD and motorcycle dispatch, Predator blip

- A standard Call Backup request now schedules the LAPD cruiser and Motor Division HPV-1000 together. The motorcycle no longer waits for the primary cruiser response to finish. It waits for the newly requested LAPD cruiser to spawn, then creates the bike on a nearby road node approximately 22 to 38 metres from that cruiser.
- The motorcycle companion is paired only with a precinct LAPD/SFPD/LVPD cruiser. It is not incorrectly attached to a Coast Guard Predator or rural Sheriff Ranger dispatch.
- Coast Guard Predator boats now receive their own local radar blip through the vehicle-blip path. The blip is removed when the managed boat is no longer active.
- Sheriff model 283 and Motor Division model 284 remain included in the managed officer blip scan, alongside the other police backup models.
- Added regression coverage for Sheriff, Motor Division, and Predator blip eligibility, plus CI checks for concurrent cruiser/bike dispatch and nearby motorcycle placement.
- Live radar visibility and simultaneous vehicle arrival still require in-game testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.107: regional backup radar blips and Coast Guard disembarkation

- SFPD (model 281), LVPD (282), County Sheriff (283), and Motor Division (284) backup officers now receive the same local radar blips as the other managed backup units. Blips are removed when the tracked officer is no longer valid and are recreated by the normal scan.
- Coast Guard Predator navigation now approaches a closer water-side point at a reduced cruise speed and uses horizontal distance checks to avoid Z-height differences causing missed arrival detection.
- The Predator no longer abandons the response just because the player is standing on shore. It searches for nearby valid water, holds position if none is currently available, and stops once it reaches the arrival radius.
- After stopping, the existing guarded native leave-any-car task is issued to each crew member. The controller confirms that the crew has left before retiring the empty boat, and preserves the boat if an external occupant has entered it.
- Added a regression test for every managed backup officer blip model and CI source-contract checks for Predator stopping, shoreline approach, and crew disembarkation.
- Live radar visibility, boat pathing, and exit animations still require in-game testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.104: persistent separated Motor Division escort

- The Motor Division waits for the main patrol response to finish spawning, then selects a different GTA road node at least 22 metres from the primary backup vehicle.
- The HPV-1000 and its rider now use a dedicated escort controller instead of the cruiser convoy lifecycle. The motorcycle remains assigned while the player is on foot or in a vehicle and stops near the player without being retired by cruiser disembark cleanup.
- The dedicated controller follows road nodes and never uses cruiser passenger or parking cleanup logic.
- Added regression coverage for minimum motorcycle spawn separation and follow stop distance.

## Police AI 0.9.103: unified LAPD and Motor Division dispatch

- The existing CALL BACKUP button now requests the regular regional response and a Motor Division officer together. The normal unit still follows the current city, rural, or water dispatch rules.
- The Motor Division officer uses the original LAPDM1 pedestrian model (284), including its black leather motorcycle uniform and helmet, and rides an HPV-1000 (523).
- The motorcycle request shares the CALL BACKUP dispatch acceptance and cooldown. It does not require a second button press or a second phone-call animation.
- Removed the separate POLICE BIKE BACKUP overlay button. Existing saved positions for the other controls and the EDIT BUTTONS slot are preserved.
- The motor officer is included in the managed LAPD officer checks and retains the native COP Colt .45 skill.
- Host-side tests and CI source contracts verify model 284, HPV-1000 model 523, and the unified dispatch wiring. Live motorcycle riding, traffic behavior, and SA:COOP synchronization still require in-game testing on GTA SA Android 2.11.311.

## Police AI 0.9.102: rural Sheriff and Coast Guard dispatch

- Standard LAPD CALL BACKUP now checks the player's water state and native GTA city classification before choosing a response.
- In rural countryside and desert areas, it dispatches four County Sheriff deputies using the County Sheriff skin (model 283) and the Ranger patrol vehicle (model 599).
- When the player is swimming or aboard a boat, Coast Guard backup takes priority. It dispatches a two-officer crew in a Predator police boat (model 430).
- GTA San Andreas has no separate dedicated Coast Guard pedestrian model. The Predator crew therefore uses the local police skin for the nearest city, or the County Sheriff skin in countryside waters, while the Predator identifies the response as Coast Guard.
- Predator boats spawn only at coordinates where GTA reports a valid water surface. The native boat navigation commands steer the Predator toward the player's water position. If no safe water spawn is available, the dispatch waits instead of creating a boat on land.
- Rural Sheriff and Coast Guard response selection is covered by host-side policy tests. Live water routing, shoreline spawn placement, Ranger driving, and SA:COOP synchronization still require in-game testing on GTA SA Android 2.11.311.

## Police AI 0.9.102: four-officer LAPD backup and motorcycle unit

- Standard CALL BACKUP now requests four regional police officers, filling the patrol cruiser's driver and passenger seats when all seats are available. Existing patrol cruisers are adopted only when they already contain three or four police officers, so a smaller patrol cannot silently reduce the backup detail.
- Standard CALL BACKUP now selects the precinct appearance from GTA's native city lookup. Los Santos uses LAPD1 and Police LS, San Fierro uses SFPD and Police SF, and Las Venturas uses LVPD and Police LV. On-foot fallback and motorcycle backup use the matching local officer skin too.
- LAPD officers use GTA's native COP Colt .45 weapon skill after the COLT45 animation block loads, allowing the original `colt_cop` aiming and firing associations to play during native shooting tasks.
- Added a separate POLICE BIKE BACKUP control that creates an LAPD1 officer on an HPV-1000 (model 523). The motorcycle is registered with the existing native road-follow convoy controller and retains the LAPD Colt .45 loadout.
- Motorcycle spawning waits for streamed models, a safe road spawn, and free vehicle and pedestrian pool capacity. Failed creation cleans up the partially created entities.
- Added regression coverage for the four-officer LAPD request and corrected the Maverick departure test that had contradictory on-screen assertions.
- Live motorcycle handling, traffic behavior, and SA:COOP synchronization still require in-game testing on GTA SA Android 2.11.311.

## Police AI 0.9.99: dramatic Maverick dismissal

- On dismissal, the Maverick now climbs while flying outward on a longer 1,200-unit departure waypoint, rather than flying nearly level at a slow pace.
- GTA's native helicopter waypoint task and flight-speed controls remain responsible for the flight path.
- The controller keeps the helicopter and pilot alive until the aircraft has cleared the departure area, is at least 500 units from the player, and is no longer on the player's screen.
- The former unconditional 60-second despawn is removed. If departure takes longer, the controller keeps the helicopter and reissues its outbound waypoint rather than making it vanish while visible.
- Added host-side tests proving that distance alone or a timeout cannot finish the cinematic departure while the helicopter remains on-screen.
- Live in-game camera, flight-path, obstacle, and SA:COOP testing is still required.

## Police AI 0.9.98: intelligent Maverick player following

- Maverick uses a wider native follow orbit around players in vehicles than players on foot, reducing crowding around moving cars and nearby structures.
- Added bounded follow recovery. If the helicopter falls far behind or the player travels a long distance while the follow task is stale, the controller reissues GTA's native entity-follow task after a cooldown.
- The helicopter continues tracking the live player ped and current vehicle. No fixed waypoint chasing or per-frame task spam is introduced.
- Added host-side policy tests for follow radius selection, recovery distance, movement threshold, and cooldown.
- Live GTA SA Android 2.11.311 and SA:COOP flight testing remains necessary to validate real flight paths, obstacle avoidance, and multiplayer behavior.

## Police AI 0.9.97: intelligent Maverick air support

- Improved Maverick target acquisition. It checks confirmed attackers against the player and living managed backup officers, including GTA vehicle-damage attribution when a car hits an on-foot victim.
- The helicopter passes the attacker's current vehicle handle into its native police-helicopter chase task, allowing GTA to pursue the actual hostile vehicle.
- Manual helicopter gunfire uses the same confirmed-threat acquisition path and keeps a minimum safe distance from the protected player.
- Added regression tests for vehicle-target resolution and bounded air-support scan, engagement, refresh, and firing intervals.
- Random pedestrians and protected players remain invalid targets. No APK, launcher, or SA:COOP source changes are included. Live GTA SA Android 2.11.311 testing remains necessary.

## Police AI 0.9.96: coordinated multi-target combat

- Defensive combat now builds a board of up to four distinct nearby hostile NPCs for each protected player or attacked backup officer. Targets must pass the existing hostile, active-task, damage-attribution, ped-handle, interior, and player/friendly safety checks.
- Officers are distributed across the target board in stable squad order. When there are more officers than hostiles, multiple officers reinforce each target evenly. When several enemies are shooting at the team, the squad can engage several of them at the same time instead of concentrating every officer on one suspect.
- Each target is revalidated during combat. Dead, streamed-out, stale, or no-longer-hostile targets are removed and replaced with another eligible threat. Targets already reserved by another connected player's squad are not double-claimed during selection.
- The response continues using GTA's bounded native TASK_SHOOT_AT_CHAR task and the existing agency weapons. This does not change LAPD, SWAT, FBI, or military loadouts, and it does not enable indiscriminate attacks on nearby NPCs.
- Added regression tests for stable, balanced officer-to-target distribution. CI validates ARM64, ARMv7, and host-side policy logic. Live GTA SA Android 2.11.311 and SA:COOP firefight testing is still required.

## Police AI 0.9.95: threat-aware combat target selection

- Defensive target selection now scores threats instead of always choosing the closest eligible NPC. Active gunfire, active fighting/aiming at a protected player, confirmed damage, firearm class, hostile vehicle occupants, and distance all contribute to the score.
- An NPC actively targeting a player can be selected before damage lands. Confirmed damage remains a strong priority, and local/remote SA:COOP players, police, managed backup, and protected story characters remain excluded.
- Shared multiplayer protection now passes already-claimed target handles into the primary attacker scan, allowing a squad to select the next best unclaimed threat instead of discarding the entire response when its first choice is already assigned to another player.
- The same threat score is used for the native task-target fallback. This prioritizes active gun threats and hostile vehicle occupants while retaining distance as a tie-breaker.
- Added regression tests for weapon classification and threat score ordering. Agency loadouts, passenger drive-by weapon preservation, bounded native shooting tasks, and player-friendly relationship protections are unchanged.
- Requires live GTA SA Android 2.11.311 and SA:COOP combat testing. CI validates both ABIs and the policy logic, but cannot verify tactical behaviour in live gameplay.

## Police AI 0.9.94: intelligent on-foot squad following

- Running and sprinting follow orders use the established 05D3 coordinate movement task. The 05F5 task was removed after a user crash log captured a native SIGSEGV while executing opcode 0x05F5.
- Officers continue to adapt their gait to the assigned player's live movement speed and catch-up distance. The path destination is refreshed when the player moves far enough or the task reaches its refresh interval, so officers can follow when the player changes direction or moves onto another street.
- Walking retains GTA's native walk-alongside task. Both local and SA:COOP remote-player squads use the same adaptive follow controller, with the existing live-ped, health, vehicle, and interior-area checks preserved.
- Added progress monitoring. If an officer remains more than 8 metres from the player and makes less than 1.25 metres of progress across repeated samples, the native path task is refreshed after 4.5 seconds rather than allowing the officer to remain stuck indefinitely.
- Added regression tests for the blocked-path recovery thresholds and CI source checks for the native path task and task-record throttling.
- Requires live GTA SA Android 2.11.311 and SA:COOP testing. GTA's pedestrian path network can still fail where no connected pedestrian route exists or where dynamic objects block the route.

## Police AI 0.9.93: adaptive off-route escort following

- Escort convoy cruisers use validated GTA car-path nodes for longer approaches, but can approach nearby formation points directly over same-level open ground.
- If the player is on a different street, has turned around, or is following a road away from the original formation slot, the convoy searches a wider area around the player's current position for a better road approach instead of requiring a node within 22 metres of the slot.
- Wider-area route selection searches around the player up to a 70-metre node offset. If an approach stalls, convoy recovery searches up to an 88-metre offset for a different road node before holding.
- Native GTA car-driving tasks still calculate the route between road targets. This lets escorts take connected alternate streets and catch up when the player changes direction, without issuing arbitrary long-distance straight-line destinations through buildings.
- Close-range direct approaches retain progress monitoring and fall back to alternate road nodes when blocked. Parking and long-distance dispatch remain road-node based. Remote-player-owned vehicles remain untouched.
- Added regression checks for direct-target bounds, stall recovery, and wider-area road-search limits.
- Requires live GTA SA Android 2.11.311 and SA:COOP testing, especially when the player drives the wrong way, changes streets, turns around, uses alleys, or moves through open lots.
## Police AI 0.9.80: defensive combat and LAPD1 speech repair

- Replaced the passive default-decision-maker fallback in confirmed defensive responses with GTA's native TASK_SHOOT_AT_CHAR opcode 0x0634. The previously crash-associated complex TASK_KILL_CHAR_ON_FOOT opcode 0x05E2 remains disabled.
- Defensive shooting tasks run for 10 seconds and refresh after 8 seconds. This prevents officers from standing idle after a confirmed attack while avoiding a task command every game tick.
- Shared squads retain the actual damage victim, whether that was the protected player or one of their backup officers. They preserve the original damage attribution and keep a confirmed attacker active for a bounded 15-second window, rather than clearing the evidence before the squad can respond. Attacker handles are revalidated against the assigned player's area before issuing the task.
- LAPD1 speech contexts now pass native overrideSilence=true and forceAudible=true, matching the flags used by the known-working native Officer in need of backup line. Native voice contexts and SA:COOP PedSpeech synchronization are preserved.
- Added regression coverage for defensive task refresh timing and CI source checks for the new native task and speech flags.
- This build is CI-validated but still requires in-game testing for shooting behavior, crash stability, and two-player voice synchronization. CI success is not a substitute for runtime testing.

## Police AI 0.9.83: proactive passenger defense

- Passenger backup officers now respond to both GTA-confirmed attackers and ARM64 NPCs whose verified native melee, firearm, or gang-driveby tasks are already targeting their assigned protected player. The task-target scan is read-only and uses the Android 2.11.311 native accessors and task layouts documented in 0.9.81.
- This applies to local and streamed SA:COOP remote players. The protected player can occupy any seat in the vehicle. Officers already riding in that same vehicle remain passengers and use GTA's native `TASK_DRIVE_BY` task with the existing Micro SMG loadout. Officers never take the driver seat.
- Passenger defense can begin while the vehicle is stopped or reversing. A target occupying the same vehicle is rejected to avoid ordering officers to fire inside the protected player's car.
- ARMv7 keeps the damage-confirmed response because the read-only task layouts are verified only for ARM64.
- SA:COOP does not replicate complete pedestrian task trees. A client can proactively detect threats against a remote player only when that NPC's native task is present in that client's local simulation. Guaranteed cross-owner remote threat alerts would require a SA:COOP network event relay, which is outside this AML-only change.
- Important limitation: a red radar blip by itself is not treated as proof of hostility. A verified read-only relationship or mission-blip reader for this exact Android 2.11.311 target is still unavailable. The new proactive path engages NPCs that are actually aiming at or attacking the protected player, rather than risking friendly-fire against neutral or mission-friendly NPCs.
- CI tests cover passenger-seat eligibility and the preemptive threat path. Device testing is still required for drive-by accuracy, SA:COOP replication, and crash stability.

## Police AI 0.9.81: remote-player protection and permanent wanted suppression

- Shared protection now detects an NPC that is actively aiming at a protected local or remote player, without waiting for damage attribution. This matters because SA:COOP applies damage on the owning client and does not replicate the full AI task tree. The ARM64-only read-only scan uses `CPedIntelligence::GetTaskFighting`, `GetTaskUseGun`, and the task manager. It checks the melee target at `CTaskSimpleFight +0x20`, the gun target/aim-point at `CTaskSimpleUseGun +0x28/+0x30`, and the gang-driveby target/aim-point at `CTaskSimpleGangDriveBy +0x48/+0x50`. These layouts are cross-checked against the Android 2.11.311 SA:COOP source, including its `CTaskSimpleFight` combo-field offsets at `+0x38/+0x39`. The mod logs whether all three native readers resolved successfully. ARMv7 retains the existing damage-confirmed path.
- Active melee, gun, and gang-driveby tasks targeting any protected player are treated as a safety violation. The officer's task is cleared and the officer is ordered to regroup with its assigned player. When a protected player or their tracked vehicle damages an officer, the damage attribution is cleared and the officer is explicitly returned to escort behavior instead of restoring the default decision maker and risking another retaliation.
- Final attack-target validation continues to reject local and remote player peds, including skin-changed SA:COOP copies. Player peds and player-driven vehicles are never valid Police AI suspects.
- The local player's minimum wanted level is set to zero and the current wanted level is cleared on every post-game application tick, including while missions are running. This occurs before SA:COOP's next on-foot or in-vehicle player-state synchronization. Wanted-level-based SWAT dispatch will therefore not trigger.
- The wanted policy is always active even when the Police AI overlay is stopped. It applies to local player slot 0 on the client running this mod. Other players need the same mod on their own clients for their own wanted levels to remain zero.
- This is build-validated source behavior, not yet a substitute for in-game two-player verification. Test remote-player gunfire, NPC drive-bys, accidental player-on-officer collisions, and mission wanted-level scripts.

### Reference repositories used

- [GTA Android 2.11.311 integration reference at pinned revision](https://github.com/sampzone/GTA_2.11.311/tree/bcdb741cc0ff3bdd5d90fac58d005a11c94df7d0). Used for target-build integration context only. It is not treated as a full Rockstar gameplay decompilation.
- [Android Mod Loader](https://github.com/AndroidModLoader/AndroidModLoader). Used for AML lifecycle, hooks, mod API, and template conventions.
- [SA:COOP Android](https://github.com/Karimov-Akbar/sa-coop-android). Used for player-copy identity, player-skin speech initialization, native PedSpeech synchronization, and multiplayer ownership.
- [GTA reverse-engineering speech context definitions](https://github.com/gta-reversed/gta-reversed/tree/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio). Used only for speech-context semantics. No PC executable addresses or layouts are copied into the Android mod.

## Police AI 0.9.78: LAPD1 voice and SA:COOP compatibility

- Audited against the current `Karimov-Akbar/sa-coop-android` source and release `v0.3.6.1`, targeting GTA SA Android `2.11.311` ARM64.
- Remote player copies are identified by both PLAYER2 ped type 1 and SA:COOP's verified `CPed::m_pPlayerData` pointer at `+0x540`. The roster does not filter by interior area, so streamed remote players in other areas remain eligible for independent squad assignment.
- Each connected player keeps an independent backup squad. A missing remote copy gets a 10-second grace period for short network/streaming gaps. After that, the stale squad is removed and its surviving officers are fairly redistributed to players still connected.
- Mirrored LAPD1, SWAT, FBI, and military backup models are excluded from local hostile-ped, vehicle-driver retaliation, and LAPD1 voice/kill scans. This prevents another client's synchronized officers from being mistaken for ordinary hostile pedestrians.
- SWAT rappeller discovery now requires a newly-created SWAT ped to be inside this deployment's helicopter/player bounds, in the same area, and playing the original `abseil` animation. Remote player copies and pre-existing SWAT peds are excluded.
- The 0.9.77 compatibility audit initially removed the earlier zero-wanted override to preserve SA:COOP wanted-state synchronization. Police AI 0.9.81 deliberately restores a local zero-wanted policy, clearing the wanted level before SA:COOP synchronizes it.
- Added monitoring and duplicate-command suppression for GTA's 128-entry scripted task-record table. Repeated active tasks are not reissued every game tick, reducing task-record pressure that can affect SA:COOP's own remote-ped tasks.
- Police AI-created mission peds and vehicles continue to use SA:COOP's existing entity replication. The creator client simulates their AI. Other clients receive position, movement, health, weapon, animation, vehicle, and seat-state snapshots. SA:COOP mirrors Police AI's type-27 officers as ordinary remote ped copies, not as a second locally-running cop AI. The complete GTA task tree is not transmitted, so this is owner-authoritative AI with synchronized entity state, not deterministic multi-client AI.
- Police AI's game-tick hook runs inside SA:COOP's saved original tick call, before SA:COOP runs its network, vehicle, and ped update passes. Its newly created peds and vehicles can therefore be picked up by the same frame's entity scan. The mod calls `ProcessOneCommand` outside `CRunningScript::Process`, so SA:COOP does not classify these entities as objects held by the currently running mission script.
- No SA:COOP protocol fields, APK code, or launcher code are changed.
- Source revision audited: [SA:COOP main at `4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8`](https://github.com/Karimov-Akbar/sa-coop-android/commit/4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8), with release `v0.3.6.1`.

### Synchronization matrix

| Police AI state | SA:COOP behavior |
|---|---|
| Backup pedestrians | Replicated as owned ped entities within SA:COOP's sharing range |
| Ped position, movement, health, armour, weapon, animation, and vehicle seat | Replicated as ped-state snapshots |
| Backup cars and helicopters | Replicated as vehicle entities |
| Sirens, lights, horn, helicopter searchlight, and occupants | Included in vehicle/occupant state synchronization |
| Wanted level | Included in on-foot and in-vehicle player state, but Police AI forces the local player's value to zero before synchronization |
| AI decision maker and complete task tree | Not replicated. The creating client simulates the AI and other clients see its resulting state |
| Backup officer blips | Local in free roam. SA:COOP's host story-blip sender can relay eligible blips only during supported host activities |
| Voice | Native LAPD1 player speech can be relayed by SA:COOP PedSpeech through G_PED_SPEECH when its hooks are active |
| Overlay buttons and mode selection | Local to the client that presses them |
| Squad/task ownership after the creator disconnects | Not transferred by Police AI. SA:COOP may adopt or remove the entities, but not this mod's private controller |

### Multiplayer requirements and known limits

- A client that creates backup officers owns their AI simulation. Those officers are replicated by SA:COOP to other clients when within its entity-sharing range. Other clients do not need a second copy of the same officer or a custom Police AI network protocol to see that squad.
- If every player should independently request and generate their own backup squads, every participating client should install the same Police AI build. Overlay actions and wanted-level dispatch are local to the client that runs them.
- SA:COOP's mission-audio receiver accepts mission-audio packets from the host. Native speech is a separate PedSpeech system. It intercepts AddSayEvent and LoadAndPlaySpeech, then sends G_PED_SPEECH for locally owned player and ped speakers over the reliable channel. Native LAPD1 contexts should use this path when the SA:COOP hooks are installed, but two-device audibility still needs live verification.
- Police AI's backup officer radar blips are not guaranteed to replicate. SA:COOP's story-blip sender is host/story scoped, so ordinary free-roam Police AI blips and blips created by a non-host remain local. The peds and vehicles themselves still replicate.
- Wanted-level-based SWAT dispatch reads the local player's wanted level but cannot trigger while the 0.9.81 always-on suppression keeps that value at zero. Each client enforces its own local player's wanted policy. A single client's officers can still be visible to other clients through SA:COOP entity replication.
- If the client that owns a Police AI squad disconnects, SA:COOP can hand over or remove its entities, but the Police AI plugin's private squad/task controller is not transferred by SA:COOP. Seamless AI-brain migration would require a SA:COOP network API or protocol extension, which this AML-only mod does not add.
- CI can verify the AML builds and source safeguards. It cannot prove live multiplayer ownership, hit routing, vehicle seats, disconnect handover, or visual synchronization. Those still require a two-device SA:COOP test on the target game build.

## Police AI 0.9.76: targeted backup driving improvement

- Built directly on the restored 0.9.75 implementation. This is a focused driving patch, not a replacement driving system.
- Changed GTA's native car driving style from STOP_FOR_CARS (0) to AVOID_CARS (2). The native driver can now steer around traffic rather than only waiting in its lane or forcing the same line.
- Raised the ground backup response cruise target from 18 to 38 and the stalled-route recovery target from 12 to 24. Arrival approach and obstacle speed reductions remain active.
- Fixed the escort speed bottleneck. Escort cars were being capped by the response cruise policy at 18 even on clear roads. They now use a separate obstacle speed limit and can reach 55 when the road is clear.
- Escort speed continues to track the player's measured speed, with additional catch-up when the cruiser falls behind. The cap is 55, and it drops back when an escort is too close or another unit is directly ahead.
- Obstacle speed reductions remain active for nearby vehicles and pedestrians. The existing alternate GTA road-node recovery still holds a cruiser rather than repeatedly pushing into a blocked route.
- Added regression tests for GTA AVOID_CARS style, faster response and recovery speeds, player-speed matching, catch-up, and obstacle speed limits.

Live driving behavior still needs testing on GTA SA Android 2.11.311 with SA:COOP. GTA's native AVOID_CARS task is responsible for steering around traffic. It cannot guarantee that every static map object or unusual obstruction will be avoided.

## Police AI 0.9.75: safe collision handling and alternate road approaches

- Fixed a critical misuse of SCM opcode 07E8. It sets pedestrian-type relationships and is not a read-only relationship query. Threat scans no longer call it, preventing the mod from changing global GTA relationships while checking for hostile NPCs.
- Disabled unverified preemptive relationship-based threat selection until a read-only relationship getter is verified for GTA SA Android 2.11.311. Local and remote player squads, including passenger drive-by, now select attackers only after GTA confirms damage attribution. This preserves independent squad defense without changing global ped relationships.
- Moved protected local and remote player collision-event suppression ahead of the slower 200 ms threat-scan throttle so accidental collisions are cleared on every Police AI game-thread update.
- If GTA has already queued an on-foot pull-out or combat reaction before the AML update sees the collision, the mod clears that officer task and restores the normal decision maker so the follow or guard controller can resume.
- When a ground backup cruiser makes no progress, it now searches nearby GTA road nodes for a different approach instead of repeatedly issuing the same blocked route. If no safe alternate node is available, it stays stopped rather than restoring cruise speed on the next tick. A player move of more than 20 metres allows a fresh approach search.
- Added regression checks for alternate-node distance bounds, collision suppression timing, and the absence of mutating 07E8 calls.
- Automated tests and native builds cannot prove live pathfinding behavior. Verify on GTA SA Android 2.11.311 with SA:COOP, especially FBI collision behavior and backup cars approaching from blocked streets.

## Police AI 0.9.72: local and remote player collision immunity

- Tracks vehicles currently occupied by every connected SA:COOP player, including remote PLAYER2 ped copies. A vehicle remains protected for 10 seconds after its player is ejected or exits, covering GTA's collision-driven seat transition.
- Before backup self-defense scans, checks GTA's native damage attribution against each protected player and their recently occupied vehicles. Friendly collision damage events are cleared instead of triggering backup retaliation.
- Excludes protected player vehicles from the vehicle run-over attacker scan, while preserving responses to genuine hostile NPC drivers and attackers.
- Adds policy regression tests for local/remote player vehicle identity, the ejection grace period, and protected-source damage suppression.
- Build validation is not a substitute for in-game SA:COOP testing. Verify with both the local player and a remote player accidentally colliding with LAPD, FBI, SWAT, and military backups.

## Police AI 0.9.71: FBI MP5 weapon visibility

- Added the GTA MP5 weapon model (model 353) to the FBI backup streaming requirements. Previously, the FBI agent ped and MP5 weapon type were created without explicitly requesting and waiting for the MP5 world model, which could leave the gun invisible while its firing logic still worked.
- FBI dispatch now requests model 353 and waits for GTA to report it loaded before spawning and equipping the agents. Existing FBI weapon type 29, ammunition, accuracy, and combat skill are preserved.
- Added CI source-contract checks for the MP5 weapon type, model ID, and dispatch streaming gate.

## Police AI 0.9.70: defensive combat crash mitigation

- Removed direct `TASK_KILL_CHAR_ON_FOOT` (SCM 05E2) issuance from the automatic defensive-response controller. The crash report showed a native SIGSEGV immediately after a confirmed attacker was detected, making the complex native kill-task transition the leading suspect.
- Defensive responses now reapply each backup officer's original GTA default decision maker and leave combat-event handling to GTA's own pedestrian AI instead of constructing the kill-on-foot task from the AML application-tick hook.
- Kept damage-confirmed attacker selection, live ped-handle validation, player and police exclusions, per-player squad ownership, and SWAT loadout behavior.
- Updated the session log version to 0.9.70 so future crash reports identify the running build correctly.
- This is a targeted crash mitigation, not a confirmed runtime fix until tested in-game on GTA SA Android 2.11.311 with SA:COOP. Native crash backtraces were not available in the supplied log.

## Police AI 0.9.69: nearby backup spawns and ground-height safety

- Reduced ground response vehicle spawn selection from distant road nodes to nearby road nodes within 20 to 80 metres of the player, with a 50-metre preferred distance. This keeps newly-created vehicles and their occupants inside the local streamed collision area while still preferring off-screen positions.
- Kept the full 16-direction road-node search and hilly-district elevation tolerance, but removed the distant 105 to 255 metre probe ring that could select roads whose collision had not loaded.
- Fixed on-foot fallback creation to use the player's current surface Z coordinate instead of spawning officers one metre below it.
- Added regression checks for the new road-node distance bounds and the on-foot spawn height. Build checks cannot replace in-game verification on GTA SA Android 2.11.311.

## Police AI 0.9.64: armed passenger escorts

- Assigned backup officers riding as passengers in their own connected player's vehicle can detect nearby hostile NPCs and rival gang members using GTA's live acquaintance relationships. This includes ambient Ballas and other gangs when GTA marks them hostile to the protected player or backup team.
- While the protected player is driving and the vehicle is moving, seated backup passengers use GTA's native `TASK_DRIVE_BY` (0713) with a Micro SMG, native aiming, and line-of-sight checks. They never take the driver seat.
- The behavior applies to the local player's assigned squad and each streamed remote player's independently assigned squad. It does not make one player's officers defend or board another player's vehicle.
- Players, police, friendly pedestrians, and managed backup officers remain excluded as targets. When no valid hostile remains or an officer leaves the vehicle, the drive-by task is stopped and the officer's previously selected weapon is restored.
- Automated builds verify compilation and source contracts. Live testing is still required for passenger animations, weapon behavior, moving-vehicle targeting, and SA:COOP synchronization on GTA SA Android 2.11.311.

## Police AI 0.9.63: unlimited per-player squads and fair officer distribution

- Removed the fixed three-officer squad limit. Every connected player, including the local player and every streamed remote player, can receive four or more officers when that many backup officers are available.
- Newly available officers are assigned to the currently smallest connected-player squad. Ties rotate across players, so officers are distributed as evenly as possible instead of filling the local squad first.
- Existing officers retain their player ownership when squad sizes change or players join and leave. A connected player's officers are not transferred to another player just to rebalance counts.
- All existing per-player Follow, Guard, Protect, passenger ride-along, and independent distance-recovery behavior remains in place. Only confirmed-dead officers are removed from their squads.


- Every connected player has a persistent, independent squad record with a strict maximum of three officers. New officers fill the local player's squad first, then remote squads with available capacity.
- Officer ownership is stored by the connected player's live ped handle and does not rotate when the connected-player list changes. Follow, Guard, Protect, and remote passenger ride-along use the assigned player's own squad only.
- Each squad independently monitors its distance from its assigned player. Officers more than 80 metres away are recovered to nearby GTA road nodes with a per-squad cooldown. Recovery runs outside the Follow controller, including during Guard and Protect and while the assigned player is driving.
- Officers in a different vehicle are ordered to leave before on-foot recovery. Officers already riding in their assigned player's vehicle are left aboard. Convoy-managed officers and pending passenger entries are not interrupted.
- Recovery is deferred while the assigned player is inside an interior because a safe interior landing point cannot be verified. It resumes outdoors. A missing ped lookup is treated as streaming rather than death, and only confirmed-dead officers are removed from squad records.
- If a player disconnects and later reconnects with a new ped handle, the old squad remains attached to its original handle and the new connection receives a separate squad. Surviving officers are never transferred to unrelated players.

## Police AI 0.9.59: shared protection for connected SA:COOP players

- The protection controller enumerates the local player and every live, streamed SA:COOP remote player copy regardless of interior area. Remote identity is checked by PLAYER2 ped type 1, not by skin model.
- Follow and Guard modes distribute managed officers across those players in a stable round-robin assignment. Officers no longer all follow or guard only the local player.
- Automatic hostile-NPC awareness evaluates each protected player's nearby area independently using GTA's live acquaintance relationships. Ambient gang members, criminals, and hostile mission actors remain eligible when GTA marks them hostile.
- Each hostile NPC can be claimed by only one player squad during a scan. If several squads are protecting different players, they select distinct nearby hostile targets instead of all chasing the same NPC. Squads without a nearby hostile continue following their assigned player.
- Every suspect is revalidated against the live ped pool before a combat task is issued. Local and remote player ped types 0 and 1, police, and managed officers remain excluded from attack targets.
- Remote-player damage events are not fabricated or inferred from health changes. SA:COOP routes authoritative remote damage through its own owner-side G_DAMAGE handling. This AML-only feature adds shared proximity-based hostile-NPC protection without changing that protocol.
- The player list includes every live remote PLAYER2 ped copy currently streamed into this client's GTA ped pool, including copies in a different interior. Players outside the game's streamed entity range cannot be protected by this client until SA:COOP streams their ped copy.
- No SA:COOP APK, launcher, client, or protocol changes are made. Both ARM64 and ARMv7 builds and automated regression checks are required. Live multiplayer testing with at least two connected players remains necessary.

## Police AI 0.9.58: passenger-seat multiplayer vehicle escort

- The convoy controller now treats the local player's occupied vehicle as its moving anchor even when another SA:COOP player is driving. The local player can start USE CRUISER while seated as a passenger, and existing escort cruisers continue following that vehicle from behind.
- The resolver verifies the vehicle handle against the local player's live ped vehicle pointer. It does not mistake a nearby vehicle or a stale FindPlayerVehicle result for the player's current ride.
- When the local player exits, backup passengers in that same vehicle receive the normal GTA leave-car task after the seat-transition grace period.
- Escort cruisers move toward staggered parking positions close behind the player's on-foot position. Once they are within the parking radius, their engines idle and their crews exit. A 12-second timeout prevents the crew from remaining trapped if road navigation cannot reach the parking point.
- If the player enters another vehicle before the parking sequence finishes, the convoy cancels the pending dismount and resumes following the newly occupied vehicle. If the player transfers directly between two vehicles, backup passengers are still released from the previous ride instead of being left behind.
- While the player is on foot, officers return to normal on-foot Follow behavior. They are only queued into escort cars again after the player enters a vehicle.
- This is implemented entirely in the Police AI AML .so. It does not modify SA:COOP APK files or source code.

ARM64 and ARMv7 builds plus regression checks are required. Live multiplayer testing is still needed to verify remote-driver vehicle handles, convoy road navigation, parking distance, passenger exits, and re-entry transitions on GTA SA Android 2.11.311 with SA:COOP.

## Police AI 0.9.57: native backup officer map blips

- Police AI creates small blue blips for its own active backup officers using GTA's native `ADD_BLIP_FOR_CHAR`, `CHANGE_BLIP_COLOUR`, `CHANGE_BLIP_SCALE`, and `CHANGE_BLIP_DISPLAY` commands.
- SA:COOP already has a `G_BLIP` message and a radar-trace scanner in its story sender. That scanner can relay newly created blips while the host is replicating a story mission or a supported activity.
- Because Police AI creates ordinary GTA character blips after backup officers spawn, those traces are eligible for SA:COOP's existing scanner when it is active. The scanner can associate a blip with the officer's network pedestrian ID or send its current coordinates.
- This is not an always-on free-roam feature. SA:COOP gates its `G_BLIP` scan to replicated story missions, supported side activities, and its courier activity. In ordinary free roam, the existing sender does not scan or relay arbitrary new blips.
- No SA:COOP source patch, APK modification, new packet field, or Police AI installation on receiving clients is part of this AML-only implementation.
- Police AI does not reuse `CPed::bDontDragMeOutCar` or `F_NO_DRAG`. GTA's original vehicle behavior remains untouched.

The local blue blips are created and removed by the Police AI AML `.so`. Existing SA:COOP clients may relay them only during the activities already supported by SA:COOP's native `G_BLIP` sender. Full free-roam synchronization cannot be enabled from the Police AI AML mod alone because the current SA:COOP sender does not expose a general blip-send API and does not run its blip scan in free roam.

The Police AI ARM64 and ARMv7 builds and regression checks must pass. Automated checks do not replace a live two-player test. Verify the blue blips locally and verify their relay during a replicated story mission on the exact GTA SA Android 2.11.311 and SA:COOP build used on device.

## Police AI 0.9.55: safer defensive combat target handling

- Revalidates the selected attacker through GTA's live pedestrian pool before officers receive a combat task.
- Confirms the resolved pedestrian still maps to the exact handle selected by the damage or hostility scan. This prevents a removed NPC's recycled handle from being treated as the original attacker.
- Rechecks both the attacker and each officer before issuing native `TASK_KILL_CHAR_ON_FOOT`, and cancels the response if the suspect is no longer valid or has left the protected team's response area.
- Keeps the existing defensive behavior. Officers still respond to hostile NPCs and NPCs that actually damage the player or a managed officer.
- Added regression checks for stale, missing, and mismatched pedestrian handles.
- Build and automated regression checks do not replace in-game combat testing on GTA SA Android 2.11.311 with SA:COOP.

## Police AI: never retaliate against SA:COOP players

- Local and remote player ped types 0 and 1 are explicitly rejected by every Police AI suspect-selection path.
- SA:COOP represents remote players as PLAYER2 CPlayerPeds. Changing a player's appearance to an ordinary or custom pedestrian skin changes the model, not the player ped type. The protection therefore does not depend on the skin model.
- The final suspect-handle validation also rejects player peds before a protection task or air-support attack can be issued, including stale handles.
- If another player accidentally or intentionally punches, shoots, or otherwise damages a managed backup officer, the backup officers do not retaliate against that player.
- This rule applies to on-foot attackers and vehicle drivers. The owning player's local Police AI handles that player's own damage response.
- Regression tests cover both player ped types and non-player ped types.

## Police AI: emergency vehicles ignore traffic lights

- All ground backup agencies share GTA's native `DRIVING_STYLE_AVOID_CARS` value 2 through `policeai::kEmergencyDrivingStyle`.
- LAPD1, SWAT, FBI, Soldier, and assigned escort cruisers all pass this shared value to native `TASK_CAR_DRIVE_TO_COORD` (05D1).
- Style 2 avoids obstructing traffic and does not select the separate style 5 mode that obeys traffic lights.
- The change does not use the plough-through style. Officers still use GTA's road navigation and traffic avoidance behavior.
- Regression tests assert the shared emergency driving style remains 2.

## Police AI: SA:COOP multiplayer compatibility and synchronization

- The Police AI game-thread update runs from the Android `OS_ApplicationTick` hook after calling the original application tick. It does not run inside SA:COOP's active `CRunningScript::Process` scope.
- Backup officers are created as ordinary GTA pedestrian-pool entities through the native `CREATE_CHAR` command. Backup vehicles are created through `CREATE_CAR`. They are not registered as mission-only local entities.
- SA:COOP's existing `Peds::Update` scans eligible local pedestrians and announces them through `G_PED_CREATE` and `G_PED_SYNC`. Its `Vehicles::Update` scans eligible vehicles and announces them through `G_VEH_CREATE` and `G_VEH_SYNC`.
- The SA:COOP Android source audited for this compatibility check uses a 120 metre announce range for pedestrians and vehicles, with normal removal ranges of 150 metres for pedestrians and 160 metres for vehicles. SA:COOP controls the actual replication and entity lifetime.
- Other players receive mirrored copies of the backup officers and vehicles. The client that spawned the backup remains responsible for its AI decisions. Remote clients receive replicated movement, health, weapons, aiming, firing, animation, and vehicle-seat state. They do not independently run the Police AI controller for those copies.
- Other players do not need Police AI installed to see replicated backup units. Native blue backup blips can be relayed by SA:COOP's existing G_BLIP scanner during supported replicated activities. Free-roam blip relay is not provided by the current SA:COOP sender.
- Player ped types 0 and 1 remain excluded from every Police AI suspect path, independent of the selected pedestrian skin.
- SA:COOP remote player copies are damage-proof on non-owning clients. Damage is routed to the owning client through G_DAMAGE, so this client still cannot use a remote player's damage event as authoritative attacker attribution. Police AI 0.9.59 adds separate proximity-based hostile-NPC detection and squad assignment for every currently streamed remote player copy, without changing the SA:COOP protocol.
- The local player's protection and backup-officer self-defense remain damage-confirmed on the client that owns those entities. Automatic defense still respects Follow, Guard, and Hold modes and does not override manual orders.
- This source audit is based on SA:COOP Android commit `6c8e3bda3dd9e6eb4d7e6356f6f425c09033a168fd2ec47727ad348825e44f57`. Multiplayer runtime testing is still required on the exact game and SA:COOP build used on device.


## Police AI: protect mission characters from backup retaliation

- GTA mission actors are classified using all eight mission ped types and the active GTA acquaintance relationships.
- Friendly or neutral mission actors are excluded from retaliation, even if a mission script causes accidental damage to a managed backup officer.
- Mission actors marked as wanted or hated by the player or backup-officer relationship group remain valid retaliation targets.
- The same relationship check applies to drivers of vehicles that damage an officer.
- Normal damage-confirmed protection remains active against non-mission attackers.
- This is intended to protect story allies such as Ryder, Big Smoke, and Sweet without making hostile mission enemies immune.

## Police AI: passenger vehicle escort lifecycle

- The local player's current occupied vehicle is the convoy anchor, whether the local player or another SA:COOP player is driving.
- When the player gets out, assigned escort cars move to nearby staggered parking points before their crews dismount.
- When the player enters another vehicle, escort mode resumes and the backup team follows the new vehicle.
- Officers on foot are not sent back into escort cars until the player is inside a vehicle.

## Police AI: backup dispatch from any player location

- Ground backup requests are no longer discarded when the player is inside an interior.
- If the player is indoors or no safe off-screen road-node spawn can be found, the requested LAPD, FBI, SWAT, or military officers are created on foot around the player's current position.
- Normal road-based vehicle dispatch remains unchanged when a valid road spawn is available.
- On-foot fallback officers receive their agency loadout and combat profile and enter the existing follow/protection controller.
- This avoids spawning cars inside buildings or cancelling backup just because the player is away from a road.
- In-game verification is required in interiors, on beaches, in remote countryside, on mountain terrain, and in normal city streets. Confirm officers appear nearby, follow correctly, and defend the player without clipping or spawning inside geometry.

## Police AI 0.9.54: ambient hostile NPC awareness

- Preemptive threat detection now checks GTA's live acquaintance relationships for all pedestrian types, not only mission actors. Ambient non-mission gang members and criminal NPCs are eligible when GTA marks them as wanted or hated by the local player, SA:COOP player slots, or the backup officer group.
- Neutral civilians and neutral pedestrians are not attacked just because they are nearby or carry a criminal-looking model. Player ped types, police, and managed backup officers remain excluded.
- The scan includes hostile NPCs currently inside vehicles as well as on foot. The native combat task is responsible for engaging the selected hostile ped.
- The existing damage-confirmed fallback remains active for attacks that do not produce a hostile relationship match.
- In-game testing is still required for ambient gang rivalries, hostile NPCs in vehicles, mission enemies, friendly story characters, and SA:COOP player copies using different skins.

## Police AI 0.9.53: preemptive hostile threat awareness

- Backup officers now scan for nearby hostile mission actors before the player or team takes damage. Mission actors are eligible only when GTA's live acquaintance table marks them as wanted or hated by the player, a SA:COOP player ped type, or the managed backup group. Friendly mission actors remain excluded.
- Non-mission pedestrians still require GTA damage attribution before backup officers retaliate. Criminal or gang classification and proximity alone never trigger an attack.
- The scan includes nearby SA:COOP remote player copies regardless of their selected pedestrian skin. Those player peds remain protected and can never become Police AI suspects.
- Preemptive response runs before the existing damage-confirmed fallback and only interrupts Follow, Guard, or Hold behavior. The existing damage-confirmed protection path remains available for attacks that are not detected before impact.
- This source-level implementation requires in-game testing with mission red-blip enemies, friendly story characters, mission enemies with hostile relationships near the team, nearby SA:COOP players using different skins, and backup officers under fire. Verify that enemies are engaged while friendly mission actors and all players remain unharmed.

## Police AI 0.9.52: damage-response crash hardening

- Serializes native script-command execution with an atomic re-entry guard. Each command now uses its own aligned temporary `RunningScript` context instead of sharing one global context, preventing overlapping or re-entrant command processing from corrupting script state.
- Throttles backup damage-attribution scans to at most once every 200 ms instead of scanning the live pedestrian pool on every application tick.
- Stops clearing the player's global damage event with opcode `054E`. Protection mode already prevents the same event from retriggering on every frame, and leaving the player's damage state intact avoids interfering with GTA or SA:COOP damage handling.
- Keeps GTA damage attribution as the requirement for selecting an attacker. Nearby pedestrians, gang members, and criminals are not selected merely because they are close.
- Adds CI regression checks for the command guard, local script context, scan interval, and preservation of the player's damage event.

In-game verification is required with Police AI backups active. Test melee punches, firearm hits, repeated hits, several nearby pedestrians, and attacks while the player is in a vehicle. Confirm the game remains stable and officers still defend the player.

## Police AI 0.9.45: backup officers stay on protection detail

- Removed automatic nearby-criminal detection from backup behavior. Backup officers no longer scan the pedestrian pool, select unrelated criminals, or leave the player to start an independent fight. The "AI detected criminals" side-task is removed.
- Removed independent Patrol, Investigate, Pursuit, and Arrest backup modes and their command handlers. Backup teams now operate in Follow, Guard, Hold, and damage-confirmed Protect modes only.
- Officers continue following the player, holding a protective position when ordered, and guarding the player's immediate area. If a managed backup officer is attacked, nearby managed officers assist, including when the attacked officer is still seated in a vehicle. If the player is attacked, the team responds to the attacker selected by GTA damage attribution.
- Criminal appearance, gang membership, wanted level, proximity, or being labelled a criminal ped is never sufficient to trigger backup combat. Only a confirmed attack against the player or a managed backup officer can trigger the defensive response.
- Removed nearby-criminal counting from LAPD backup sizing. LAPD backup remains a fixed two-officer detail instead of changing squad size based on nearby pedestrians. SWAT, FBI, and Military requested squad sizes are unchanged.
- Patrol cruiser pursuit mode and its criminal-vehicle scanner were removed. The patrol cruiser now remains an escort and follows the player. Ride With Me, convoy following, and vehicle assignments remain available.
- Air support no longer scans nearby gang or criminal peds. Its helicopter targeting and gunfire are restricted to attackers confirmed by GTA damage attribution against the player or a managed backup officer. Otherwise, the Maverick continues following the player.
- This is a source-level behavior change. Test following, Guard/Hold, player defense, teammate defense, vehicle escorts, and SA:COOP synchronization in GTA SA Android 2.11.311. CI cannot verify live combat or multiplayer behavior.

## Police AI 0.9.44

- Removed the in-car talking animation from LAPD1's vehicle idle choices.
- LAPD1 now randomly alternates only between the original `CAR/Sit_relaxed` and `CAR/Tap_hand` animations while stopped or moving slowly.
- Both idle animations are requested as looping tasks with an indefinite duration, so the hand-tap pose no longer ends after 1.8 seconds. The controller occasionally selects another idle pose while the vehicle remains slow or stopped.
- When vehicle speed rises above 8.0, the idle-pose hold is released and GTA's original driver-animation processing resumes. The native driving-animation hook remains limited to the local LAPD1 player.
- Engine shutdown after leaving the driver seat is unchanged. Passenger transitions and engine-takeover protection are unchanged.
- Source-level changes and CI compilation do not replace in-game testing. Verify idle looping, transition back to normal driving animations, steering controls, engine shutdown, and SA:COOP behavior on GTA SA Android 2.11.311.

## Police AI 0.9.32

- Replaced the military backup Barracks with the four-seat Patriot (model 470). It carries one soldier driver and up to three M4-armed passengers.

## Police AI 0.9.31

- Added a dedicated MILITARY BACKUP control. It dispatches a Patriot military truck (model 470) with Army soldiers (model 287), filling its available passenger seats and equipping each soldier with an M4 rifle. The GTA SA Patriot has four seats total, carrying a driver and up to three passengers.
- Added a pedestrian-pool reserve check based on the actual vehicle occupant capacity before creating backup peds, preventing a large requested squad from exhausting the native ped pool.
- Ride With Me overflow officers can now take nearby unoccupied civilian world vehicles. Police AI response vehicles, escort-assigned vehicles, the military truck, and air-support vehicles are excluded from borrowing.
- Removed the automatic escort dismount cycle when the player leaves their vehicle. Assigned escort drivers remain in their own cars instead of repeatedly exiting and re-entering when the player changes between on-foot and driving.
- Current ground emergency response driving uses GTA's native driving style 2 for LAPD1, SWAT, FBI, Soldier, and assigned escort cruisers. This avoids obstructing traffic without using the obey-traffic-lights style. Response cruise speed remains 45.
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
- Added contextual native LAPD1 voice reactions while walking or patrolling, pursuing nearby hostile gang members or criminal pedestrians on foot, and after a pedestrian death is confirmed as caused by the player. These use the original model-280 emergency voice context table.
- Uses GTA's native global speech contexts and native `CPed::Say` playback. Patrol comments are attempted after 25 seconds of on-foot movement, and foot-pursuit comments after 10 seconds when a nearby criminal or gang suspect is present. Failed speech requests do not consume those cooldowns. The kill response uses `CTX_GLOBAL_SHOOT_GENERIC` (184), which maps to the emergency-services voice table. Speech remains specific to local player model 280 and does not change the player's ped type, movement, camera, weapon selection, or wanted-level logic.
- Added diagnostics for native speech symbol availability, initialized voice type and ID, successful sound IDs, and unavailable speech contexts. SA:COOP PedSpeech packet delivery and remote audibility still require in-game verification on GTA SA Android 2.11.311.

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
- This restores the original deployment safety checks: helicopter within 50 metres of its target, total 3D movement speed no greater than 0.1 m/s, ground below the rope point within 1 metre of the target's height, and no water beneath the rope. The native function also checks rope registration before creating each officer.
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
- The player remains `PEDTYPE_PLAYER`. Police AI does not rewrite global pedestrian relationship tables or use unverified acquaintance memory offsets.

## LAPD1 wanted-level and pedestrian response

- While the player uses LAPD1 model 280, the mod sets GTA's maximum wanted level to zero and repeatedly clears the current wanted level. Crime reports therefore cannot produce a wanted star while this protection is active.
- The mod uses GTA's native wanted-level script commands. It does not add a custom crime detector or custom wanted system. When the player changes away from LAPD1 or the mod unloads, the normal six-star ceiling is restored.
- No player ped-type mutation or global relationship-table modification is performed. Backup officers use a reserved mission ped type so native COP criminal-hunting behavior does not take over their tasks.

## Native police loadout and animation

- The player receives the original GTA SA nightstick (weapon 3) and Colt .45 (weapon 22). Backup officers receive agency-specific weapons: LAPD uses the Colt .45 (22), SWAT uses exactly one Micro SMG (28), FBI uses the MP5 (29), and Military soldiers use only the M4 (31). All backup officers receive 100 weapon accuracy and 100 shooting rate through GTA's native SCM commands. SWAT uses Gangster weapon skill rather than Hitman so the Micro SMG is never dual-wielded. LAPD retains the native COP Colt .45 skill. Their standard native decision maker is restored for world-event awareness. The player keeps the previously selected weapon and manually chooses when to equip either police weapon.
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

The overlay also includes **RIDE WITH ME** and **USE CRUISER** for ground backup, including the SWAT Enforcer truck. Officers immediately exit the response vehicle in a staggered sequence when it stops at the arrival point, unless Ride With Me was selected for that same response vehicle before arrival. **RIDE WITH ME** fills the player's available passenger seats first. Any officers who do not fit are assigned individual agency-matched escort vehicles and join the escort formation. **USE CRUISER** scans nearby world vehicles and assigns each available officer an empty LAPD cruiser (596), FBI Rancher (490), or SWAT Enforcer (427). It never creates a replacement vehicle. The cruisers follow the player's vehicle in rotating rear, left-wing, and right-wing positions using GTA's native road-node and vehicle-driving tasks. They are idled when the player is no longer driving. SWAT uses the same ground transport choices as the other backup agencies. The overlay avoids unrelated police systems and custom player-vehicle control.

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


## Backup vehicle retaliation (Police AI 0.9.46)

- Added a team-protection response for a managed backup officer who is run over while on foot.
- Uses GTA San Andreas' native SCM 051B damage attribution check to identify the exact vehicle that damaged the officer. Vehicle proximity, driver criminal status, wanted level, and gang membership do not independently trigger combat.
- Resolves the vehicle's current driver and orders nearby managed officers into their existing defensive protection mode against that driver. The existing native combat task makes officers fire at the vehicle's driver while the threat remains in the vehicle.
- Ignores the player's vehicle, managed police vehicles, convoy cruisers, police drivers, and managed backup officers to prevent friendly fire.
- Clears the victim officer's damage event after confirming the vehicle impact so the same collision does not repeatedly restart the response.
- This remains limited to defending a managed officer. It does not restore general criminal scanning, patrol, pursuit, or unrelated suspect hunting.

ARM64 and ARMv7 CI compilation and regression checks are required. Actual vehicle damage attribution, driver targeting, and gunfire against an occupied vehicle still require in-game testing on GTA SA Android 2.11.311 with SA:COOP.


## Stable overflow escort vehicle assignments (Police AI 0.9.47)

- Fixed escort officers repeatedly leaving and switching between nearby FBI Ranchers, LSPD cruisers, and SWAT trucks after the player's vehicle passenger seats are full.
- Once an officer has boarded an assigned escort vehicle, the assignment remains reserved. The scheduler no longer treats a temporary GTA ped-vehicle or driver-handle mismatch as an immediate assignment failure.
- If GTA still reports the officer inside any vehicle, Police AI keeps the existing assignment and does not issue another exit or entry task just because another eligible police vehicle is nearby.
- A replacement vehicle can only be assigned after the officer has genuinely remained on foot for at least 8 seconds. Missing/deleted vehicles and failed initial boarding still use the existing recovery path.
- Existing vehicle reservations continue to prevent two officers from selecting the same escort car. Player vehicle passengers remain unaffected.

The CI build verifies compilation and regression contracts. In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP, especially when the player vehicle is full and several empty police vehicles are nearby.

## LAPD1 native SWAT movement animation refresh (Police AI 0.9.50)

- Model 280 (`LAPD1`) is defined by the original GTA SA pedestrian data with the `SWAT` walk-cycle group.
- Applies GTA's native `SET_CHAR_WALK_STYLE` opcode (`0245`) once after the base `PED` animation block is available.
- Immediately calls the Android game's `CPlayerPed::ReApplyMoveAnims` symbol after changing the walk group. SA:COOP's Android implementation refreshes the active walk, run, sprint, idle, and walk-start associations by blending out the previous associations and adding the selected group's animations.
- The style is not reapplied every frame or while moving. The refresh is only performed when the LAPD1 player ped/model session is first detected.
- No custom movement animations are played. GTA's original SWAT movement set remains in control.
- The existing LAPD1 vehicle idle and driving-animation behavior is unchanged.

CI checks the native walk-style opcode, the Android movement-association refresh call, symbol resolution, and the one-time guard. In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP, including switching from CJ to LAPD1 and testing walking, running, sprinting, and direction changes.

## LAPD1 vehicle idle animation cleanup (Police AI 0.9.51)

- Plays the `Tap_hand` and `Sit_relaxed` car-idle poses with GTA opcode `0605` as finite, non-looping 2.5-second animations. The previous looping task could remain active after the vehicle started moving, even after the normal driving-animation hook was restored.
- The one-shot animation ends on its own instead of looping indefinitely. Normal GTA driving and vehicle-exit tasks can take over without waiting for the player to leave the vehicle.
- Restores the normal vehicle animation path when a motorcycle is detected, without applying car-sitting poses to bikes.
- Tracks whether an idle animation task was issued separately from the active driving-animation suppression. The existing on-foot cleanup remains restricted to a confirmed on-foot state, so it does not clear tasks while the player is seated.
- The speed threshold continues to release the custom idle-pose suppression and restore the game's normal driver animation hook.

CI checks that the car-idle pose uses opcode `0605`, has looping disabled and a finite 2.5-second duration, never uses opcode `0812`, and retains on-foot-only cleanup. In-game verification is still required for accelerating away, exiting during the idle pose, switching to a motorcycle, and immediately walking/running after exiting.

## Mission cutscene backup persistence (Police AI 0.9.53)

- Mission transitions and cutscenes can temporarily hide the local player ped or replace it with a non-LAPD1 cutscene ped.
- Police AI now suspends player-dependent gameplay updates during those temporary states instead of treating them as a reason to disable the mod and delete the managed backup team.
- Existing backup officers and vehicles remain tracked while the player ped is unavailable or uses a temporary cutscene model.
- Normal Police AI updates and officer pruning resume after the LAPD1 player ped returns. Explicitly pressing STOP AI or disabling Police AI still performs the normal cleanup.
- CI verifies that missing-player and non-LAPD1 branches return before officer pruning or automatic team deletion.

In-game verification is still required across mission start, mission cutscenes, mission completion, and the return to free roam on GTA SA Android 2.11.311 with SA:COOP. This change preserves managed entities through Police AI's own lifecycle handling. It cannot prevent a mission script or the game engine from explicitly deleting an entity during its own cleanup.


### Shared protection across connected SA:COOP players

### Automatic passenger ride-along for shared protection squads

When a remote SA:COOP player assigned to a Police AI squad is driving a vehicle, that player's assigned officers automatically try to board available passenger seats using GTA's native passenger-entry task. Officers never request the driver seat. The controller checks the live player ped handle and confirms that the assigned player is the vehicle driver before issuing entry tasks.

If no passenger seats are available, officers remain in their current transport or on foot and continue protecting their assigned player. A squad actively engaging a hostile NPC stays on foot until its threat is cleared, while unthreatened squads may ride with their assigned players. If the player exits, changes vehicles, disconnects, or streams out, tracked officers are ordered to leave the old vehicle and resume their on-foot protection behavior. Pending entry tasks are monitored so a late passenger cannot be left behind. This shared-player controller is separate from the local player's optional Ride With Me transport mode.

Police AI identifies the local player and live remote PLAYER2 copies currently streamed into the same GTA area. In Follow and Guard modes, managed officers are distributed across those connected players using stable round-robin assignments. During automatic threat response, the mod scans hostile NPCs near each protected player using GTA's live acquaintance relationships. A hostile NPC is claimed by one player squad per scan, so separate squads can handle different nearby threats instead of every squad selecting the same NPC. Squads with no nearby hostile remain with their assigned player.

Player identity is based on GTA ped type, not the selected skin. Both player ped types are excluded from final suspect validation, so police backups never attack connected players. SA:COOP remote-player damage is owner-authoritative, so the mod does not claim to attribute damage to remote player copies on another client's local ped pool. This feature uses streamed-player proximity and hostile NPC relationship awareness.

Only remote players currently streamed into this client's ped pool and in the same GTA area can be discovered. Live two-client testing is required to verify player visibility, squad distribution, combat replication, disconnects, and stream-in/stream-out behavior.

### Distant backup officer recovery

When Police AI is active in Follow, Guard, or Protect mode, living backup officers more than 150 metres from their assigned connected player can be recovered near that player. A squad with an active hostile assignment is not moved away from its threat. Outdoor recoveries use separated road nodes. Interior recoveries use nearby ground-height probes in the same GTA area. Occupied player vehicles and assigned convoy vehicles are never teleported.


### Ground backup road-node search in hilly districts

- Ground backup spawning samples 16 directions at five distances around the player instead of checking only seven points behind the player's heading.
- The native GTA closest-car-node query remains responsible for selecting actual road nodes. The acceptance policy allows a larger elevation difference for hilly areas such as Garcia while keeping the selected node within a safe distance of the player.
- Off-screen road nodes are preferred to reduce visible vehicle pop-in. If all valid nearby road nodes are visible, the best valid node can still be used instead of incorrectly declaring the district unreachable.
- If no usable car-path node exists, Police AI retains its on-foot fallback and logs the number of probes and valid candidates.

CI tests the road-node distance and elevation limits and verifies the expanded multi-direction search. In-game checks are still required across Garcia, other San Fierro hills, Los Santos, countryside roads, and interior transitions.


### Police AI 0.9.65 convoy stability

- Ride With Me assigns each overflow officer a reserved escort vehicle and a single driver task. A cruiser reservation is not shared with another officer.
- Waiting officers are no longer given a repeatedly refreshed stand-still task, which could continually reset their task state and leave them frozen.
- Officers already inside a vehicle receive one leave-vehicle task and time to complete it instead of having the task interrupted every few seconds.
- Escort drivers are not repeatedly ordered to enter the same cruiser. If the initial boarding task times out, the reservation is released, the expired task is cleared, and the officer returns to Follow behavior instead of entering an endless retry loop.
- The change reduces task conflicts but still requires in-game testing on GTA SA Android 2.11.311 with SA:COOP.


### Police AI 0.9.66 escort crew stability

- Escort crews are not ordered out when a single vehicle query briefly reports the player as on foot. The player's ped must remain on foot for 1.8 seconds before the dismount sequence begins.
- The convoy retains its previous in-vehicle state through transient query misses, so a short false result cannot lose the actual exit transition.
- If the player enters another vehicle while escort disembarking is in progress, Police AI clears stale exit tasks only for crew members still seated in their assigned cruiser, then resumes the same driver and passenger assignments.
- Regression checks cover the sustained on-foot grace, occupancy-state retention, and cancellation of stale exit tasks.
- Live testing is still required on GTA SA Android 2.11.311 with SA:COOP.


### Police AI 0.9.67 Ride With Me dismount-loop fix

- Fixed a remaining gap in the 0.9.66 transition guard. The convoy disembark branch previously ran whenever the vehicle resolver returned false, even if the player's ped was still in a vehicle or had not yet passed the 1.8-second on-foot confirmation.
- Convoy parking and crew exit commands now wait until the player's ped is confirmed on foot for the full grace period. A transient vehicle-query miss can no longer order assigned cruiser drivers and passengers out.
- This prevents the exit task from being issued during a brief false on-foot result, which could cause an officer to leave and then be reassigned to a cruiser again.
- Added a regression assertion for the sustained on-foot guard. In-game verification is still required on GTA SA Android 2.11.311 with SA:COOP.


### Police AI 0.9.68 Ride With Me controller ownership fix

- Found the direct cause of repeated cruiser crew exits. The ordinary Ride With Me passenger scheduler treated every officer inside a vehicle other than the player's vehicle as a passenger who needed to leave that vehicle.
- That included officers already assigned as drivers or passengers in their own escort cruisers. It issued `TASK_LEAVE_ANY_CAR` while the convoy scheduler was simultaneously responsible for boarding and retaining that crew.
- The ordinary passenger scheduler now skips officers with an assigned convoy cruiser or seat, and skips officers waiting in the convoy assignment queue. Only the convoy controller can manage those officers until their assignment is released.
- Added regression checks that enforce this controller ownership boundary. Live testing is still required on GTA SA Android 2.11.311 with SA:COOP.


## Police AI 0.9.73: safer emergency vehicle driving

- Changed ground response and escort driving from style 2 to GTA driving style 4. This uses GTA's `DRIVINGSTYLE_STOP_FOR_CARS_IGNORE_LIGHTS` mode, so response vehicles can ignore traffic lights while waiting for traffic instead of using the more aggressive avoid-cars mode.
- Reduced ground backup response cruise speed from 45 to 32, with a 12 speed approach near the destination.
- Added a forward pedestrian scan for response and escort cars. A living pedestrian within the vehicle's forward corridor causes cruise speed to drop to 8 until the path clears. Player copies are included so local and remote players are not treated as obstacles to ram.
- Added response-vehicle progress sampling. If a car remains effectively stationary for seven seconds while still more than 25 metres from its target, Police AI reissues the native road-route task at reduced speed and logs the recovery. Normal progress clears the recovery state.
- Reduced escort convoy maximum speed to 35 to limit collisions while keeping pace with the player.
- Added policy tests for pedestrian corridor detection, speed selection, and stalled-route recovery.
- This uses GTA's native road-path task and cannot guarantee avoidance of every wall, blocked road, or unusual map geometry. In-game testing on GTA SA Android 2.11.311 and SA:COOP is still required.


## Police AI 0.9.74: defensive emergency driving

- Replaced the previous ignore-traffic-lights driving style with GTA's `DRIVINGSTYLE_STOP_FOR_CARS`. Officers now yield to traffic and traffic lights rather than being told to ignore signals.
- Reduced ground response speed to 18 and route-recovery speed to 12. Near the destination the response speed is limited to 8.
- Added a vehicle-pool scan for traffic and other vehicles directly ahead of each backup or escort cruiser. Cruisers progressively slow at 26, 18, 10, and 5 metres, stopping when an obstacle is within 5 metres.
- Pedestrians in the forward path now reduce the cruiser speed to 4. The obstacle checks run continuously, so speed is restored only after the path clears.
- Added regression tests for traffic obstacle distances, stop thresholds, pedestrian slowdown, and conservative response speeds.
- This is a defensive driving policy layered over GTA's native road route. In-game verification remains necessary for traffic, intersections, narrow roads, and unusual map geometry.


## Police AI 0.9.84: guarded simultaneous backup disembarkation

- Backup officers in a response vehicle now receive their native leave-vehicle tasks together in one game tick after arrival, instead of one officer every 1.2 seconds.
- When the local player exits a Ride With Me vehicle, all seated backup passengers are ordered to leave in the same game tick. The artificial 1.5-second wait is removed. Two independent vehicle-state checks must confirm the player left the tracked vehicle so a transient seat-query mismatch does not eject the squad.
- The same immediate disembarkation behavior applies to squads assigned to SA:COOP remote players. A squad stays in the vehicle if its protected player is still inside, including as a passenger.
- Every exit command validates the live vehicle pool entry, current ped handle identity, ped health, death state, and actual vehicle occupancy. Each batch is capped at eight officers, and only officers still seated in the expected vehicle receive the command. Failed or stale checks safely skip that officer.
- This is a source and CI change. Actual in-game crash stability and multiplayer timing still require device testing.


## Police AI 0.9.85: natural walking escort and follow correction

- Replaced the native `05D9` run-to-actor command with GTA's `0859` walk-alongside-actor task for ordinary backup follow, SWAT rappel release, remote-player protection regrouping, and protected-player anti-retaliation recovery.
- The previous follow controller reissued the run-to-actor task on a short cycle even when it had already recorded that the officer had a follow order. That repeatedly restarted movement and made officers sprint toward the player, then circle or overshoot.
- The new helper validates both live ped handles, health, death state, on-foot status, and matching area/interior before issuing the walking task. It does not issue a follow task when the officer is already within three metres of the player.
- Native walking follow tasks are tracked by the task-record safety guard and are not repeatedly replaced while the squad remains in Follow mode.
- This change addresses the forced sprinting and repeated task-reset behavior in source. Device testing is still needed to confirm the walk-alongside task behaves correctly with all SA:COOP remote-player copies and in every interior.


## Police AI 0.9.86: adaptive walking, running, and sprinting follow

- All backup squads now adapt their on-foot movement to their assigned player's actual movement speed. This includes the local player and SA:COOP remote-player copies.
- GTA's native actor movement-speed opcode `06AC` reads the target's current movement speed. Follow gait selection uses native movement thresholds and catch-up distance.
- Officers use GTA's native walk-alongside task while the player is walking and nearby. They use native `TASK_GO_STRAIGHT_TO_COORD` mode 6 (run) when the player is running or they are moderately behind, and mode 7 (sprint) when the player is sprinting or they are significantly behind.
- Catch-up tasks are short, target the player's current position, and refresh only after the target has moved at least four metres or the previous task has expired. This avoids replacing movement tasks every controller tick and reduces circling/overshooting.
- Within 4.5 metres, officers return to the native walk-alongside task instead of sprinting past the player.
- The same shared adaptive helper is used for local backup, every assigned remote-player squad, SWAT rappel release, and protective regrouping.
- The gait thresholds and task-refresh rules have host-side regression tests. Device testing is still required to tune actual movement speed values, verify remote-player interpolation, and confirm smooth behavior in interiors and on uneven terrain.


## Police AI 0.9.87: safe distant recovery and no player retaliation

- Increased the shared squad teleport threshold from 80 metres to 150 metres. Officers continue using their normal adaptive walking/running/sprinting follow behavior until they are genuinely far away.
- Teleport recovery is skipped while the assigned player is in a vehicle or while Police AI is handling an active protection threat.
- Officers now use GTA road-node landing positions 12 to 24 metres from the assigned player. Each landing must remain at least 7 metres from other reserved squad landing positions. If a separated safe road node cannot be found, the officer is not teleported.
- Increased the per-squad recovery cooldown to 8 seconds to avoid repeated warps.
- Added per-officer GTA `SET_CHAR_ACQUAINTANCE` opcode `077A` with the LIKE relationship for both PLAYER1 (ped type 0) and SA:COOP PLAYER2 (ped type 1). This is per-ped and does not alter relationships for unrelated mission actors.
- The no-retaliation damage/task cleanup now enumerates all managed backup handles, including officers assigned to remote-player squads. It clears player-caused damage attribution and any active attack task aimed at a protected player, without restoring the retaliatory default decision maker.
- Friendly relationships are reapplied at a low rate for already-spawned squads, including remote-player assignments.
- Added regression tests for the 150-metre teleport threshold, 12-to-24-metre landing separation, squad spacing, cooldown, and local/remote player relationship values.
- Live in-game testing is still required to confirm that the target build's per-ped LIKE relationship suppresses all damage-event reactions and that road-node placements are clear in varied districts.


## Police AI 0.9.88: reliable arrival exits, mission-friendly protection, rival gang defense, and remote squad recovery

- Fixed backup arrival disembark tracking. GTA action opcodes such as `TASK_LEAVE_ANY_CAR` can successfully execute while the SCM conditional result is false. The command wrapper now exposes whether the command actually ran or was accepted as a duplicate, and the arrival controller records that state instead of repeatedly replacing the same exit task.
- The arrival controller continues issuing bounded batches of up to eight living officers per game tick until every officer in the response vehicle has received an exit task. It waits for actual vehicle occupancy to clear before releasing the dispatch vehicle state. Ride With Me passengers remain seated when that transport mode owns the vehicle.
- Backup target validation now explicitly protects Grove Street members (models 105–107), Sweet (270), Big Smoke (269 and armored 311), and Ryder (271, 300, and masked 301). These mission-friendly characters are excluded from damage, vehicle-driver, and preemptive task-target selection.
- Nearby Ballas (models 102–104) and Los Santos Vagos (108–110) are now treated as explicit Grove Street rivals. Officers assigned to local and remote players can engage these gang members within 45 metres using the existing bounded native defensive shooting task. Passenger officers can use the existing native drive-by task. Local and remote player copies, police, managed officers, Grove Street members, and the protected story-character models remain excluded.
- Remote-player squads can recover even while another player's squad is in Protect mode. Only the squad assigned to a player with an active threat is held back from teleport recovery. Outdoor recovery keeps the 12–24 metre road-node spacing. Interior recovery uses GTA's ground-height opcode and 4.5–10 metre landing positions with 3.5 metre squad spacing, and only runs when the officer and assigned player are in the same area.
- The implementation uses model-specific rival classification rather than changing global acquaintance relationships. It does not use the unverified 07E8 relationship mutation opcode as a query.
- Host-side regression tests and CI source contracts cover the new behavior. Live GTA SA Android 2.11.311 and two-device SA:COOP testing is still required, especially for interior ground probes, mission transitions, and simultaneous gang encounters.


## Police AI 0.9.105: Motor Division arrival dismount

- The Motor Division officer now stops the HPV-1000 when it reaches the existing 18 metre arrival radius around the player, then receives GTA's native `TASK_LEAVE_CAR` task.
- The controller confirms that the officer has actually left the motorcycle before marking the dismount complete. If GTA does not complete the exit within eight seconds, the leave-car task is retried.
- After dismounting, the officer remains managed as an on-foot backup ped and the HPV-1000 stays parked. The motorcycle remains outside cruiser convoy cleanup.
- Added regression coverage for the arrival-radius dismount decision and CI source checks for the native leave-car task and confirmed seat exit.


## Police AI 0.9.106: native NPC CPR revival

- Added a new **Revive NPC** overlay button. It works independently of the Police AI backup team and does not require officers to be assigned.
- The player must be alive, on foot, and out of the water. A dead NPC must be within 2.5 metres and in the same GTA area.
- Candidate registration and filtering use GTA's native `CAccidentManager`. Mission-created peds, SA:COOP player copies, managed backup officers, already-treated victims, submerged victims, and headless victims are not selected.
- The player receives GTA's original `CTaskComplexTreatAccident` task. This performs the native heading step and original MEDIC/CPR animation, then the original `CTaskSimpleGiveCPR` completion triggers GTA's `CEventRevived` event on the target.
- No health value is directly forced by the mod. GTA's own CPR task and revive event perform the recovery.
- If the animation fails to load or the CPR task is interrupted, the accident reservation is released so the NPC can be treated again.
- The native task-manager and ped-intelligence layouts are enabled only on the verified GTA SA Android 2.11.311 ARM64 build. ARMv7 safely reports the feature as unavailable rather than using unverified layouts.
- Added policy tests for the 2.5 metre range, area matching, dead-state requirement, and player/officer/vehicle exclusions.


## Police AI 0.9.112: direct native accident selection and backup-officer CPR

- CPR now scans the verified Android ARM64 `CAccidentManager` array directly after GTA's `ReportAccident` call. It matches the exact victim pointer and chooses the nearest eligible record, avoiding the native nearest-accident vertical selection heuristic that could reject a nearby body.
- The accident record layout is checked against AML PSDK: 16 records, each 0x10 bytes on ARM64, with separate `m_bBeingDealtWith` and `m_bHealed` flags.
- When a previously revived pedestrian dies again, the mod clears that exact record's healed flag before re-registration. The treatment reservation and healed state are no longer treated as the same byte.
- Managed Police AI backup officers can be registered by temporarily switching their created-by classification to `PED_GAME` for the synchronous native registration call, then restoring `PED_MISSION` immediately. Their persistent mission ownership is preserved.
- GTA's original `CTaskComplexTreatAccident`, MEDIC animation, and native revive event remain responsible for CPR. No direct health modification is used.
- ARMv7 continues to compile with native CPR disabled because the required native task and accident layouts are only enabled for the verified ARM64 build.
- CI source contracts now check the native record scan, repeat-death healed-state reset, and temporary created-by restoration. In-game verification on Android 2.11.311 is still required.


## Police AI 0.9.125: backup cruiser officers now pass the vehicle-exit guard

- Fixed a reversed `IS_CHAR_IN_ANY_CAR` check in the guarded backup-arrival exit path. The old condition rejected officers precisely because they were correctly seated inside the response cruiser, so `TASK_LEAVE_ANY_CAR` was never issued.
- The exit guard now positively requires a valid, living officer, confirms the GTA any-car condition, and confirms that the officer is seated in the expected backup vehicle before issuing the native exit task.
- Added a standalone policy regression test for seated, unseated, dead, invalid, and wrong-vehicle cases, plus CI source-contract checks.
- The existing 4.5-second retry remains in place for officers whose accepted exit task does not complete. Ride With Me passengers are still protected from forced disembarkation.
- In-game confirmation is still required on GTA SA Android 2.11.311 with SA:COOP. CI verifies the guard logic and both native builds, but cannot simulate actual vehicle-seat task execution.


## Police AI 0.9.127: always-on player police identity

- Added an always-on ambient relationship policy that remains active independently of the Police AI backup controller and its STOP AI control.
- GTA's native 0746 acquaintance opcode now maps standard ambient pedestrian types' relationship toward local PLAYER1 to the corresponding police-style response: COP peds respect the player, gang and criminal types hate the player, dealers dislike the player, and civilian/emergency-service types like the player.
- The policy refreshes periodically so ambient game scripts cannot permanently overwrite the relationship during normal play.
- Mission-specific ped groups (types 24-31), player ped types, and SA:COOP remote player identities are not rewritten.
- Added regression tests for every included/excluded ped type and the always-on refresh policy.
- This is a relationship identity layer, not a change to CJ's native player ped type. GTA's wanted-level and mission-specific hard-coded behavior remains separate. In-game verification is required on GTA SA Android 2.11.311 with SA:COOP.
