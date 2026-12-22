#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "backup_request_policy.h"
#include "backup_response_policy.h"

namespace policeai
{
    // Both modes trigger only original GTA SA audio (event 36000:
    // AE_SCRIPT_SLOT_SOLO_AA, SCRIPT Bank_171 sound 0).
    // - SayScript: native CPed::SayScript (local ped speech path).
    // - MissionAudio: native mission-audio slots 1-4 (0x03CF-0x040D),
    //   which SA:COOP's MissionSpeech.cpp synchronizes to nearby players.
    enum class BackupVoiceMode : int
    {
        SayScript = 0,
        MissionAudio = 1,
    };

    struct PoliceAIConfig
    {
        BackupVoiceMode voiceMode = BackupVoiceMode::SayScript;
        uint64_t backupCooldownMs = kBackupRequestCooldownMs;
        float backupCruiseSpeed = kBackupResponseCruiseSpeed;
        int backupDrivingStyle = kBackupEmergencyDrivingStyle;
        int escortDrivingStyle = kBackupEscortDrivingStyle;
        uint64_t airSupportFollowRefreshMs = 8000;
        bool syncBackupCopSkillByte = true;
        bool verboseDiagnostics = false;
    };

    inline int ClampDrivingStyle(int value, int fallback) noexcept
    {
        // GTA SA native eCarDrivingStyle values used by SCM driving tasks:
        // 0 = stop for cars, 1 = ignore cars, 2 = avoid cars/peds & reverse,
        // 3 = avoid cars, 4 = stop for cars ignore lights, 5 = avoid cars/peds.
        if (value < 0 || value > 5)
            return fallback;
        return value;
    }

    inline uint64_t ClampCooldownMs(uint64_t value) noexcept
    {
        if (value < 1000)
            return 1000;
        if (value > 60000)
            return 60000;
        return value;
    }

    inline float ClampCruiseSpeed(float value) noexcept
    {
        if (!(value >= 10.0f && value <= 100.0f))
            return kBackupResponseCruiseSpeed;
        return value;
    }

    inline uint64_t ClampAirSupportRefreshMs(uint64_t value) noexcept
    {
        if (value < 2500)
            return 2500;
        if (value > 30000)
            return 30000;
        return value;
    }

    inline BackupVoiceMode ParseBackupVoiceMode(const char* raw) noexcept
    {
        if (!raw || !raw[0])
            return BackupVoiceMode::SayScript;
        if (std::strcmp(raw, "mission_audio") == 0 ||
            std::strcmp(raw, "MissionAudio") == 0 ||
            std::strcmp(raw, "1") == 0)
            return BackupVoiceMode::MissionAudio;
        return BackupVoiceMode::SayScript;
    }

    inline const char* BackupVoiceModeName(BackupVoiceMode mode) noexcept
    {
        return mode == BackupVoiceMode::MissionAudio ? "mission_audio" : "say_script";
    }

    inline void NormalizePoliceAIConfig(PoliceAIConfig& config) noexcept
    {
        config.backupCooldownMs = ClampCooldownMs(config.backupCooldownMs);
        config.backupCruiseSpeed = ClampCruiseSpeed(config.backupCruiseSpeed);
        config.backupDrivingStyle = ClampDrivingStyle(
            config.backupDrivingStyle, kBackupEmergencyDrivingStyle);
        config.escortDrivingStyle = ClampDrivingStyle(
            config.escortDrivingStyle, kBackupEscortDrivingStyle);
        config.airSupportFollowRefreshMs = ClampAirSupportRefreshMs(
            config.airSupportFollowRefreshMs);
    }

    inline bool ParseBoolValue(const char* raw, bool fallback) noexcept
    {
        if (!raw || !raw[0])
            return fallback;
        if (std::strcmp(raw, "1") == 0 ||
            std::strcmp(raw, "true") == 0 ||
            std::strcmp(raw, "TRUE") == 0 ||
            std::strcmp(raw, "yes") == 0)
            return true;
        if (std::strcmp(raw, "0") == 0 ||
            std::strcmp(raw, "false") == 0 ||
            std::strcmp(raw, "FALSE") == 0 ||
            std::strcmp(raw, "no") == 0)
            return false;
        return fallback;
    }
}
