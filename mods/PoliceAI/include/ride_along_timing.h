#pragma once

#include <cstdint>

namespace policeai
{
    inline constexpr uint64_t kRideAlongTaskTimeoutMs = 12000;
    // Leave a two-second gap after the native task expires before allowing
    // a manual retry, so an old enter-car task cannot overlap a new one.
    inline constexpr uint64_t kRideAlongMonitorTimeoutMs = 14000;

    // Monotonic elapsed-time check. The ordering guard is required because
    // unsigned subtraction wraps when the observation time predates the start.
    inline bool HasTimedOut(uint64_t nowMs, uint64_t startedAtMs, uint64_t timeoutMs) noexcept
    {
        return nowMs >= startedAtMs && nowMs - startedAtMs >= timeoutMs;
    }
}
