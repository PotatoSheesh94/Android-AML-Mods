#pragma once

#include <cstdint>

namespace policeai
{
    // Keep a disconnected player's squad through short network/streaming gaps.
    // After the grace period, its surviving officers can be reassigned.
    inline bool ShouldExpireSharedSquad(
        bool playerStillConnected,
        uint64_t nowMs,
        uint64_t lastSeenMs,
        uint64_t graceMs) noexcept
    {
        return !playerStillConnected && nowMs >= lastSeenMs &&
            nowMs - lastSeenMs >= graceMs;
    }
}
