# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player remains PEDTYPE_PLAYER, but the speech entity has its own audio-ped-type field. GTA initializes that field from the active model's ped model information, not directly from CPed::m_nPedType. Police AI explicitly rebuilds the local player's speech entity from LAPD1 model 280 using the native CAEPedSpeechAudioEntity::Initialise(entity, player) function. It preserves the previous 0x130-byte entity if the model has no valid voice or native initialization fails, matching SA:COOP's player-skin implementation. LAPD1 player context playback passes overrideSilence=true and forceAudible=true so local player silence flags cannot suppress the requested police chatter. SA:COOP's existing AddSayEvent and LoadAndPlaySpeech hooks remain untouched and continue to replicate the resulting native speech event.

The global contexts used by the mod are:
- 45, `CTX_GLOBAL_CHAT`, which maps to `CTX_EMG_CHAT` for emergency audio entities. This is the native walking chatter context. `CTaskComplexWander::CreateNextSubTask` calls `ped->Say(CTX_GLOBAL_CHAT)` when the movement state is walking or slower.
- 43, `CTX_GLOBAL_CHASE_FOOT`, which maps to `CTX_EMG_CHASE_FOOT` for emergency audio entities.
- 220, `CTX_GLOBAL_TARGET`, which maps to `CTX_EMG_TARGET` and is called by `CCopPed::ProcessControl` when the officer has a targeted object. The native gun task also uses this context when a non-player ped aims.
- 13, `CTX_GLOBAL_ARREST`, which maps to `CTX_EMG_ARREST` and is used by `CTaskSimpleArrestPed` when arresting the player.
- 14, `CTX_GLOBAL_ARREST_CRIM`, which maps to `CTX_EMG_ARREST_CRIM` for the cop's criminal-arrest response.
- 184, `CTX_GLOBAL_SHOOT_GENERIC`, which maps to `CTX_EMG_SHOOT_GENERIC` for the confirmed player-attributed kill response.

The walking chatter context has a native 15,000 ms repeat interval. Police AI retries it after 18 seconds during on-foot movement, including walking and running, but not while a confirmed pursuit is active. Foot pursuit remains separate and requires a sustained closing sprint toward the same suspect. Once confirmed, the pursuit target is locked and the chase state remains active while the officer continues running after that same live suspect. Brief changes in the suspect's pace no longer cancel the pursuit. The state clears when the target is lost or the officer stops pursuing. Chase callouts are retried using the native 7,000 ms repeat interval for `CTX_GLOBAL_CHASE_FOOT`, with the mod's 10-second minimum spacing. Combat and arrest contexts are not used for ordinary movement.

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
- `CTX_GLOBAL_SHOOT_GENERIC` is global context 184 and resolves to `CTX_EMG_SHOOT_GENERIC` (13) for emergency pedestrians.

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

Police AI 0.9.158 resolves and calls the native `EnablePedSpeechForScriptSpeech` method on the local player's speech entity before each LAPD1 request. It also resolves `CanPedSayGlobalContext` and checks whether the active LAPD1 voice has a recording for the requested global context before submitting it. Rejection diagnostics now report the script-speech-disabled flag, normal speech-disabled flag, global all-speech-disabled state, widescreen state, voice mapping, and context availability.

The previous post-kill request used global context 184 (`CTX_GLOBAL_SHOOT_GENERIC`). The reference emergency voice table has no LAPD1 recording for `CTX_EMG_SHOOT_GENERIC`, so this request could never succeed. It now uses global context 220 (`CTX_GLOBAL_TARGET`), whose `CTX_EMG_TARGET` lookup contains LAPD1 recordings. Walking chatter remains global context 45 and foot pursuit remains global context 43.

Reference behavior and structure:
- `I_AddSayEvent` checks `m_IsSpeechForScriptsDisabled` independently of `overrideSilence`.
- `EnablePedSpeechForScriptSpeech` clears that specific gate when the entity is initialized.
- `CanPedSayGlobalContext` verifies that the selected audio type and voice have a usable phrase for a context.
- SA:COOP's Android speech bridge continues to own the AddSayEvent and LoadAndPlaySpeech hooks. Police AI does not install competing hooks.

These changes are source-verified against the Android 2.11.311 speech bridge and the reference speech lookup tables. CI can verify compilation and source contracts, but audible playback still requires an in-game test on the target device.


### Native CHAT frame gate correction (0.9.158)

The Android native `CPed::Say` path has an additional special case for `CTX_GLOBAL_CHAT` (45). It rejects the request unless `CTimer::GetFrameCounter() % 64 == 0` and no ped or player conversation is active. The old mod attempted this context only once every 18 seconds. If those attempts repeatedly landed outside the permitted frame, every request returned -1 even though the LAPD1 voice table contains valid EMG_CHAT recordings.

Police AI now retries rejected CHAT requests after 80 ms rather than waiting 1.8 seconds. This gives the native 64-frame gate repeated opportunities to accept the request while retaining the normal 18-second successful-line cooldown. Chase and target contexts keep the longer rejection retry because they do not use this CHAT-specific frame gate.
