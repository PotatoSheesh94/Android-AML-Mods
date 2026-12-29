# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player remains PEDTYPE_PLAYER, but the speech entity has its own audio-ped-type field. GTA initializes that field from the active model's ped model information, not directly from CPed::m_nPedType. Police AI explicitly rebuilds the local player's speech entity from LAPD1 model 280 using the native CAEPedSpeechAudioEntity::Initialise(entity, player) function. It preserves the previous 0x130-byte entity if the model has no valid voice or native initialization fails, matching SA:COOP's player-skin implementation. LAPD1 player context playback passes overrideSilence=true and forceAudible=true so local player silence flags cannot suppress the requested police chatter. SA:COOP's existing AddSayEvent and LoadAndPlaySpeech hooks remain untouched and continue to replicate the resulting native speech event.

The global contexts used by the mod are:
- 45, `CTX_GLOBAL_CHAT`, which maps to `CTX_EMG_CHAT`. GTA's native wander task uses this for walking chatter. The LAPD1 lookup table has a short pool of three CHAT sounds.
- 199, `CTX_GLOBAL_SOLO`, which maps to `CTX_EMG_SOLO`. Police AI alternates this original LAPD1 voice pool with CHAT during ordinary on-foot patrol movement.
- 180, `CTX_GLOBAL_SEARCH`, which maps to `CTX_EMG_SEARCH`. Police AI uses this only when a criminal or gang suspect is nearby and no foot pursuit has been confirmed.
- 43, `CTX_GLOBAL_CHASE_FOOT`, which maps to `CTX_EMG_CHASE_FOOT` for foot-pursuit callouts.
- 220, `CTX_GLOBAL_TARGET`, which maps to `CTX_EMG_TARGET` and is called by `CCopPed::ProcessControl` when an officer has a targeted object. The native gun task also uses this context when a non-player ped aims. Police AI uses it for the confirmed player-attributed kill response.
- 13, `CTX_GLOBAL_ARREST`, which maps to `CTX_EMG_ARREST` and is used by `CTaskSimpleArrestPed` when arresting the player.
- 14, `CTX_GLOBAL_ARREST_CRIM`, which maps to `CTX_EMG_ARREST_CRIM` for the cop's criminal-arrest response.

The native CHAT context has a 15,000 ms repeat interval. Police AI alternates CHAT and SOLO patrol lines after a 16-second minimum movement interval. Successful movement lines do not consume the cooldown when native playback rejects a request. A nearby criminal can trigger the SEARCH callout on its own 24-second cooldown. Foot pursuit remains separate. The chase target is locked while valid, and the chase state remains active while the officer continues running after that target. The native CHASE_FOOT repeat interval is 7,000 ms, while Police AI uses an 8-second minimum spacing.

The context lookup and repeat-time behavior are documented in the GTA reverse-engineering reference below. The source confirms the semantics of the original PC game implementation. SA:COOP's Android 2.11.311 source separately documents the Android speech entity layout and native `CPed::Say` symbol used by this mod. PC addresses and PC structure offsets are not used for the Android 2.11.311 AML build.

The context IDs and lookup-table behavior are documented in the GTA reverse-engineering reference below. That project is used only to understand the native speech semantics. Its PC addresses and structure offsets are not used for the Android 2.11.311 AML build.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original “Officer in need of backup” phrase is SCRIPT Bank_171, sound 0. GTA's `AE_SCRIPT_SLOT_SOLO_AA` event is ID `36000`. The native `CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent` mapping calculates the bank from the script-slot event range and the sound from the event offset. For ID 36000 this resolves to script bank 171, sound 0. The same event ID is also referenced by the original mission-audio loader.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

When the player requests backup, the preferred path calls `CPed::SayScript(36000, true, true, false)` on the local player. The event is `AE_SCRIPT_SLOT_SOLO_AA`, which maps to SCRIPT Bank_171, sound 0. This uses GTA's native ped speech entity and is intended to make the line audible through the normal speech path. The native `PED/phone_talk` animation still plays for 2.2 seconds on foot. If `CPed::SayScript` cannot be resolved, the mod falls back to native mission-audio opcodes `0x03CF`, `0x03D0`, `0x03D1`, `0x03D2`, and `0x040D`.

## LAPD1 pursuit and combat speech research

The GTA SA speech-context tables identify these native contexts for emergency audio entities:

- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26) for emergency pedestrians.
- `CTX_GLOBAL_TARGET` is global context 220 and resolves to `CTX_EMG_TARGET` (20) for emergency pedestrians. The LAPD1 kill response uses this supported context.
- `CTX_GLOBAL_SOLO` is global context 199 and resolves to `CTX_EMG_SOLO` (29).
- `CTX_GLOBAL_SEARCH` is global context 180 and resolves to `CTX_EMG_SEARCH` (21).
- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26).

The context definitions and lookup table are available in the open-source GTA SA reverse-engineering project:
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Enums/PedSpeechContexts.h
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h

These values are semantic references for context selection, not permission to reuse PC addresses or offsets. Android 2.11.311 runtime behavior still needs confirmation from the Police AI diagnostic log and in-game testing. In particular, verify that model 280 initialization reports the expected emergency audio type and that CPed::Say returns a non-negative sound ID.


## Native police speech behavior

- `CTaskComplexWander` uses `CTX_GLOBAL_CHAT` while walking: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Tasks/TaskTypes/TaskComplexWander.cpp
- `CCopPed::ProcessControl` uses `CTX_GLOBAL_TARGET` when an officer has a targeted object: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/CopPed.cpp
- `CTaskSimpleArrestPed` uses `CTX_GLOBAL_ARREST` during a player arrest: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Tasks/TaskTypes/TaskSimpleArrestPed.cpp
- Global context mappings and native repeat intervals: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h
- SA:COOP Android native speech hook and camera-distance behavior: https://github.com/Karimov-Akbar/sa-coop-android/blob/4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8/src/android/features/ped-speech/PedSpeech.cpp

## Native source references

- `CPed::SayScript` dispatches to `m_pedSpeech.AddScriptSayEvent(AE_SCRIPT_SPEECH_PED, ...)`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/Ped.cpp
- Script-slot event 36000 is `AE_SCRIPT_SLOT_SOLO_AA`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Enums/eAudioEvents.h
- The event-to-bank mapping resolves 36000 to script bank 171, sound 0: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/AEAudioUtility.cpp


## Persistent chase callouts (0.9.156)

The previous chase detector required the officer to gain distance on the same suspect on every sample. That was too strict. A suspect can slow down, turn, or briefly create distance during a continuous pursuit. Police AI now confirms the chase using the original closing-sprint samples, locks that suspect handle, and keeps the chase context active while the officer continues running after that live target. It allows a short 2.5-second pace-change grace period, but clears the chase if the target is no longer valid or the officer stops pursuing. The native lookup table gives `CTX_GLOBAL_CHASE_FOOT` a 7-second repeat interval. The mod keeps a 10-second minimum spacing and retries rejected native requests without consuming the successful-callout cooldown.


## Player movement audibility and native speech initialization (0.9.157)

The LAPD1 player ped uses the native `CTX_GLOBAL_CHAT` context (45), which resolves to `CTX_EMG_CHAT`. The player-controlled ped now calls the native speech function with `overrideSilence=true` and `forceAudible=true`. These flags bypass ambient/player silence suppression while keeping the selected voice context calm. The same CHAT context is eligible during ordinary on-foot movement from 0.15 m/s up to 7.0 m/s, so walking, wandering, and running no longer go silent simply because the player is moving faster than a walk. Confirmed pursuits continue to use the separate `CTX_GLOBAL_CHASE_FOOT` context (43). Chase confirmation now requires two closing samples over at least 400 ms with a modest closing-speed threshold, reducing missed pursuits caused by noisy position samples. The native CHAT context repeat is 15 seconds, and the mod retries after 18 seconds.


## Native player speech entity rebuild (0.9.157)

The silence root cause was that changing the local player's model did not reliably rebuild the embedded CAEPedSpeechAudioEntity. The old code only inspected the existing entity and returned early if it was uninitialized or still contained CJ's previous voice mapping. It never initialized the entity from LAPD1 model 280. Police AI now resolves the exact Android 2.11.311 symbol `CAEPedSpeechAudioEntity::Initialise(CEntity*)` and calls it with the speech entity at CPed+0x340 and the local player ped. This follows SA:COOP's verified player-skin implementation. The mod stops an active line first, backs up 0x130 bytes, runs the native initializer, and verifies initialized=1, audio type PED_TYPE_EMG (1), and voice ID VOICE_EMG_LAPD1 (13). If validation fails, the complete previous speech entity is restored. No guessed constructor, manual voice ID write, or unverified structure mutation is used.


## Native speech eligibility and context validation (0.9.158)

