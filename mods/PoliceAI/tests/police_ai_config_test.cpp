#include "police_ai_config.h"

#include <cassert>
#include <cmath>
#include <limits>

int main()
{
    using namespace policeai;

    PoliceAIConfig defaults{};
    assert(defaults.voiceMode == BackupVoiceMode::SayScript);
    assert(defaults.backupCooldownMs == kBackupRequestCooldownMs);
    assert(defaults.backupCruiseSpeed == kBackupResponseCruiseSpeed);
    assert(defaults.backupDrivingStyle == kBackupEmergencyDrivingStyle);
    assert(defaults.escortDrivingStyle == kBackupEscortDrivingStyle);
    assert(defaults.airSupportFollowRefreshMs == 8000);
    assert(defaults.syncBackupCopSkillByte);
    assert(!defaults.verboseDiagnostics);

    assert(ClampDrivingStyle(0, 2) == 0);
    assert(ClampDrivingStyle(5, 2) == 5);
    assert(ClampDrivingStyle(-1, 2) == 2);
    assert(ClampDrivingStyle(6, 5) == 5);

    assert(ClampCooldownMs(0) == 1000);
    assert(ClampCooldownMs(999) == 1000);
    assert(ClampCooldownMs(2500) == 2500);
    assert(ClampCooldownMs(60001) == 60000);

    assert(ClampCruiseSpeed(10.0f) == 10.0f);
    assert(ClampCruiseSpeed(45.0f) == 45.0f);
    assert(ClampCruiseSpeed(100.0f) == 100.0f);
    assert(ClampCruiseSpeed(9.9f) == kBackupResponseCruiseSpeed);
    assert(ClampCruiseSpeed(100.1f) == kBackupResponseCruiseSpeed);
    assert(ClampCruiseSpeed(std::numeric_limits<float>::quiet_NaN()) == kBackupResponseCruiseSpeed);
    assert(ClampCruiseSpeed(std::numeric_limits<float>::infinity()) == kBackupResponseCruiseSpeed);

    assert(ClampAirSupportRefreshMs(0) == 2500);
    assert(ClampAirSupportRefreshMs(8000) == 8000);
    assert(ClampAirSupportRefreshMs(30001) == 30000);

    assert(ParseBackupVoiceMode(nullptr) == BackupVoiceMode::SayScript);
    assert(ParseBackupVoiceMode("") == BackupVoiceMode::SayScript);
    assert(ParseBackupVoiceMode("say_script") == BackupVoiceMode::SayScript);
    assert(ParseBackupVoiceMode("mission_audio") == BackupVoiceMode::MissionAudio);
    assert(ParseBackupVoiceMode("MissionAudio") == BackupVoiceMode::MissionAudio);
    assert(ParseBackupVoiceMode("1") == BackupVoiceMode::MissionAudio);
    assert(std::strcmp(BackupVoiceModeName(BackupVoiceMode::SayScript), "say_script") == 0);
    assert(std::strcmp(BackupVoiceModeName(BackupVoiceMode::MissionAudio), "mission_audio") == 0);

    assert(ParseBoolValue(nullptr, true));
    assert(!ParseBoolValue(nullptr, false));
    assert(ParseBoolValue("1", false));
    assert(ParseBoolValue("true", false));
    assert(ParseBoolValue("TRUE", false));
    assert(ParseBoolValue("yes", false));
    assert(!ParseBoolValue("0", true));
    assert(!ParseBoolValue("false", true));
    assert(!ParseBoolValue("FALSE", true));
    assert(!ParseBoolValue("no", true));
    assert(ParseBoolValue("invalid", true));
    assert(!ParseBoolValue("invalid", false));

    PoliceAIConfig normalized{};
    normalized.backupCooldownMs = 0;
    normalized.backupCruiseSpeed = 500.0f;
    normalized.backupDrivingStyle = 99;
    normalized.escortDrivingStyle = -1;
    normalized.airSupportFollowRefreshMs = 1;
    NormalizePoliceAIConfig(normalized);
    assert(normalized.backupCooldownMs == 1000);
    assert(normalized.backupCruiseSpeed == kBackupResponseCruiseSpeed);
    assert(normalized.backupDrivingStyle == kBackupEmergencyDrivingStyle);
    assert(normalized.escortDrivingStyle == kBackupEscortDrivingStyle);
    assert(normalized.airSupportFollowRefreshMs == 2500);

    return 0;
}
