#pragma once

#include <cstdint>

namespace policeai
{
    // Monotonic elapsed-time check. The ordering guard is required because
    // unsigned subtraction wraps when the observation time predates the start.
    inline bool HasTimedOut(uint64_t nowMs, uint64_t startedAtMs, uint64_t timeoutMs) noexcept
    {
        return nowMs >= startedAtMs && nowMs - startedAtMs >= timeoutMs;
    }
}
