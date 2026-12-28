#pragma once

#include <cstdint>

namespace policeai
{
    enum class PlayerPoliceRelationship : int
    {
        None = 0,
        Respect = 1,
        Like = 2,
        Dislike = 3,
        Hate = 4
    };

    constexpr uint64_t kPlayerPoliceIdentityRefreshMs = 5000;

    // Mirror the normal ambient response to a COP ped for the local PLAYER1
    // relationship slot. Mission ped types (24-31) are deliberately excluded.
    inline int GetPlayerPoliceIdentityRelationship(int pedType) noexcept
    {
        if (pedType == 6)
            return static_cast<int>(PlayerPoliceRelationship::Respect);
        if ((pedType >= 7 && pedType <= 16) || pedType == 20)
            return static_cast<int>(PlayerPoliceRelationship::Hate);
        if (pedType == 17)
            return static_cast<int>(PlayerPoliceRelationship::Dislike);
        if (pedType == 4 || pedType == 5 ||
            (pedType >= 18 && pedType <= 19) ||
            (pedType >= 21 && pedType <= 23))
            return static_cast<int>(PlayerPoliceRelationship::Like);
        return static_cast<int>(PlayerPoliceRelationship::None);
    }

    inline bool ShouldRefreshPlayerPoliceIdentity(
        bool playerValid,
        bool scriptEngineReady,
        uint64_t now,
        uint64_t lastRefresh) noexcept
    {
        return playerValid && scriptEngineReady &&
            (lastRefresh == 0 || now < lastRefresh ||
             now - lastRefresh >= kPlayerPoliceIdentityRefreshMs);
    }
}
