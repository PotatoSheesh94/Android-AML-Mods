#pragma once

#include <cstdint>

namespace policeai
{
    // Only recover a squad when an officer is more than 150 metres away.
    constexpr float kFollowTeleportDistanceSquared = 150.0f * 150.0f;
    constexpr float kSafeTeleportMinPlayerDistanceSquared = 12.0f * 12.0f;
    constexpr float kSafeTeleportMaxPlayerDistanceSquared = 24.0f * 24.0f;
    constexpr float kSafeTeleportSquadSpacingSquared = 7.0f * 7.0f;
    constexpr uint64_t kDistantOfficerTeleportCooldownMs = 8000;

    inline bool ShouldTeleportDistantOfficer(float distanceSquared) noexcept
    {
        return distanceSquared > kFollowTeleportDistanceSquared;
    }

    inline bool IsSafeSquadTeleportLanding(
        float distanceSquaredFromPlayer,
        bool separatedFromOtherSquadMembers) noexcept
    {
        return distanceSquaredFromPlayer >= kSafeTeleportMinPlayerDistanceSquared &&
            distanceSquaredFromPlayer <= kSafeTeleportMaxPlayerDistanceSquared &&
            separatedFromOtherSquadMembers;
    }
}
