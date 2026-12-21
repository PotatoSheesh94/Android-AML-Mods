# LAPD1 Native Police Behavior

**Mod version:** 0.5.4

An AML mod for GTA San Andreas Android Classic 2.11.311. LAPD1 is model 280. The goal is to keep police behavior, weapons, animations, and speech inside the original GTA SA systems.

## Target and player control

- Package: `com.rockstargames.gtasa`
- Version: `2.11.311`
- Game library: `libGame.so`
- Runtime gameplay remains ARM64-only until the exact ARMv7 game build is verified.
- LAPD1 is checked by model ID 280.
- The local player remains directly controlled. The mod does not take over movement, camera, aiming, shooting, or vehicle controls.
- The local player always remains `PEDTYPE_PLAYER`. When Police AI is enabled, the mod grants the player the native nightstick and Colt .45 once per player ped, then restores the weapon that was selected before the grant. This means unarmed stays selected if it was selected, and weapon switching remains manual.
- The player remains `PEDTYPE_PLAYER`. While Police AI is enabled, the mod updates each living pedestrian's native relationship toward `PEDTYPE_PLAYER` to respect. It clears the other four relationship categories so hostile gangs do not keep treating the player as an enemy. Original relationship masks are saved and restored when Police AI is disabled. The acquaintance field offset used for the snapshot is `0x63C`, from the AML PSDK's Android ARM64 layout. That PSDK documents Android 2.10, so the exact field offset still needs in-game validation on 2.11.311.

## LAPD1 wanted-level and pedestrian response

- While the player uses LAPD1 model 280, the mod sets GTA's maximum wanted level to zero and repeatedly clears the current wanted level. Crime reports therefore cannot produce a wanted star while this protection is active.
- The mod uses GTA's native wanted-level script commands. It does not add a custom crime detector or custom wanted system. When the player changes away from LAPD1 or the mod unloads, the normal six-star ceiling is restored.
- No player ped-type mutation is performed. Relationship changes use native `SET_RELATIONSHIP` (`0x0746`) and `CLEAR_RELATIONSHIP` (`0x0747`) script commands. The separate gang 'Where are you from?' scripted conversation may still play because it is not controlled by the relationship masks.

## Native police loadout and animation

- The player and backup LAPD1 officers receive the original GTA SA nightstick (weapon 3) and Colt .45 (weapon 22) with a very large ammunition reserve. The player keeps the previously selected weapon and manually chooses when to equip either police weapon. The game handles weapon selection, aiming, firing, and weapon animations.
- LAPD1 uses the game's SWAT animation group from its original model definition. No replacement aiming or firing animation is injected.
- While model 280 is active, the mod assigns the player's Colt .45 the native hidden COP weapon-skill level (skill 3) through `CPed::SetWeaponSkill`. GTA's weapon system then selects the original `colt_cop` animation set for pistol aiming and firing. The player's original Colt skill is saved and restored when the player changes away from LAPD1 or the mod unloads. This does not play scripted animations over the player's controls, change the player's ped type, or alter the animation handling of other weapons.
- Backup officers use LAPD1 model 280 and native COP pedestrian type. The cruiser is created on a distant GTA car-path node, and candidate spawn points are rejected if they are on-screen, on another height level, or too far from a valid road path. The car is also configured to avoid level transitions so it does not try to use stair or pedestrian paths. GTA creates the driver directly in the cruiser and creates each passenger directly in an assigned passenger seat using native in-car pedestrian creation commands. If the game has not registered a seat occupant yet, the mod retries the native seat-entry task and keeps the cruiser response pending. It never changes a delayed vehicle response into an on-foot response, and the driver is not ordered to move until every created officer is seated. The cruiser doors are fully unlocked for both player and NPC access and its emergency siren is enabled during the response. The driver receives one native `TASK_CAR_DRIVE_TO_COORD` order toward the closest road node near the player, with the correct vehicle-model argument, 25.0 cruise speed, and native `DRIVINGMODE_PLOUGHTHROUGH` style 3. This ignores traffic lights and drives through rather than steering around traffic, pedestrians, and obstacles. It is intentionally an aggressive emergency response and can cause collisions or get stuck if the route is blocked. The order is not repeatedly reset, which avoids vehicle route jitter. Arrival is checked using GTA's native vehicle-coordinate opcode against the road destination, not an assumed pedestrian memory layout for the vehicle object. Officers stay inside until the cruiser reaches the road node, then leave normally and use GTA's native pedestrian follow task to reach the player. The siren turns off after arrival. No officer is warped into the cruiser or teleported to the player.

## Controls

- **POLICE AI** enables or disables the LAPD1 officer support behavior.
- **STOP AI** removes officers created by this mod.
- **CALL BACKUP** sends a native GTA police vehicle with 2, 3, or 4 LAPD1 officers. Nearby criminal-type pedestrians determine the initial response size. Zero or one nearby criminal requests two officers, two request three, and three or more request four. The same original four-seat LSPD cruiser (model 596) carries all response sizes. Vehicle backup is requested outdoors.
- **JOIN TEAM** asks the officers to stay with your position. When you drive a vehicle, officers on foot automatically use GTA's native passenger-entry task to board available seats. Passenger entry uses the native timeout-then-seat-index argument order. The timeout is 10 seconds and each officer receives a reserved available passenger seat, preventing two officers from trying to use the same seat. When an NPC nearby is shooting or has damaged the player, assigned officers switch to GTA's native on-foot combat task and engage that attacker.
- **LEAVE TEAM** asks the officers to hold their current positions.
- **EDIT BUTTONS** moves and saves the overlay controls.

The overlay intentionally contains only these basic controls. Custom patrol, arrest, pursuit, traffic-control, TTS, and voice-volume features are not part of the intended feature set.

## Native speech

The mod does not use Android TextToSpeech or custom written dialogue. The local player's speech entity is still left untouched because the verified Android 2.11.311 speech-entity refresh path has not yet been established. Backup LAPD1 peds rely on the voice group assigned by their original model definition. Therefore the player's LAPD1-specific voice is not yet confirmed. No Rockstar audio is extracted, copied, or redistributed.

## Diagnostics and build

Diagnostics are written to `Download/policeai.log` when Android permits access. The native crash logger also records fatal `SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGILL`, and `SIGFPE` signals, including the signal number, fault address, process ID, and thread ID, before handing the signal back to the previous handler. This is a crash marker, not a full tombstone or native stack trace. The `CRunningScript::Process` update hook has a re-entry guard. Relationship snapshots use the AML PSDK's Android ARM64 acquaintance layout at offset `0x63C`, while relationship changes themselves go through GTA's native script opcodes. The PSDK layout is documented for Android 2.10, so the acquaintance offset still needs runtime confirmation on the exact 2.11.311 build. The emergency driving style and passenger task argument order are native GTA behavior. Device testing and a fresh log are still required.


## Backup call animation and voice

- When the player successfully requests backup on foot, Police AI plays the original GTA SA `PED/phone_talk` phone-conversation animation for 2.2 seconds. The `PED` animation block is requested when Police AI is enabled.
- The animation is skipped while the player is in a vehicle so manual driving controls are not interrupted.
- This is a visual phone-call gesture. It does not trigger the original LSPD spoken line “Officer in need of backup”. The phrase exists in the original emergency pedestrian audio content, but its exact native trigger or speech-table mapping for a player-controlled LAPD1 ped remains unverified.
- No dedicated radio-call gesture has been verified in the original `COP_AMBIENT` set. `Coplook_watch` is a watch-checking animation and is not used.
