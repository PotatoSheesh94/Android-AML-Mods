# Native LAPD1 voice

LAPD1 (ped model 280) is defined by the original GTA SA data as a COP ped with the SWAT animation group and the `VOICE_EMG_LAPD1` emergency voice group.

This mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Police speech is left to the game's original pedestrian speech and AI events, which select voice clips from the ped's assigned voice group.

The player character is a player-ped. GTA SA may initialize its speech-audio entity when the player ped is first constructed, rather than whenever its skin changes. The Android 2.11.311-specific reinitialization entry point still needs to be verified before changing the player's speech entity safely. Do not substitute PC executable offsets for Android addresses.
