#pragma once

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
}
