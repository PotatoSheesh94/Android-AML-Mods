#pragma once

#include <cstdint>
#include "backup_response_policy.h"

namespace policeai {

// Suppress a repeated task only when its matching native scripted-task record
// is still active. A changed target is allowed after the opcode's retry window.
inline bool ShouldSuppressTaskRecordCommand(
    bool hasActiveRecord,
    bool hasPreviousStamp,
    bool sameCommand,
    uint64_t nowMs,
    uint64_t previousIssuedAtMs,
    uint64_t minimumRetryMs)
{
    if (!hasActiveRecord || !hasPreviousStamp)
        return false;
    if (sameCommand)
        return true;
    return nowMs >= previousIssuedAtMs &&
        nowMs - previousIssuedAtMs < minimumRetryMs;
}

} // namespace policeai
