#pragma once

#include <cstdint>

namespace policeai
{
    // GTA SA driving style 4: ignore traffic lights, stay behind cars, and stop/honk for pedestrians.
    // This retains emergency routing while avoiding the previous pedestrian-ploughing behavior.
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

    inline float ResponseCruiseSpeed(float remainingDistanceSquared, int recoveryCount) noexcept
    {
        if (remainingDistanceSquared < 35.0f * 35.0f)
            return 12.0f;
        return recoveryCount > 0 ? kEmergencyResponseRecoverySpeed : kEmergencyResponseCruiseSpeed;
    }
}
