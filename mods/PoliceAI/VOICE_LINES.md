# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player remains PEDTYPE_PLAYER, but the speech entity has its own audio-ped-type field. GTA initializes that field from the active model's ped model information, not directly from CPed::m_nPedType. Police AI rebuilds the local player's speech entity from LAPD1 model 280 using the same native StopCurrentSpeech/Initialise pattern used by SA:COOP's player-skin implementation. Context playback now sets both native override-silence and force-audible flags, matching the known-working backup request speech path, while preserving the player's network identity and PEDTYPE_PLAYER classification.

The global contexts used by the mod are:
- 180, CTX_GLOBAL_SEARCH, which maps to CTX_EMG_SEARCH for emergency audio entities.
- 43, CTX_GLOBAL_CHASE_FOOT, which maps to CTX_EMG_CHASE_FOOT for emergency audio entities.
- 184, CTX_GLOBAL_SHOOT_GENERIC, which maps to CTX_EMG_SHOOT_GENERIC for emergency audio entities.

The speech-context lookup table explicitly maps these contexts to unknown entries for PED_TYPE_PLAYER and to emergency-specific entries for PED_TYPE_EMG. This is why checking the runtime audio type after initialization is essential. The 0.9.80 build logs the model ID, initialized state, audio type, voice ID, native Say symbol availability, talking state, vehicle state, measured movement speed, nearby suspect handle, and pending kill response every ten seconds. It also logs when a context is deferred because the player is already talking or when GTA returns no playable sound.

The context IDs and lookup-table behavior are documented in the GTA reverse-engineering reference below. That project is used only to understand the native speech semantics. Its PC addresses and structure offsets are not used for the Android 2.11.311 AML build.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original “Officer in need of backup” phrase is SCRIPT Bank_171, sound 0. GTA's `AE_SCRIPT_SLOT_SOLO_AA` event is ID `36000`. The native `CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent` mapping calculates the bank from the script-slot event range and the sound from the event offset. For ID 36000 this resolves to script bank 171, sound 0. The same event ID is also referenced by the original mission-audio loader.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

When the player requests backup, the preferred path calls `CPed::SayScript(36000, false, true, false)` on the local player. The event is `AE_SCRIPT_SLOT_SOLO_AA`, which maps to SCRIPT Bank_171, sound 0. This uses GTA's native ped speech entity and is intended to make the line audible through the normal speech path. The native `PED/phone_talk` animation still plays for 2.2 seconds on foot. If `CPed::SayScript` cannot be resolved, the mod falls back to native mission-audio opcodes `0x03CF`, `0x03D0`, `0x03D1`, `0x03D2`, and `0x040D`.

## LAPD1 pursuit and combat speech research

The GTA SA speech-context tables identify these native contexts for emergency audio entities:

- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26) for emergency pedestrians.
- `CTX_GLOBAL_SHOOT_GENERIC` is global context 184 and resolves to `CTX_EMG_SHOOT_GENERIC` (13) for emergency pedestrians.

The context definitions and lookup table are available in the open-source GTA SA reverse-engineering project:
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Enums/PedSpeechContexts.h
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h

These values are semantic references for context selection, not permission to reuse PC addresses or offsets. Android 2.11.311 runtime behavior still needs confirmation from the Police AI diagnostic log and in-game testing. In particular, verify that model 280 initialization reports the expected emergency audio type and that CPed::Say returns a non-negative sound ID.


## Native source references

- `CPed::SayScript` dispatches to `m_pedSpeech.AddScriptSayEvent(AE_SCRIPT_SPEECH_PED, ...)`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/Ped.cpp
- Script-slot event 36000 is `AE_SCRIPT_SLOT_SOLO_AA`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Enums/eAudioEvents.h
- The event-to-bank mapping resolves 36000 to script bank 171, sound 0: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/AEAudioUtility.cpp
