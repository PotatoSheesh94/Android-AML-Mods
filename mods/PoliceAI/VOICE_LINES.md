# Native LAPD1 voice

LAPD1 (ped model 280) uses the original GTA SA `VOICE_EMG_LAPD1` emergency voice group through its original model definition.

The mod does not synthesize replacement dialogue. Android TextToSpeech, custom dialogue strings, and bundled Rockstar audio are not used. Backup LAPD1 pedestrians rely on the native voice group assigned by their original model definition.

The local player's speech entity is rebuilt from the active player model using GTA's native `CAEPedSpeechAudioEntity::Initialise` method. This lets LAPD1 model 280 use its own original emergency voice configuration while the gameplay ped type remains `PEDTYPE_PLAYER`. For the backup request phrase, the mod resolves the native `CPed::SayScript` method (`_ZN4CPed9SayScriptEihhh`) and requests the original scripted speech event 36000 with forced audibility. This is a direct native ped-speech request, not a fabricated audio file. The symbol is optional at runtime. If it cannot be resolved, the mod retains the mission-audio-slot fallback.

No Rockstar audio files are extracted or redistributed.


## LAPD1 player patrol, pursuit, and combat speech

The local player uses the original GTA SA voice group assigned to LAPD1 model 280. The player remains `PEDTYPE_PLAYER`. The speech entity is rebuilt from model 280 using the native `CAEPedSpeechAudioEntity::Initialise` method.

The mobile layout is different from the desktop layout. SA:COOP's `CopyPed::OurSpeechOf` implementation verifies the Android speech entity at `CPed + 0x340`, with initialized at `+0xB8`, audio type at `+0xBA`, and voice ID at `+0xBC`. The correct Android symbol is `_ZN23CAEPedSpeechAudioEntity10InitialiseEP7CEntity`. The old implementation used desktop-style offsets and a mismatched symbol, so the local player's speech entity was not being initialized at the correct mobile address.

After initialization, Police AI verifies audio type `PED_TYPE_EMG` (1) and voice `VOICE_EMG_LAPD1` (13). If the model does not initialize with those values, the mod does not claim that LAPD1 speech is ready. The gameplay ped type is never changed.

The mod requests original native GTA speech contexts through `CPed::Say`:

- `CTX_GLOBAL_SOLO` (199) while walking at a relaxed pace. GTA's native global speech lookup maps this to the dedicated `CTX_EMG_SOLO` emergency voice context. This is the solo/walking comment category, rather than chat or search dialogue. Patrol comments have a 30-second cooldown.
- `CTX_GLOBAL_CHASE_FOOT` (43) for foot-pursuit comments when a nearby criminal or gang member is detected and the player is moving quickly.
- `CTX_GLOBAL_SHOOT_GENERIC` (184) after a pedestrian death is confirmed as caused by the local player.

Chase and kill requests use forced audibility. The mod logs whether GTA rejects a context or returns a queued sound ID. Patrol, chase, and kill cooldowns advance only after GTA accepts the request. The native solo/walking context is selected for calm patrol, while chat and search contexts are deliberately avoided.

In SA:COOP, the native ped speech system is hooked by the multiplayer client. Its `G_PED_SPEECH` feature sends the actual bank and sound ID to other clients when the local player's speech begins. This is why the mod uses GTA's native `CPed::Say` path instead of playing an unrelated local sound. Multiplayer playback still needs in-game confirmation.

## Native source references

- `CPed::SayScript` dispatches to `m_pedSpeech.AddScriptSayEvent(AE_SCRIPT_SPEECH_PED, ...)`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Entity/Ped/Ped.cpp
- Script-slot event 36000 is `AE_SCRIPT_SLOT_SOLO_AA`: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Enums/eAudioEvents.h
- The event-to-bank mapping resolves 36000 to script bank 171, sound 0: https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Audio/AEAudioUtility.cpp
