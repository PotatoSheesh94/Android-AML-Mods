#pragma once

namespace policeai
{
    inline bool ShouldIssueBackupVehicleExit(
        bool pedValid,
        bool pedAlive,
        bool inAnyCar,
        bool inExpectedVehicle) noexcept
    {
        return pedValid && pedAlive && inAnyCar && inExpectedVehicle;
    }
    inline bool ShouldEscalateBackupVehicleExit(
        bool normalExitTimedOut,
        bool stillInExpectedVehicle) noexcept
    {
        return normalExitTimedOut && stillInExpectedVehicle;
    }
}
