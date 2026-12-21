#pragma once

namespace policeai
{
    inline bool ShouldIssueFollowFootsteps(bool taskAlreadyIssued) noexcept
    {
        return !taskAlreadyIssued;
    }
}
