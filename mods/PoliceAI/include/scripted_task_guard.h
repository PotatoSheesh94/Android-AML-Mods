#pragma once

#include <cstddef>
#include <cstdint>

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
        // An identical order is blocked for longer, but never forever: a
        // stale task record would otherwise stop drive and exit retries.
        const uint64_t window = sameCommand ? minimumRetryMs * 2 : minimumRetryMs;
        return nowMs >= previousIssuedAtMs &&
            nowMs - previousIssuedAtMs < window;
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
