#!/usr/bin/env python3
"""Check Police AI's integration contract against a pinned SA:COOP Android source revision."""

from pathlib import Path
from urllib.request import urlopen

COOP_REVISION = "4e87dc95b931b6565596f6d3d9c540f29d1f83a419d8f04d9672cd93acf51cd8"
COOP_BASE = f"https://raw.githubusercontent.com/Karimov-Akbar/sa-coop-android/{COOP_REVISION}/"
GTA_REFERENCE_REVISION = "7beed6d04dc4a113dcce06e096c1d432882896de"
GTA_REFERENCE_BASE = f"https://raw.githubusercontent.com/gta-reversed/gta-reversed/{GTA_REFERENCE_REVISION}/"

def remote(path: str) -> str:
    with urlopen(COOP_BASE + path, timeout=30) as response:
        return response.read().decode("utf-8")

def gta_reference(path: str) -> str:
    with urlopen(GTA_REFERENCE_BASE + path, timeout=30) as response:
        return response.read().decode("utf-8")

def require(source: str, needle: str, message: str) -> None:
    assert needle in source, message

main = Path("mods/PoliceAI/main.cpp").read_text(encoding="utf-8")
siren_policy = Path("mods/PoliceAI/include/service_siren_policy.h").read_text(encoding="utf-8")
speech = remote("src/android/features/ped-speech/PedSpeech.cpp")
peds = remote("src/android/entities/ped/Peds.cpp")
vehicles = remote("src/android/entities/vehicle/Vehicles.cpp")
players = remote("src/android/entities/player/Players.cpp")
vehicle_wire = remote("src/common/api/protocol/VehicleWire.h")
native_vehicle_audio = gta_reference("source/game_sa/Audio/Entities/AEVehicleAudioEntity.cpp")
native_vehicle = gta_reference("source/game_sa/Entity/Vehicle/Vehicle.cpp")

# Police AI must use the native speech pipeline and leave SA:COOP's hooks alone.
require(main, 'Resolve<PedSayContextFn>("_ZN4CPed3SayEtjfhhh")', "Resolve native CPed::Say for automatic player quotes")
require(main, 'Resolve<PedSayScriptFn>("_ZN4CPed9SayScriptEihhh")', "Resolve native CPed::SayScript for the backup request quote")
require(main, "g_pedSayContext(player, context, 0, 1.0f, true, true, false)", "Automatic quotes must enter native CPed::Say")
require(main, "g_pedSayScript(player, 36000, true, true, false)", "Backup request quote must enter native CPed::SayScript")
require(main, "Do not install competing hooks", "Do not replace SA:COOP speech interposition")
require(main, "g_pedSpeechAllDisabledSymbol && g_findPlayerPed", "Validate SA:COOP speech bridge prerequisites")
require(main, "g_pedSpeechAddSayEventSymbol && g_pedSpeechLoadAndPlaySymbol", "Check the native speech hooks' symbols")
assert "ScriptCommand(0x03D1)" not in main, "Local-only mission audio must not bypass multiplayer speech replication"
assert "UpdateBackupVoiceLine" not in main, "Do not retain the unsynchronized mission-audio fallback"

require(speech, "HookAddSayEvent", "SA:COOP must intercept native AddSayEvent")
require(speech, "HookLoadAndPlaySpeech", "SA:COOP must intercept native LoadAndPlaySpeech")
require(speech, "Writer w(proto::G_PED_SPEECH)", "SA:COOP must serialize native ped/player speech")
require(speech, "by = BY_PLAYER", "SA:COOP must identify the local player's own voice lines")
require(speech, "by = BY_PED", "SA:COOP must identify locally owned backup officer voice lines")
require(speech, "net::Net().Send(proto::CH_RELIABLE, w)", "Speech events must be sent reliably")
require(speech, 'game::Hook("_ZN23CAEPedSpeechAudioEntity17LoadAndPlaySpeechEj"', "SA:COOP must install its speech playback hook")
require(speech, 'game::Hook("_ZN23CAEPedSpeechAudioEntity11AddSayEventEisjfhhh"', "SA:COOP must install its speech event hook")

