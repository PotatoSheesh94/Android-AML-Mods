#pragma once

namespace policeai
{
    // Recover on-foot followers only after they are more than 80 metres away.
    constexpr float kFollowTeleportDistanceSquared = 80.0f * 80.0f;

    inline bool ShouldTeleportDistantOfficer(float distanceSquared) noexcept
    {
        return distanceSquared > kFollowTeleportDistanceSquared;
    }
}
