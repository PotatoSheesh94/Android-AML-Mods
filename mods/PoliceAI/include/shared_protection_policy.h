#pragma once

#include <cstddef>

namespace policeai
{
    // Squad capacity is limited only by the number of live backup officers
    // available to the mod, not by a fixed per-player cap.
    constexpr std::size_t kMaxSharedSquadOfficers = static_cast<std::size_t>(-1);
    inline bool CanAssignSharedSquadOfficer(std::size_t currentCount) noexcept
    {
        return currentCount < kMaxSharedSquadOfficers;
    }

    // Choose the least-populated squad. startIndex rotates tie-breaking so
    // equal-sized squads receive new officers in a fair round-robin order.
    inline std::size_t FindLeastPopulatedSharedSquad(
        const std::size_t* squadCounts,
        std::size_t squadCount,
        std::size_t startIndex) noexcept
    {
        if (!squadCounts || squadCount == 0)
            return static_cast<std::size_t>(-1);

        std::size_t bestIndex = static_cast<std::size_t>(-1);
        std::size_t bestCount = static_cast<std::size_t>(-1);
        startIndex %= squadCount;
        for (std::size_t offset = 0; offset < squadCount; ++offset)
        {
            const std::size_t index = (startIndex + offset) % squadCount;
            if (squadCounts[index] < bestCount)
            {
                bestCount = squadCounts[index];
                bestIndex = index;
            }
        }
        return bestIndex;
    }

    // Legacy index helper retained for source compatibility. Live ownership
    // is stored in persistent per-player squads and never rotates by index.
    inline std::size_t SharedProtectionPlayerIndex(
        std::size_t officerIndex,
        std::size_t playerCount) noexcept
    {
        return playerCount == 0 ? 0 : officerIndex % playerCount;
    }

    // A hostile NPC should be assigned to only one player squad during a
    // shared-protection scan. This prevents every squad converging on one
    // attacker when several players are close together.
    inline bool IsUnclaimedSharedThreatTarget(
        int candidateHandle,
        const int* claimedHandles,
        std::size_t claimedCount) noexcept
    {
        if (candidateHandle < 0)
            return false;
        for (std::size_t i = 0; i < claimedCount; ++i)
            if (claimedHandles && claimedHandles[i] == candidateHandle)
                return false;
        return true;
    }

    // Remote-player squads may board only when their assigned player is
    // the confirmed driver and the vehicle exposes at least one passenger seat.
    inline bool ShouldBoardSharedPlayerVehicle(
        bool playerHandleValid,
        bool playerIsDriver,
        bool hasPassengerSeats) noexcept
    {
        return playerHandleValid && playerIsDriver && hasPassengerSeats;
    }

}
