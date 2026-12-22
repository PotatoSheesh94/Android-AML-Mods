#pragma once

#include <cstdint>

namespace policeai
{
    // SWAT rappellers should only deploy when the helicopter is close enough
    // for a safe rope drop, at a controlled altitude, and holding a real hover.
    constexpr float kSwatRappelMaxHorizontalDistanceSquared = 576.0f; // 24 metres
    constexpr float kSwatRappelMinAltitude = 22.0f;
    constexpr float kSwatRappelMaxAltitude = 48.0f;
    constexpr float kSwatRappelMaxHorizontalSpeed = 2.5f; // metres per second
    constexpr float kSwatRappelMaxVerticalSpeed = 1.0f;   // metres per second
    constexpr std::uint64_t kSwatRappelRequiredHoverMs = 1800;

    inline bool IsSwatRappelPositionSafe(float horizontalDistanceSquared,
        float altitudeAbovePlayer) noexcept
    {
        return horizontalDistanceSquared <= kSwatRappelMaxHorizontalDistanceSquared &&
            altitudeAbovePlayer >= kSwatRappelMinAltitude &&
            altitudeAbovePlayer <= kSwatRappelMaxAltitude;
    }

    inline bool IsSwatRappelReady(float horizontalDistanceSquared,
        float altitudeAbovePlayer, float horizontalSpeed, float verticalSpeed,
        std::uint64_t stableHoverMs) noexcept
    {
        return IsSwatRappelPositionSafe(horizontalDistanceSquared, altitudeAbovePlayer) &&
            horizontalSpeed <= kSwatRappelMaxHorizontalSpeed &&
            verticalSpeed <= kSwatRappelMaxVerticalSpeed &&
            stableHoverMs >= kSwatRappelRequiredHoverMs;
    }
}
