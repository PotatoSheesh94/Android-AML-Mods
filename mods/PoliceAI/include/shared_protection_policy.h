#pragma once

#include <cstddef>

namespace policeai
{
    // Distribute managed officers across the connected player list in a
    // stable round-robin pattern. The list is ordered with the local player
    // first, followed by live SA:COOP PLAYER2 copies.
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

    // Select the player with the fewest currently assigned backup officers.
    // The caller can break ties by choosing the nearest player position.
    inline std::size_t SelectLeastCoveredPlayerIndex(
        const std::size_t* assignmentCounts,
        std::size_t playerCount) noexcept
    {
        if (!assignmentCounts || playerCount == 0)
            return playerCount;

        std::size_t selected = 0;
        for (std::size_t i = 1; i < playerCount; ++i)
        {
            if (assignmentCounts[i] < assignmentCounts[selected])
                selected = i;
        }
        return selected;
    }
}
