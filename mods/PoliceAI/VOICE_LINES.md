# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their model.

**Crash-isolation build:** the local player's speech entity is deliberately left untouched. The previous attempt to refresh the player speech entity at runtime has been disabled while investigating the reported crash in the game's `CPad::GetSteeringMode` touch-input path. This build does not claim that the local player's voice has switched from CJ's original voice.

No Rockstar audio files are extracted or redistributed.
