#pragma once

#include <cstdint>

namespace policeai
{
    constexpr float kFollowPathStallMinDistance = 8.0f;
    constexpr float kFollowPathProgressThreshold = 1.25f;
    constexpr uint64_t kFollowPathProgressSampleMs = 1500;
    constexpr uint64_t kFollowPathStallRecoveryMs = 4500;

    inline bool IsFollowPathStalled(float targetDistance, float progressDistance,
        uint64_t stalledDurationMs) noexcept
    {
        return targetDistance > kFollowPathStallMinDistance &&
            progressDistance < kFollowPathProgressThreshold &&
            stalledDurationMs >= kFollowPathStallRecoveryMs;
    }

    inline bool ShouldIssueFollowFootsteps(bool taskAlreadyIssued) noexcept
    {
        return !taskAlreadyIssued;
    }
}
