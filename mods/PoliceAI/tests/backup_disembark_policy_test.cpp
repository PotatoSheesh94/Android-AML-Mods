#include <cassert>
#include "backup_disembark_policy.h"

int main()
{
    using policeai::ShouldIssueBackupVehicleExit;
    assert(ShouldIssueBackupVehicleExit(true, true, true, true));
    assert(!ShouldIssueBackupVehicleExit(false, true, true, true));
    assert(!ShouldIssueBackupVehicleExit(true, false, true, true));
    assert(!ShouldIssueBackupVehicleExit(true, true, false, true));
    assert(!ShouldIssueBackupVehicleExit(true, true, true, false));
    using policeai::ShouldEscalateBackupVehicleExit;
    assert(ShouldEscalateBackupVehicleExit(true, true));
    assert(!ShouldEscalateBackupVehicleExit(false, true));
    assert(!ShouldEscalateBackupVehicleExit(true, false));
    assert(!ShouldEscalateBackupVehicleExit(false, false));
    using policeai::BackupExitTaskStage;
    using policeai::NextBackupExitTaskStage;
    assert(NextBackupExitTaskStage(false, true, false) == BackupExitTaskStage::None);
    assert(NextBackupExitTaskStage(true, false, false) == BackupExitTaskStage::Normal);
    assert(NextBackupExitTaskStage(true, true, false) == BackupExitTaskStage::Immediate);
    assert(NextBackupExitTaskStage(true, true, true) == BackupExitTaskStage::LeaveAnyCar);
    return 0;
}
