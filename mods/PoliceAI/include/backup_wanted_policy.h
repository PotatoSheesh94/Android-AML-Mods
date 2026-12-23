#pragma once

namespace policeai
{
    constexpr int kSwatWantedLevelThreshold = 4;

    inline bool ShouldAutoDispatchSwat(int wantedLevel, bool alreadyTriggered) noexcept
    {
        return wantedLevel >= kSwatWantedLevelThreshold && !alreadyTriggered;
    }
}
