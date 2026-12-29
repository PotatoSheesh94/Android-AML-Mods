#pragma once

#include <cstddef>
#include <cstdint>

namespace policeai
{
    // Suppress a task command only while its matching native task record is
    // active and its opcode-specific retry interval has not elapsed. Keep this
    // interval aligned with the controller's timeout so stale task records do
    // not block a legitimate retry for twice as long as the task can run.
    inline bool ShouldSuppressTaskRecordCommand(
        bool hasActiveRecord,
        bool hasPreviousStamp,
        uint64_t nowMs,
        uint64_t previousIssuedAtMs,
        uint64_t minimumRetryMs) noexcept
    {
        if (!hasActiveRecord || !hasPreviousStamp)
            return false;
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
