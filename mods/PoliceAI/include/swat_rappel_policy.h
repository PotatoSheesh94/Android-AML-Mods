#pragma once

namespace policeai
{
    constexpr float kSwatRappelMaxDistanceSquared = 6400.0f;
    constexpr float kSwatRappelMinAltitude = 18.0f;
    constexpr float kSwatRappelMaxAltitude = 70.0f;
    constexpr float kSwatRopeAnchorMaxDistanceSquared = 100.0f;

    inline bool IsSwatRappelRange(float distanceSquared, float altitudeAbovePlayer) noexcept
    {
        return distanceSquared <= kSwatRappelMaxDistanceSquared &&
            altitudeAbovePlayer >= kSwatRappelMinAltitude &&
            altitudeAbovePlayer <= kSwatRappelMaxAltitude;
    }

    inline bool IsValidSwatRopeAnchor(float distanceSquaredFromHelicopter) noexcept
    {
        return distanceSquaredFromHelicopter <= kSwatRopeAnchorMaxDistanceSquared;
    }
}
