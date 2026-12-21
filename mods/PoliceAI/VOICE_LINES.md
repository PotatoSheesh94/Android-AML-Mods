# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is currently left untouched. The previous manual speech-entity reinitialization attempt was removed because its object lifetime and Android 2.11.311 layout were not verified. The player's LAPD1-specific voice is therefore not yet confirmed. Do not treat the backup officers' native voice as proof that the player speech entity has switched voice groups.

No Rockstar audio files are extracted or redistributed.


## Backup request phrase status

The exact phrase “Officer need a backup” has not yet been mapped to a verified GTA San Andreas native speech-table entry or LAPD1 voice clip. `VOICE_EMG_LAPD1` identifies the emergency voice group but does not, by itself, identify a specific spoken phrase. The mod therefore does not trigger an unverified audio-table ID or play a different line as a substitute.
