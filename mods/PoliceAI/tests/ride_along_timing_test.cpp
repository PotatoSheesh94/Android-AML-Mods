#include "ride_along_timing.h"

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
    return 0;
}
