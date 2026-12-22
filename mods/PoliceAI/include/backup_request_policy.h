#pragma once

#include <cstdint>

namespace policeai
{
    constexpr uint64_t kBackupRequestCooldownMs = 2500;

    inline bool IsBackupRequestOnCooldown(uint64_t now, uint64_t lastRequest) noexcept
    {
        return lastRequest != 0 &&
            (now < lastRequest || now - lastRequest < kBackupRequestCooldownMs);
    }
}
