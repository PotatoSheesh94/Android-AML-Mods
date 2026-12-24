#pragma once

#include <algorithm>
#include <cstdint>

namespace policeai
{
    // GTA SA eCarDrivingStyle: DRIVINGSTYLE_AVOID_CARS.
    // Lets the native driver swerve around traffic instead of ploughing through it.
    constexpr int kEmergencyDrivingStyle = 2;
    constexpr float kEmergencyResponseCruiseSpeed = 38.0f;
    constexpr float kEmergencyResponseRecoverySpeed = 24.0f;
    constexpr float kEscortMaximumSpeed = 55.0f;
    constexpr uint64_t kResponseProgressSampleMs = 1500;
    constexpr uint64_t kResponseStallTimeoutMs = 7000;
    constexpr float kResponseMinimumProgressMeters = 2.0f;
    constexpr float kResponseMinimumRemainingMeters = 25.0f;
    constexpr float kConvoyRoadTargetMaxOffsetSquared = 22.0f * 22.0f;
    constexpr float kConvoyRoadTargetMaxHeightDifference = 8.0f;
    constexpr float kConvoyRoadTargetRefreshDistanceSquared = 12.0f * 12.0f;
    // Short-range escort targets may use open ground or a driveway when
    // the vehicle is already close and both positions share the same level.
    // A stalled direct approach falls back to the existing road-node recovery.
    constexpr float kDirectEscortTargetMaxDistanceSquared = 28.0f * 28.0f;
    constexpr float kDirectEscortTargetMaxHeightDifference = 3.5f;
    constexpr float kDirectEscortStallMinimumRemainingDistanceSquared = 8.0f * 8.0f;
    constexpr float kFlexibleEscortRoadTargetMaxPlayerOffset = 70.0f;
    constexpr float kFlexibleEscortAlternateMaxPlayerOffset = 88.0f;

    inline bool IsUsableDirectEscortTarget(float targetDistanceSquared,
        float heightDifference) noexcept
    {
        return targetDistanceSquared <= kDirectEscortTargetMaxDistanceSquared &&
            heightDifference <= kDirectEscortTargetMaxHeightDifference;
    }

    inline bool IsUsableConvoyRoadTarget(float targetOffsetSquared,
        float heightDifference) noexcept
    {
        return targetOffsetSquared <= kConvoyRoadTargetMaxOffsetSquared &&
            heightDifference <= kConvoyRoadTargetMaxHeightDifference;
    }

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

    inline bool ShouldRecoverStalledEscortVehicle(uint64_t now, uint64_t stalledSince,
        float remainingDistanceSquared, float progressDistanceSquared) noexcept
    {
        if (stalledSince == 0 || now < stalledSince ||
            remainingDistanceSquared <= kDirectEscortStallMinimumRemainingDistanceSquared ||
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
        if (aheadDistance > 0.0f && aheadDistance <= 4.0f) return 0.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 8.0f) return 12.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 14.0f) return 22.0f;
        if (aheadDistance > 0.0f && aheadDistance <= 22.0f) return 32.0f;
        return kEscortMaximumSpeed;
    }

    inline float ResponseCruiseSpeed(float remainingDistanceSquared, int recoveryCount,
        bool pedestrianAhead = false, float nearestVehicleAhead = -1.0f) noexcept
    {
        float speed = recoveryCount > 0 ? kEmergencyResponseRecoverySpeed : kEmergencyResponseCruiseSpeed;
        if (remainingDistanceSquared < 35.0f * 35.0f)
            speed = 12.0f;
        if (pedestrianAhead)
            speed = std::min(speed, 12.0f);
        if (nearestVehicleAhead > 0.0f)
        {
            const float obstacleSpeed = ResponseObstacleSpeed(nearestVehicleAhead);
            if (obstacleSpeed < speed) speed = obstacleSpeed;
        }
        return speed;
    }

    inline float EscortObstacleSpeed(bool pedestrianAhead, float nearestVehicleAhead) noexcept
    {
        float speed = pedestrianAhead ? 12.0f : kEscortMaximumSpeed;
        if (nearestVehicleAhead > 0.0f)
        {
            const float vehicleSpeed = ResponseObstacleSpeed(nearestVehicleAhead);
            if (vehicleSpeed < speed) speed = vehicleSpeed;
        }
        return speed;
    }
}
