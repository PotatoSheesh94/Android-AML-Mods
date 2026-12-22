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
    // GTA SA native driving style 5: drive around cars and pedestrians, obey traffic lights,
    // and use the native reverse recovery when blocked. This is safer for rush backup
    // than style 4, which waits behind traffic and can stall the response convoy.
    constexpr int kBackupRushDrivingStyle = 5;
    constexpr float kBackupResponseNearDistanceSquared = 484.0f;
    constexpr float kBackupResponseNearSpeed = 18.0f;
    constexpr float kBackupResponseTargetRefreshDistanceSquared = 144.0f;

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
