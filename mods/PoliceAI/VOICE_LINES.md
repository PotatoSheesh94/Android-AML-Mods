# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is currently left untouched. The previous manual speech-entity reinitialization attempt was removed because its object lifetime and Android 2.11.311 layout were not verified. The player's LAPD1-specific voice is therefore not yet confirmed. Do not treat the backup officers' native voice as proof that the player speech entity has switched voice groups.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original game has a dedicated mission-audio entry for “Officer in need of backup”. The open-source MTA SFX browser catalog maps that description to mission-audio ID `36000`. The original `IMPND` mission script independently loads that exact ID with `Audio.LoadMissionAudio(36000, 4)`, confirming that 36000 is a real mission-audio ID used by GTA SA and not the bank number 171.

Sources checked:
- MTA resource catalog: `multitheftauto/mtasa-resources/[gameplay]/sfxbrowser/sfxBrowser_data.lua`, which labels mission audio 36000 as “Officer in need of backup”.
- Decompiled original mission script: `Tornamic/CoopAndreas/scm/scripts/IMPND.txt`, which calls `Audio.LoadMissionAudio(36000, 4)`.

The mod currently plays the original GTA SA `PED/phone_talk` animation for 2.2 seconds when the player requests backup on foot. The audio ID is now identified, but it is not yet wired into the mod. Mission-audio slots are shared with the game's own scripts, so blindly taking slot 4 could interrupt mission dialogue or other audio. A safe implementation must reserve an unused mission-audio slot, wait asynchronously for ID 36000 to load, play it, then release only the slot it reserved. No unverified speech-table ID or substitute line is used.
