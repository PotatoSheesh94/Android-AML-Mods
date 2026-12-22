#include "scripted_task_guard.h"

#include <cassert>

int main()
{
    using policeai::ShouldSuppressTaskRecordCommand;

    assert(!ShouldSuppressTaskRecordCommand(false, true, true, 1000, 500, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, false, false, 1000, 500, 2500));
    assert(ShouldSuppressTaskRecordCommand(true, true, true, 100000, 500, 2500));
    assert(ShouldSuppressTaskRecordCommand(true, true, false, 2000, 1000, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, true, false, 4000, 1000, 2500));
    assert(!ShouldSuppressTaskRecordCommand(true, true, false, 500, 1000, 2500));

    return 0;
}
