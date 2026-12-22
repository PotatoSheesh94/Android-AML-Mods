# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is initialized from model 280, then its audio-only voice routing is explicitly set to `PED_TYPE_EMG` and `VOICE_EMG_LAPD1` (voice ID 223). This is separate from the gameplay ped type. The player remains `PEDTYPE_PLAYER`, and the mod does not change player networking, combat classification, or wanted-level behavior. Native `CPed::Say` global contexts are then translated through the emergency-ped speech lookup to the original LAPD1 samples. The native `CPed::SayScript` path remains available for the backup request phrase.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original “Officer in need of backup” phrase is SCRIPT Bank_171, sound 0. GTA's `AE_SCRIPT_SLOT_SOLO_AA` event is ID `36000`. The native `CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent` mapping calculates the bank from the script-slot event range and the sound from the event offset. For ID 36000 this resolves to script bank 171, sound 0. The same event ID is also referenced by the original mission-audio loader.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

When the player requests backup, the preferred path calls `CPed::SayScript(36000, false, true, false)` on the local player. The event is `AE_SCRIPT_SLOT_SOLO_AA`, which maps to SCRIPT Bank_171, sound 0. This uses GTA's native ped speech entity and is intended to make the line audible through the normal speech path. The native `PED/phone_talk` animation still plays for 2.2 seconds on foot. If `CPed::SayScript` cannot be resolved, the mod falls back to native mission-audio opcodes `0x03CF`, `0x03D0`, `0x03D1`, `0x03D2`, and `0x040D`.

## LAPD1 pursuit and combat speech research

The GTA SA speech-context tables identify these native contexts for emergency pedestrians:

- `CTX_GLOBAL_SEARCH` is global context 180 and resolves to `CTX_EMG_SEARCH` for emergency pedestrians.
- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26) for emergency pedestrians.
- `CTX_GLOBAL_SHOOT_GENERIC` is global context 184 and resolves to `CTX_EMG_SHOOT_GENERIC` (13) for emergency pedestrians.

The context definitions and lookup table are available in the open-source GTA SA reverse-engineering project:
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Enums/PedSpeechContexts.h
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h

The implementation routes the player's speech audio entity through the emergency voice lookup by setting its audio voice type to `PED_TYPE_EMG` and voice ID to `VOICE_EMG_LAPD1` (223) after native initialization. It does not change the player's gameplay ped type. The `Say` call requests forced audibility and logs the returned sound ID or a rejected context. The kill response uses context 184, not context 182. Context 182 is `CTX_GLOBAL_SHOOT`, which has no emergency-ped mapping in the native lookup table.

The native source references establish the desktop GTA SA context table and voice identifiers. ARM64 and ARMv7 CI can verify compilation, but actual playback still needs an in-game check on GTA SA Android 2.11.311 with SA:COOP.

## Native source references

- `CPed::SayScript` dispatches to `m_pedSpeech.AddScriptSayEvent(AE_SCRIPT_SPEECH_PED, ...)`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/Ped.cpp
- Script-slot event 36000 is `AE_SCRIPT_SLOT_SOLO_AA`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Enums/eAudioEvents.h
- The event-to-bank mapping resolves 36000 to script bank 171, sound 0: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/AEAudioUtility.cpp
