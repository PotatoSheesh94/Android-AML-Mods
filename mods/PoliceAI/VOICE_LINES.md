# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is currently left untouched. The previous manual speech-entity reinitialization attempt was removed because its object lifetime and Android 2.11.311 layout were not verified. The player's LAPD1-specific voice is therefore not yet confirmed. Do not treat the backup officers' native voice as proof that the player speech entity has switched voice groups.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The original game contains the LSPD line “Officer in need of backup” in its emergency pedestrian voice content. The audio-bank listing identifies LSPD voice banks `SPC_EA` Bank 014 through 021, but the exact native trigger or speech-table mapping for a player-controlled LAPD1 ped has not yet been verified. The mod does not trigger an unverified audio-table ID or play a different line as a substitute. When the player requests backup on foot, the mod now plays the original GTA SA `PED/phone_talk` animation for 2.2 seconds. It is a visual phone-call gesture only. It does not claim to trigger the LSPD spoken backup phrase.
