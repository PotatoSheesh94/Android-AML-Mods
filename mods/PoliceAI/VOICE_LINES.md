# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is currently left untouched. The previous manual speech-entity reinitialization attempt was removed because its object lifetime and Android 2.11.311 layout were not verified. The player's LAPD1-specific voice is therefore not yet confirmed. Do not treat the backup officers' native voice as proof that the player speech entity has switched voice groups.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original game has a dedicated mission-audio entry for “Officer in need of backup”. The open-source MTA SFX browser catalog maps that description to mission-audio ID `36000`. The original `IMPND` mission script independently references that exact ID in its mission-audio load call, confirming that 36000 is a real mission-audio ID used by GTA SA and not the bank number 171.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

When the player requests backup, the mod requests mission-audio ID `36000` through native opcode `0x03CF` using the required raw opcode argument order: slot first, audio ID second. This order matters. The earlier implementation reversed those arguments, which prevented the intended clip from loading. It checks the original game's four mission-audio slots (1 through 4) and only reserves a slot that reports no loaded audio. It waits asynchronously with `0x03D0`, plays the line with `0x03D1`, checks completion with `0x03D2`, and releases its reserved slot with `0x040D`. If every slot remains occupied, the request is skipped rather than interrupting another script's audio. The original `PED/phone_talk` animation still plays for 2.2 seconds on foot. The mod does not bundle or redistribute Rockstar audio.

## LAPD1 pursuit and combat speech research

The GTA SA speech-context tables identify these native contexts for emergency pedestrians:

- `CTX_GLOBAL_CHASE_FOOT` is global context 43 and resolves to `CTX_EMG_CHASE_FOOT` (26) for emergency pedestrians.
- `CTX_GLOBAL_SHOOT_GENERIC` is global context 184 and resolves to `CTX_EMG_SHOOT_GENERIC` (13) for emergency pedestrians.

The context definitions and lookup table are available in the open-source GTA SA reverse-engineering project:
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Enums/PedSpeechContexts.h
- https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/Entities/PedSpeechAudioEntityLUTs.inc.h

These values are research references, not implemented calls. They do not prove that the local LAPD1 player, whose ped type remains `PEDTYPE_PLAYER`, will resolve to the emergency LAPD1 voice table. The Android 2.11.311 speech-call entry point and player speech-entity mapping still need verification before enabling these contexts. Do not call an unverified PC address or assume that a voice-group enum alone selects the intended audio.
