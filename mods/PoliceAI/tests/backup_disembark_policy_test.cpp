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
    return 0;
}
