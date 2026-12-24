#pragma once

#include <cstdint>

namespace policeai
{
    constexpr uint64_t kBackupRequestCooldownMs = 5000;
    constexpr int kLAPDBackupOfficerCount = 4;

    inline bool CanAdoptLAPDPatrolCrew(int crewCount) noexcept
    {
        return crewCount >= 3 && crewCount <= kLAPDBackupOfficerCount;
    }

    inline bool IsBackupRequestOnCooldown(uint64_t now, uint64_t lastRequest) noexcept
    {
        return lastRequest != 0 &&
            (now < lastRequest || now - lastRequest < kBackupRequestCooldownMs);
    }
}
