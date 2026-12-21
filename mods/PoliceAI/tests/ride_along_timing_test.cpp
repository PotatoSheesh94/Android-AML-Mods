#include "ride_along_timing.h"
#include "officer_combat_policy.h"
#include "backup_arrival_policy.h"

#include <cassert>
#include <cstdint>
#include <limits>

int main()
{
    using policeai::HasTimedOut;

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
    // Backup officers should not remain trapped in the cruiser when the
    // player ignores the transport prompt. The grace period is deadline-based.
    using policeai::ShouldDefaultToPatrolCruiser;
    assert(!ShouldDefaultToPatrolCruiser(false, 7000, 6000));
    assert(!ShouldDefaultToPatrolCruiser(true, 5999, 6000));
    assert(ShouldDefaultToPatrolCruiser(true, 6000, 6000));
    assert(ShouldDefaultToPatrolCruiser(true, 9000, 6000));
    assert(!ShouldDefaultToPatrolCruiser(true, 9000, 0));

    // Nearby gunfire, nearby criminals, and unrelated damage do not justify retaliation.
    using policeai::ShouldRetaliateToPed;
    assert(!ShouldRetaliateToPed(false, false, false));
    assert(!ShouldRetaliateToPed(true, true, false));
    assert(!ShouldRetaliateToPed(true, false, true));
    assert(ShouldRetaliateToPed(true, false, false));

    // Automatic defense only interrupts idle team modes.
    using policeai::ShouldAutoDefend;
    assert(ShouldAutoDefend(true, false, false));
    assert(ShouldAutoDefend(false, true, false));
    assert(ShouldAutoDefend(false, false, true));
    assert(!ShouldAutoDefend(false, false, false));

    return 0;
}
