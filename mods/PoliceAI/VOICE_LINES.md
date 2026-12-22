# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is initialized from LAPD1 model 280 while the player remains PEDTYPE_PLAYER. On GTA SA Android 2.11.311, CPed::m_pedSpeech is at +0x340 and occupies 0x130 bytes. Its initialized flag is +0xB8, voice type +0xBA, and voice ID +0xBC. These offsets match SA:COOP's native speech synchronization and player-model speech initialization implementation. The initializer symbol is `_ZN23CAEPedSpeechAudioEntity10InitialiseEP7CEntity`, matching SA:COOP's `CopyPed.cpp`. The earlier Police AI offsets (+0x294, size 0x100) and `EP8CEntity` initializer symbol were incorrect for this target and have been removed. For the backup request phrase, the mod now resolves the native `CPed::SayScript` method (`_ZN4CPed9SayScriptEihhh`) and requests the original scripted speech event 36000 with forced audibility. This is a direct native ped-speech request, not a fabricated audio file. The symbol is optional at runtime. If it cannot be resolved, the mod retains the mission-audio-slot fallback.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original “Officer in need of backup” phrase is SCRIPT Bank_171, sound 0. GTA's `AE_SCRIPT_SLOT_SOLO_AA` event is ID `36000`. The native `CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent` mapping calculates the bank from the script-slot event range and the sound from the event offset. For ID 36000 this resolves to script bank 171, sound 0. The same event ID is also referenced by the original mission-audio loader.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

When the player requests backup, the default `VoiceMode=say_script` path calls `CPed::SayScript(36000, false, true, false)` on the local player. The event is `AE_SCRIPT_SLOT_SOLO_AA`, which maps to SCRIPT Bank_171, sound 0. This uses GTA's native ped speech entity and plays locally through the normal speech path. The native `PED/phone_talk` animation still plays for 2.2 seconds on foot. Setting `VoiceMode=mission_audio` in `[PoliceAI]` (or if `CPed::SayScript` cannot be resolved) uses the native mission-audio opcodes `0x03CF`, `0x03D0`, `0x03D1`, `0x03D2`, and `0x040D`, which SA:COOP's `MissionSpeech.cpp` synchronizes across nearby co-op players. Both paths strictly use original GTA SA audio event `36000`.

## LAPD1 relaxed patrol speech

The local player uses the native global `CTX_GLOBAL_SOLO` context (199) for ambient patrol comments while walking or wandering on foot. This is intentionally separate from `CTX_GLOBAL_CHASE_FOOT` (43), which is reserved for an actual foot pursuit. Playback is throttled, and the mod does not fabricate or redistribute dialogue.

## LAPD1 pursuit and combat speech research

The GTA SA speech-context tables identify these native contexts for emergency pedestrians:

- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26) for emergency pedestrians.
- `CTX_GLOBAL_SHOOT_GENERIC` is global context 184 and resolves to `CTX_EMG_SHOOT_GENERIC` (13) for emergency pedestrians.

The context definitions and lookup table are available in the open-source GTA SA reverse-engineering project:
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Enums/PedSpeechContexts.h
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h

These values are research references, not implemented calls. They do not prove that the local LAPD1 player, whose ped type remains `PEDTYPE_PLAYER`, will resolve to the emergency LAPD1 voice table. The Android 2.11.311 speech-call entry point and player speech-entity mapping still need verification before enabling these contexts. Do not call an unverified PC address or assume that a voice-group enum alone selects the intended audio.


## Native source references

- `CPed::SayScript` dispatches to `m_pedSpeech.AddScriptSayEvent(AE_SCRIPT_SPEECH_PED, ...)`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/Ped.cpp
- Script-slot event 36000 is `AE_SCRIPT_SLOT_SOLO_AA`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Enums/eAudioEvents.h
- The event-to-bank mapping resolves 36000 to script bank 171, sound 0: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/AEAudioUtility.cpp
