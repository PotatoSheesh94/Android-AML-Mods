#include "backup_response_policy.h"

#include <cassert>

int main()
{
    using namespace policeai;

    assert(!IsBackupDispatchLocationReady(false, 0));
    assert(IsBackupDispatchLocationReady(true, 0));
    assert(!IsBackupDispatchLocationReady(true, 1));
    assert(!IsBackupDispatchLocationReady(true, -1));

    assert(!AreBackupDispatchModelsReady(false, false, true, false));
    assert(!AreBackupDispatchModelsReady(true, false, true, true));
    assert(!AreBackupDispatchModelsReady(true, true, true, false));
    assert(AreBackupDispatchModelsReady(true, true, false, false));
    assert(AreBackupDispatchModelsReady(true, true, true, true));

    assert(ShouldIssueBackupVehicleOrder(false, false, false));
    assert(ShouldIssueBackupVehicleOrder(true, true, false));
    assert(ShouldIssueBackupVehicleOrder(true, false, true));
    assert(!ShouldIssueBackupVehicleOrder(true, false, false));

    assert(kBackupEntryRetryIntervalMs == 2500);
    assert(kBackupVehicleTaskRetryMs == 7000);
    assert(kBackupVehicleTaskTargetChangeCooldownMs == 2500);
    assert(kConvoyPlayerVehicleDetectionGraceMs == 3000);
    assert(kConvoyAssignmentRecoveryGraceMs >= 10000);
    assert(kBackupResponseSpawnOffset < 180.0f);
    assert(kBackupResponseCruiseSpeed == 45.0f);
    assert(kBackupRushDrivingStyle == 2);
    assert(kBackupEmergencyDrivingStyle == 2);
    assert(kBackupEscortDrivingStyle == 2);
    assert(kBackupResponseNearSpeed < kBackupResponseCruiseSpeed);
    assert(kBackupResponseTargetRefreshDistanceSquared < 625.0f);

    return 0;
}
