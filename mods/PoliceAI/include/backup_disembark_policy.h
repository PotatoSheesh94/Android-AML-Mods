#pragma once

namespace policeai
{
    enum class BackupExitTaskStage
    {
        None,
        Normal,
        Immediate,
        LeaveAnyCar
    };

    inline BackupExitTaskStage NextBackupExitTaskStage(
        bool stillInExpectedVehicle,
        bool normalExitIssued,
        bool immediateExitIssued,
        bool leaveAnyCarIssued) noexcept
    {
        if (!stillInExpectedVehicle)
            return BackupExitTaskStage::None;
        if (!normalExitIssued)
            return BackupExitTaskStage::Normal;
        if (!immediateExitIssued)
            return BackupExitTaskStage::Immediate;
        return leaveAnyCarIssued ? BackupExitTaskStage::LeaveAnyCar : BackupExitTaskStage::LeaveAnyCar;
    }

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
