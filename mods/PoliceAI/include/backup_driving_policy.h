#pragma once

#include <algorithm>
#include <cstdint>

namespace policeai
{
    // GTA SA eCarDrivingStyle: DRIVINGSTYLE_AVOID_CARS.
    // Lets the native driver swerve around traffic instead of ploughing through it.
    constexpr int kEmergencyDrivingStyle = 2;
    constexpr float kEmergencyResponseCruiseSpeed = 42.0f;
    constexpr float kEmergencyResponseRecoverySpeed = 28.0f;
    constexpr float kEscortMaximumSpeed = 65.0f;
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
        return aheadDistance > 0.0f && aheadDistance < 32.0f &&
            lateralDistance > -5.0f && lateralDistance < 5.0f;
    }

    inline float ResponseObstacleSpeed(float d) noexcept
    {
        if (d > 0.0f && d <= 5.0f) return 0.0f;
        if (d > 0.0f && d <= 10.0f) return 10.0f;
        if (d > 0.0f && d <= 17.0f) return 20.0f;
        if (d > 0.0f && d <= 26.0f) return 32.0f;
        if (d > 0.0f && d <= 38.0f) return 42.0f;
        return kEscortMaximumSpeed;
    }

    inline float ResponsePedestrianSpeed(float d) noexcept
    {
        if (d > 0.0f && d <= 7.0f) return 0.0f;
        if (d > 0.0f && d <= 14.0f) return 8.0f;
        if (d > 0.0f && d <= 22.0f) return 16.0f;
        if (d > 0.0f && d <= 32.0f) return 26.0f;
        return kEscortMaximumSpeed;
    }

    inline float ResponseCruiseSpeed(float remainingDistanceSquared, int recoveryCount,
        float pedestrianAhead = -1.0f, float vehicleAhead = -1.0f) noexcept
    {
        float speed = recoveryCount > 0 ? kEmergencyResponseRecoverySpeed : kEmergencyResponseCruiseSpeed;
        if (remainingDistanceSquared < 35.0f * 35.0f) speed = 12.0f;
        if (pedestrianAhead > 0.0f) speed = std::min(speed, ResponsePedestrianSpeed(pedestrianAhead));
        if (vehicleAhead > 0.0f) speed = std::min(speed, ResponseObstacleSpeed(vehicleAhead));
        return speed;
    }

    inline float EscortObstacleSpeed(float pedestrianAhead, float nearestVehicleAhead) noexcept
    {
        float speed = pedestrianAhead > 0.0f ? ResponsePedestrianSpeed(pedestrianAhead) : kEscortMaximumSpeed;
        if (nearestVehicleAhead > 0.0f)
        {
            const float vehicleSpeed = ResponseObstacleSpeed(nearestVehicleAhead);
            if (vehicleSpeed < speed) speed = vehicleSpeed;
        }
        return speed;
    }
}
