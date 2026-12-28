#pragma once

#include <cstdint>

namespace policeai
{
    // Only recover a squad when an officer is more than 250 metres away.
    // Normal follow movement gets ample time to catch up before any warp.
    constexpr float kFollowTeleportDistanceSquared = 250.0f * 250.0f;
    constexpr float kSafeTeleportMinPlayerDistanceSquared = 14.0f * 14.0f;
    constexpr float kSafeTeleportMaxPlayerDistanceSquared = 28.0f * 28.0f;
    constexpr float kSafeTeleportSquadSpacingSquared = 10.0f * 10.0f;
    constexpr float kSafeInteriorTeleportMinPlayerDistanceSquared = 5.0f * 5.0f;
    constexpr float kSafeInteriorTeleportMaxPlayerDistanceSquared = 12.0f * 12.0f;
    constexpr float kSafeInteriorTeleportSquadSpacingSquared = 6.0f * 6.0f;
    constexpr uint64_t kDistantOfficerTeleportCooldownMs = 30000;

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

    inline bool IsSafeInteriorSquadTeleportLanding(
        float distanceSquaredFromPlayer,
        bool separatedFromOtherSquadMembers) noexcept
    {
        return distanceSquaredFromPlayer >= kSafeInteriorTeleportMinPlayerDistanceSquared &&
            distanceSquaredFromPlayer <= kSafeInteriorTeleportMaxPlayerDistanceSquared &&
            separatedFromOtherSquadMembers;
    }
}
