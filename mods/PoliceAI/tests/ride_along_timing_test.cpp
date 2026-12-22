#include "ride_along_timing.h"
#include "officer_combat_policy.h"
#include "backup_arrival_policy.h"
#include "backup_request_policy.h"
#include "backup_follow_policy.h"

#include <cassert>
#include <cstdint>
#include <limits>

int main()
{
    using policeai::HasTimedOut;

    // Backup requests can be queued with a short 2.5-second debounce.
    using policeai::IsBackupRequestOnCooldown;
    assert(!IsBackupRequestOnCooldown(10000, 0));
    assert(IsBackupRequestOnCooldown(10001, 10000));
    assert(IsBackupRequestOnCooldown(12499, 10000));
    assert(!IsBackupRequestOnCooldown(12500, 10000));
    assert(IsBackupRequestOnCooldown(9999, 10000));

    // Follow footsteps is issued once, not replaced with repeated coordinate movement.
    using policeai::ShouldIssueFollowFootsteps;
    assert(ShouldIssueFollowFootsteps(false));
    assert(!ShouldIssueFollowFootsteps(true));

    // A pending timestamp slightly newer than the current tick must not
    // underflow into an immediate timeout.
    assert(!HasTimedOut(1000, 1001, 12000));
    assert(!HasTimedOut(1000, std::numeric_limits<uint64_t>::max(), 12000));

    // Normal elapsed-time boundaries.
    assert(!HasTimedOut(1000, 1000, 12000));
    assert(!HasTimedOut(14999, 1000, policeai::kRideAlongMonitorTimeoutMs));
    assert(HasTimedOut(15000, 1000, policeai::kRideAlongMonitorTimeoutMs));
    assert(HasTimedOut(25000, 1000, policeai::kRideAlongMonitorTimeoutMs));

    // Backup entry retries must not pull a rider back out of the player's car.
    using policeai::ShouldRetryBackupVehicleEntry;
    assert(!ShouldRetryBackupVehicleEntry(20, 10, true, 20, true));
    assert(!ShouldRetryBackupVehicleEntry(20, 10, true, 30, true));
    assert(!ShouldRetryBackupVehicleEntry(10, 10, true, 20, false));
    assert(ShouldRetryBackupVehicleEntry(-1, 10, false, -1, false));
    assert(ShouldRetryBackupVehicleEntry(-1, 10, true, 20, false));
    assert(!ShouldRetryBackupVehicleEntry(-1, 10, true, 20, true));
    using policeai::ShouldDisembarkOnArrival;
    assert(ShouldDisembarkOnArrival(true, true, false));
    assert(ShouldDisembarkOnArrival(true, false, false));
    assert(!ShouldDisembarkOnArrival(true, false, true));
    assert(ShouldDisembarkOnArrival(true, true, true));
    assert(!ShouldDisembarkOnArrival(false, true, false));
    assert(!ShouldDisembarkOnArrival(false, false, false));

    // Nearby gunfire, nearby criminals, and unrelated damage do not justify retaliation.
    using policeai::ShouldRetaliateToPed;
    assert(!ShouldRetaliateToPed(false, false, false, false));
    assert(!ShouldRetaliateToPed(true, true, false, false));
    assert(!ShouldRetaliateToPed(true, true, false, true) == false);
    assert(!ShouldRetaliateToPed(true, false, true, true));
    assert(ShouldRetaliateToPed(true, false, false, false));
    assert(ShouldRetaliateToPed(true, true, false, true));

    return 0;
}
