#pragma once

namespace policeai
{
    constexpr float kSwatRappelMaxDistanceSquared = 2500.0f;
    constexpr float kSwatRappelMinAltitude = 18.0f;
    constexpr float kSwatRappelMaxAltitude = 70.0f;

    inline bool IsSwatRappelRange(float distanceSquared, float altitudeAbovePlayer) noexcept
    {
        return distanceSquared <= kSwatRappelMaxDistanceSquared &&
            altitudeAbovePlayer >= kSwatRappelMinAltitude &&
            altitudeAbovePlayer <= kSwatRappelMaxAltitude;
    }

}
