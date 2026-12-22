#pragma once

#include <cstdint>

namespace policeai
{
    constexpr uint64_t kBackupEntryRetryIntervalMs = 2500;
    constexpr uint64_t kBackupVehicleTaskRetryMs = 7000;
    constexpr uint64_t kBackupVehicleTaskTargetChangeCooldownMs = 2500;
    constexpr uint64_t kConvoyPlayerVehicleDetectionGraceMs = 3000;
    constexpr uint64_t kConvoyAssignmentRecoveryGraceMs = 15000;
    constexpr float kBackupResponseSpawnOffset = 145.0f;
    constexpr float kBackupResponseMinSpawnDistanceSquared = 10000.0f;
    constexpr float kBackupResponseMaxSpawnDistanceSquared = 32400.0f;
    constexpr float kBackupResponseCruiseSpeed = 45.0f;
    // GTA SA native style 2: avoid cars and pedestrians, ignore traffic lights, reverse when stuck.
    // Both emergency response and escort use this same native driving behavior.
    constexpr int kBackupRushDrivingStyle = 2;
    constexpr int kBackupEmergencyDrivingStyle = 2;
    constexpr int kBackupEscortDrivingStyle = 2;
    constexpr float kBackupResponseNearDistanceSquared = 484.0f;
    constexpr float kBackupResponseNearSpeed = 18.0f;
    constexpr float kBackupResponseTargetRefreshDistanceSquared = 144.0f;

    inline bool IsBackupDispatchLocationReady(bool playerAvailable, int areaCode) noexcept
    {
        return playerAvailable && areaCode == 0;
    }

    inline bool AreBackupDispatchModelsReady(
        bool vehicleLoaded,
        bool pedestrianLoaded,
        bool weaponRequired,
        bool weaponLoaded) noexcept
    {
        return vehicleLoaded && pedestrianLoaded && (!weaponRequired || weaponLoaded);
    }

    inline bool ShouldIssueBackupVehicleOrder(
        bool taskAlreadyIssued,
        bool targetMoved,
        bool retryDue) noexcept
    {
        return !taskAlreadyIssued || targetMoved || retryDue;
    }
}
