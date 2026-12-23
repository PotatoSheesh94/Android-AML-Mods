#pragma once

#include <cstddef>
#include <cstdint>
#include "backup_response_policy.h"

namespace policeai
{
    // Suppress a repeated task only while its matching native task record is
    // active. A changed target can be retried after the opcode-specific window.
    inline bool ShouldSuppressTaskRecordCommand(
        bool hasActiveRecord,
        bool hasPreviousStamp,
        bool sameCommand,
        uint64_t nowMs,
        uint64_t previousIssuedAtMs,
        uint64_t minimumRetryMs) noexcept
    {
        if (!hasActiveRecord || !hasPreviousStamp)
            return false;
        if (sameCommand)
            return true;
        return nowMs >= previousIssuedAtMs &&
            nowMs - previousIssuedAtMs < minimumRetryMs;
    }

    // Keep a reserve for SA:COOP's own remote-ped tasks when the shared
    // 128-entry GTA table is nearly full. Cleanup/exit tasks are never deferred.
    inline bool ShouldDeferTaskRecordCommand(
        bool isTrackedTask,
        bool isCleanupTask,
        std::size_t occupiedRecords,
        std::size_t highWatermark) noexcept
    {
        return isTrackedTask && !isCleanupTask &&
            highWatermark > 0 && occupiedRecords >= highWatermark;
    }
}
