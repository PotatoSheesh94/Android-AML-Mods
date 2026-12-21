# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Native pedestrian speech and AI events select the original clips from each ped's assigned voice group.

The local player ped is initialized once by the game, so changing its model alone can leave CJ's original speech entity attached. The mod now refreshes the player's speech entity using the Android 2.11.311 native symbols:

- `CAEPedSpeechAudioEntity::StopCurrentSpeech`
- `CAEPedSpeechAudioEntity::Initialise(CEntity*)`
- Player ped speech entity offset: `0x340`
- Speech initialized flag: `0xB8`
- Voice type and voice IDs: `0xBA` and `0xBC`

The code preserves the prior speech entity if the selected model has no voice. Switching away from LAPD1 refreshes the entity for the new model. These offsets and symbols are cross-checked against the Android 2.11.311 implementation in `Karimov-Akbar/sa-coop-android`. No Rockstar audio files are extracted or redistributed.
