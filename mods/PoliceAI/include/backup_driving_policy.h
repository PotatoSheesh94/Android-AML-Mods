#pragma once

#include <cstdint>

namespace policeai
{
    // Plugin-SDK GTA SA enum: DRIVINGSTYLE_STOP_FOR_CARS_IGNORE_LIGHTS.
    // It preserves emergency routing while making the driver wait for traffic.
    constexpr int kEmergencyDrivingStyle = 4;
    constexpr float kEmergencyResponseCruiseSpeed = 32.0f;
    constexpr float kEmergencyResponseRecoverySpeed = 22.0f;
    constexpr uint64_t kResponseProgressSampleMs = 1500;
    constexpr uint64_t kResponseStallTimeoutMs = 7000;
    constexpr float kResponseMinimumProgressMeters = 2.0f;
    constexpr float kResponseMinimumRemainingMeters = 25.0f;

    inline bool ShouldRecoverStalledResponseVehicle(uint64_t now, uint64_t stalledSince,
        float remainingDistanceSquared, float progressDistanceSquared) noexcept
    {
        if (stalledSince == 0 || now < stalledSince ||
            remainingDistanceSquared <= kResponseMinimumRemainingMeters * kResponseMinimumRemainingMeters ||
            progressDistanceSquared >= kResponseMinimumProgressMeters * kResponseMinimumProgressMeters)
            return false;
        return now - stalledSince >= kResponseStallTimeoutMs;
    }

    inline bool IsPedestrianInResponsePath(float aheadDistance, float lateralDistance) noexcept
    {
        return aheadDistance > 0.0f && aheadDistance < 18.0f &&
            lateralDistance > -3.0f && lateralDistance < 3.0f;
    }

    inline float ResponseCruiseSpeed(float remainingDistanceSquared, int recoveryCount,
        bool pedestrianAhead = false) noexcept
    {
        if (pedestrianAhead)
            return 8.0f;
        if (remainingDistanceSquared < 35.0f * 35.0f)
            return 12.0f;
        return recoveryCount > 0 ? kEmergencyResponseRecoverySpeed : kEmergencyResponseCruiseSpeed;
    }
}
