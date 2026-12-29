#pragma once

#include <algorithm>
#include <cstdint>

namespace policeai
{
    // GTA SA eCarDrivingStyle: DRIVINGSTYLE_AVOID_CARS.
    // Lets the native driver steer around traffic instead of ploughing through it.
    // The professional police-driver profile pairs native road routing with
    // adaptive speed control, earlier corner braking, and obstacle checks.
    constexpr int kEmergencyDrivingStyle = 2;
    constexpr float kEmergencyResponseCruiseSpeed = 42.0f;
    constexpr float kEmergencyResponseRecoverySpeed = 20.0f;
    constexpr float kPoliceDriverTightTurnSpeed = 10.0f;
    constexpr float kPoliceDriverSharpTurnSpeed = 14.0f;
    constexpr float kPoliceDriverMediumTurnSpeed = 20.0f;
    constexpr float kPoliceDriverGentleTurnSpeed = 28.0f;
    constexpr float kPoliceDriverCloseApproachSpeed = 6.0f;
    constexpr float kPoliceDriverSlowApproachSpeed = 10.0f;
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

    // Only cars really in our lane count. A wider corridor made escorts brake
    // for parked cars at the kerb and for oncoming traffic.
    constexpr float kVehicleCorridorHalfWidth = 2.6f;
    constexpr uint64_t kBlockedCreepAfterMs = 2000;
    constexpr float kBlockedCreepSpeed = 8.0f;
    constexpr float kMovingRouteRefreshDistanceSquared = 6.0f * 6.0f;

    // Behind a car moving our way, flow with it instead of braking to a stop.
    inline float TrafficFlowSpeed(float obstacleSpeed, float leaderSpeed) noexcept
    {
        return std::max(obstacleSpeed, leaderSpeed - 1.0f);
    }

    // After waiting behind a stationary obstacle, creep so GTA's AVOID_CARS
    // driver can steer around it. A zero cruise speed never gets past.
    inline float CreepPastSpeed(float speed, uint64_t blockedMs) noexcept
    {
        return blockedMs >= kBlockedCreepAfterMs ? std::max(speed, kBlockedCreepSpeed) : speed;
    }

    // Professional police drivers brake before reaching a waypoint and
    // reduce speed progressively for tighter turns. The short-distance caps
    // prevent a fast final approach from overshooting a parking/escort target.
    inline float CornerSpeed(float speed, float angleDegrees, float distance) noexcept
    {
        if (distance <= 4.0f)
            return std::min(speed, kPoliceDriverCloseApproachSpeed);
        if (distance <= 8.0f)
            return std::min(speed, kPoliceDriverSlowApproachSpeed);
        if (distance > 40.0f)
            return speed;
        if (angleDegrees > 120.0f)
            return std::min(speed, kPoliceDriverTightTurnSpeed);
        if (angleDegrees > 90.0f)
            return std::min(speed, kPoliceDriverSharpTurnSpeed);
        if (angleDegrees > 60.0f)
            return std::min(speed, kPoliceDriverMediumTurnSpeed);
        if (angleDegrees > 35.0f)
            return std::min(speed, kPoliceDriverGentleTurnSpeed);
        return speed;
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
