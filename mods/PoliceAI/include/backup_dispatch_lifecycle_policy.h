#pragma once

#include <cstdint>

namespace policeai
{
    // A response request may wait for model streaming and pool capacity, but
    // it must eventually release the dispatch slot if no vehicle or team was
    // created. The timer is driven by the active gameplay update loop.
    constexpr uint64_t kPendingBackupDispatchTimeoutMs = 45000;

    inline bool ShouldTimeoutPendingBackupDispatch(
        uint64_t now,
        uint64_t dispatchStartedAtMs,
        bool hasPendingBackup,
        bool hasActiveBackupVehicle) noexcept
    {
        if (!hasPendingBackup || hasActiveBackupVehicle ||
            dispatchStartedAtMs == 0 || now < dispatchStartedAtMs)
            return false;
        return now - dispatchStartedAtMs >= kPendingBackupDispatchTimeoutMs;
    }
}