# SA:COOP announces and continuously mirrors locally owned NPCs created by Police AI.
scan_start = peds.index("void ScanOwned()")
scan_end = peds.index("// ---- our passers-by", scan_start)
scan = peds[scan_start:scan_end]
require(scan, 'game::PoolHandles("_ZN6CPools11ms_pPedPoolE")', "SA:COOP must scan the native ped pool")
require(scan, "Announce(n, ped)", "SA:COOP must announce locally created NPCs")
require(scan, "Writer w(proto::G_PED_SYNC)", "SA:COOP must synchronize locally owned NPC state")
require(scan, "Capture(ped, np).Write(w)", "SA:COOP must serialize NPC movement, animation, weapon, and aim state")
vehicle_scan_start = vehicles.index("void ScanTraffic()")
vehicle_scan_end = vehicles.index("// The car our player came in", vehicle_scan_start)
vehicle_scan = vehicles[vehicle_scan_start:vehicle_scan_end]
require(vehicle_scan, 'game::PoolHandles("_ZN6CPools15ms_pVehiclePoolE")', "SA:COOP must scan the native vehicle pool")
require(vehicle_scan, "NetIdOf(v)", "SA:COOP must announce locally spawned Police AI vehicles")
require(main, "GameThreadTick();", "Police AI gameplay updates must run in the application tick")
require(main, "visible to SA:COOP's scan in the same frame", "Spawn timing must remain compatible with SA:COOP's entity scan")

# Player-owned vehicles send their complete vehicle state inside G_PLAYER_DRIVER.
send_start = players.index("void SendInCar(")
send_end = players.index("void SendMarkColour(", send_start)
send_in_car = players[send_start:send_end]
require(send_in_car, "vehicles::Capture(car, vs)", "SA:COOP must capture the local player's vehicle state")
require(send_in_car, "Writer w(proto::G_PLAYER_DRIVER)", "SA:COOP must send the driver vehicle packet")
require(send_in_car, "vs.Write(w)", "SA:COOP must serialize siren and horn flags with driver vehicle state")
require(vehicle_wire, "F_SIREN = 4", "SA:COOP vehicle protocol must carry the siren state")
require(vehicle_wire, "F_HORN = 8", "SA:COOP vehicle protocol must carry the fast-siren tone carrier")
require(vehicles, "WireVehicleState::F_SIREN", "SA:COOP must capture and apply the siren flag")
require(vehicles, "WireVehicleState::F_HORN", "SA:COOP must capture and apply the horn/fast-siren flag")
require(vehicles, "Field<uint32_t>(v, kHorn) = 14", "Remote driver copies must restore a nonzero horn counter for the native fast siren")

# The Android 2.11.311 offsets used here are the same offsets SA:COOP reads for F_SIREN/F_HORN.
require(main, "kVehicleSirenFlagByteOffset = 0x56D", "Use SA:COOP's verified vehicle siren flag offset")
require(main, "kVehicleHornCounterOffset = 0x6A4", "Use SA:COOP's verified vehicle horn counter offset")
require(main, 'Resolve<VehicleUsesSirenFn>("_ZN8CVehicle10UsesSirenEv")', "Use GTA's native emergency-vehicle siren classification")
require(main, "UpdatePlayerServiceVehicleSiren(player, now, false);", "Track player service-vehicle siren state on the game thread")
require(main, 'Resolve<ProcessSirenAndHornFn>(\n            "_ZN8CVehicle19ProcessSirenAndHornEb")', "Resolve the native per-frame siren input handler")
require(main, "void HookProcessSirenAndHorn(void* vehicle, bool updateHornCounter)", "Install a post-input native siren hook")
require(main, "g_originalProcessSirenAndHorn(vehicle, updateHornCounter)", "Run GTA's native horn/siren input logic first")
require(main, "UpdatePlayerServiceVehicleSiren(player, NowMs(), true);", "Apply the short siren tone after GTA's native counter reset")
require(main, "if (hornCounter == 0)\n                hornCounter = kPoliceAiFastSirenCounter;", "Do not overwrite a real horn input while selecting the fast siren tone")
require(main, "g_serviceSirenHookInstalled", "Track whether the per-frame native siren hook installed")
require(main, "ResetPlayerServiceSirenCycle();", "Reset siren timing when the siren, vehicle, or driver changes")
require(siren_policy, "kServiceSirenFastStartMs = 3000", "Schedule the short/yelp tone after the long tone")
require(siren_policy, "kServiceSirenFastDurationMs = 1100", "Return to the long/wail tone after the short pulse")
require(native_vehicle_audio, "m_HornCounter && vp.Vehicle->GetModelIndex() != MODEL_MRWHOOP", "GTA native audio selects fast siren from a nonzero horn counter")
require(native_vehicle_audio, "SND_GENRL_HORN_SIREN_SHORT", "GTA native audio uses the short/yelp siren sample")
require(native_vehicle_audio, "SND_GENRL_HORN_SIREN_LONG", "GTA native audio uses the long/wail siren sample")
require(native_vehicle, "bool CVehicle::UsesSiren()", "Use the native emergency vehicle classification")
require(native_vehicle, "void CVehicle::ProcessSirenAndHorn(bool updateHornCounter)", "Use the native per-frame siren input handler")

print(f"Police AI SA:COOP compatibility contract passed against {COOP_REVISION}.")