The 0.9.157 runtime log confirmed that model 280 was initialized as emergency audio type 1 with LAPD1 voice 13, but `CPed::Say` still returned -1. The native Android speech implementation has a second independent gate: `CAEPedSpeechAudioEntity::I_AddSayEvent` rejects requests whenever `m_IsSpeechForScriptsDisabled` is set. The existing `overrideSilence=true` argument only bypasses `m_IsSpeechDisabled`. It does not bypass the script-speech-disabled flag.

Police AI 0.9.158 resolves and calls the native `EnablePedSpeechForScriptSpeech` method on the local player's speech entity before each LAPD1 request. It validates requested contexts against the verified LAPD1 context set. `CanPedSayGlobalContext` is a reverse-engineering helper and is not an exported Android game symbol, so Police AI does not attempt to resolve it. Rejection diagnostics report the script-speech-disabled flag, normal speech-disabled flag, global all-speech-disabled state, widescreen state, voice mapping, and context availability.

The previous post-kill request used global context 184 (`CTX_GLOBAL_SHOOT_GENERIC`). The reference emergency voice table has no LAPD1 recording for `CTX_EMG_SHOOT_GENERIC`, so this request could never succeed. It now uses global context 220 (`CTX_GLOBAL_TARGET`), whose `CTX_EMG_TARGET` lookup contains LAPD1 recordings. Walking chatter uses global context 45, additional patrol lines use 199, nearby-suspect search uses 180, and foot pursuit uses 43.

Reference behavior and structure:
- `I_AddSayEvent` checks `m_IsSpeechForScriptsDisabled` independently of `overrideSilence`.
- `EnablePedSpeechForScriptSpeech` clears that specific gate when the entity is initialized.
- The verified LAPD1 context set is checked locally. No nonexistent `CanPedSayGlobalContext` Android symbol is resolved.
- SA:COOP's Android speech bridge continues to own the AddSayEvent and LoadAndPlaySpeech hooks. Police AI does not install competing hooks.

These changes are source-verified against the Android 2.11.311 speech bridge and the reference speech lookup tables. CI can verify compilation and source contracts, but audible playback still requires an in-game test on the target device.


### Native CHAT frame gate correction (0.9.158)

The Android native `CPed::Say` path has an additional special case for `CTX_GLOBAL_CHAT` (45). It rejects the request unless `CTimer::GetFrameCounter() % 64 == 0` and no ped or player conversation is active. The old mod attempted this context only once every 18 seconds. If those attempts repeatedly landed outside the permitted frame, every request returned -1 even though the LAPD1 voice table contains valid EMG_CHAT recordings.

Police AI retries rejected CHAT requests after 80 ms rather than waiting 1.8 seconds. This gives the native 64-frame gate repeated opportunities to accept the request. The later 0.9.159 patrol loop alternates CHAT and SOLO so the same three CHAT lines are not the only movement dialogue. Chase and target contexts keep the longer rejection retry because they do not use this CHAT-specific frame gate.


## Patrol voice rotation and pursuit target detection (0.9.159)

The 0.9.158 runtime log showed that the speech backend was working, but normal walking chatter only produced the small LAPD1 `EMG_CHAT` pool. Police AI 0.9.159 alternates global context 45 (`EMG_CHAT`) with global context 199 (`EMG_SOLO`) during walking, wandering, and running. The original LAPD1 lookup table contains three CHAT sounds and eleven SOLO sounds, providing a larger pool of original GTA dialogue without adding custom audio or changing the player voice.

When a criminal or gang suspect is nearby but no foot pursuit is active, Police AI can also play the native global context 180 (`EMG_SEARCH`) callout. It has its own cooldown and does not replace the normal patrol rotation.

The uploaded 0.9.158 runtime log consistently reported `suspect=-1` during movement. The old scanner only considered ped types classified as criminals or gang members. It therefore missed ordinary civilian NPCs that the player was actively fighting or shooting. The 0.9.159 scanner now also accepts a non-police NPC when the player has a native fight or gun task targeting it, when the NPC is targeting the player, or when native damage attribution confirms either side of the fight. An actively engaged target is prioritized over an unrelated nearby gang member.

Foot pursuit can now confirm after a short continuous run toward an actively engaged target without requiring the officer to gain distance on every sample. This covers a fleeing NPC that maintains a similar pace. Criminal and gang suspects that are not directly engaged still use the existing closing-distance confirmation. Once confirmed, the locked target continues to receive original `EMG_CHASE_FOOT` lines at an 8-second minimum interval.

CI can verify the source contracts and both Android ABIs can be built, but audible patrol rotation and chase callouts still require an in-game test on GTA SA Android 2.11.311 with SA:COOP.
