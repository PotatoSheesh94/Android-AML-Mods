#include "scripted_task_guard.h"

#include <cassert>

int main()
{
    using policeai::ShouldSuppressTaskRecordCommand;

    assert(!ShouldSuppressTaskRecordCommand(false, true, 1000, 500, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, false, 1000, 500, 2500));
    // Identical and changed commands share the configured retry interval.
    // The old implementation doubled identical-command suppression, delaying
    // passenger-entry retries to 24 seconds and exit retries to 6 seconds.
    assert(ShouldSuppressTaskRecordCommand(true, true, 2999, 500, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 3000, 500, 2500));
    assert(ShouldSuppressTaskRecordCommand(true, true, 3499, 1000, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 3500, 1000, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 500, 1000, 2500));

    // Passenger entry, driver entry, and vehicle exit use their actual
    // opcode retry windows without a second multiplier.
    assert(ShouldSuppressTaskRecordCommand(true, true, 12999, 1000, 12000));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 13000, 1000, 12000));
    assert(ShouldSuppressTaskRecordCommand(true, true, 3999, 1000, 3000));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 4000, 1000, 3000));
    assert(ShouldSuppressTaskRecordCommand(true, true, 10999, 1000, 10000));
    assert(!ShouldSuppressTaskRecordCommand(true, true, 11000, 1000, 10000));

    using policeai::ShouldDeferTaskRecordCommand;
    assert(!ShouldDeferTaskRecordCommand(false, false, 128, 112));
    assert(!ShouldDeferTaskRecordCommand(true, true, 128, 112));
    assert(!ShouldDeferTaskRecordCommand(true, false, 111, 112));
    assert(ShouldDeferTaskRecordCommand(true, false, 112, 112));
    assert(ShouldDeferTaskRecordCommand(true, false, 128, 112));

    return 0;
}
