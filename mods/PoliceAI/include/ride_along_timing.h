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

    // Do not let the backup-spawn retry scheduler pull a rider back out of
    // the player's vehicle or replace a passenger task already owned by the
    // ride-along scheduler.
    inline bool ShouldRetryBackupVehicleEntry(
        int currentVehicleHandle,
        int backupVehicleHandle,
        bool rideAlongActive,
        int rideAlongVehicleHandle,
        bool rideAlongTracked) noexcept
    {
        if (currentVehicleHandle == backupVehicleHandle)
            return false;
        if (rideAlongActive &&
            (currentVehicleHandle == rideAlongVehicleHandle || rideAlongTracked))
            return false;
        return true;
    }
}
