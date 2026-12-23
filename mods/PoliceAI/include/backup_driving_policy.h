#pragma once

#include <cstdint>

namespace policeai
{
    // Plugin-SDK GTA SA enum: DRIVINGSTYLE_STOP_FOR_CARS.
    // Do not use the emergency plough-through or ignore-traffic variants.
    constexpr int kEmergencyDrivingStyle = 0;
    constexpr float kEmergencyResponseCruiseSpeed = 18.0f;
    constexpr float kEmergencyResponseRecoverySpeed = 12.0f;
    constexpr uint64_t kResponseProgressSampleMs = 1500;
    constexpr uint64_t kResponseStallTimeoutMs = 7000;
    constexpr float kResponseMinimumProgressMeters = 2.0f;
    constexpr float kResponseMinimumRemainingMeters = 25.0f;

    constexpr float kAlternateResponseNodeMinSeparationSquared = 8.0f * 8.0f;
    constexpr float kAlternateResponseNodeMaxPlayerDistanceSquared = 38.0f * 38.0f;

    inline bool IsUsableAlternateResponseNode(float playerDistanceSquared,
        float currentNodeDistanceSquared) noexcept
    {
        return playerDistanceSquared <= kAlternateResponseNodeMaxPlayerDistanceSquared &&
            currentNodeDistanceSquared >= kAlternateResponseNodeMinSeparationSquared;
    }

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
        return aheadDistance > 0.0f && aheadDistance < 22.0f &&
            lateralDistance > -3.5f && lateralDistance < 3.5f;
    }

    inline float ResponseObstacleSpeed(float aheadDistance) noexcept
    {
        if (aheadDistance > 0.0f && aheadDistance <= 5.0f) return 0.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 10.0f) return 5.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 18.0f) return 9.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 26.0f) return 13.0f;
        return kEmergencyResponseCruiseSpeed;
    }

    inline float ResponseCruiseSpeed(float remainingDistanceSquared, int recoveryCount,
        bool pedestrianAhead = false, float nearestVehicleAhead = -1.0f) noexcept
    {
        float speed = recoveryCount > 0 ? kEmergencyResponseRecoverySpeed : kEmergencyResponseCruiseSpeed;
        if (remainingDistanceSquared < 35.0f * 35.0f)
            speed = 8.0f;
        if (pedestrianAhead)
            speed = 4.0f;
        if (nearestVehicleAhead > 0.0f)
        {
            const float obstacleSpeed = ResponseObstacleSpeed(nearestVehicleAhead);
            if (obstacleSpeed < speed) speed = obstacleSpeed;
        }
        return speed;
    }
}
