#pragma once

#include <cstdint>

namespace policeai
{
    inline constexpr uint64_t kBackupTransportChoiceTimeoutMs = 6000;

    // The transport prompt is temporary. If the player does not select a
    // transport within the grace period, safely default to officers exiting
    // and remaining with the parked response cruiser.
    inline bool ShouldDefaultToPatrolCruiser(
        bool awaitingChoice,
        uint64_t nowMs,
        uint64_t deadlineMs) noexcept
    {
        return awaitingChoice && deadlineMs != 0 && nowMs >= deadlineMs;
    }
}
