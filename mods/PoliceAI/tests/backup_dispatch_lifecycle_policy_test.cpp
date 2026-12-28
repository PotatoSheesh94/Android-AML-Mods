#include "backup_dispatch_lifecycle_policy.h"
#include <cassert>

int main()
{
    using policeai::ShouldTimeoutPendingBackupDispatch;
    using policeai::kPendingBackupDispatchTimeoutMs;

    constexpr uint64_t start = 1000;
    assert(!ShouldTimeoutPendingBackupDispatch(start, start, true, false));
    assert(!ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs - 1, start, true, false));
    assert(ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs, start, true, false));
    assert(ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs + 5000, start, true, false));

    // No pending request or an already-created response vehicle is not a
    // stalled pre-spawn dispatch.
    assert(!ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs, start, false, false));
    assert(!ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs, start, true, true));

    // A missing start timestamp and a reset/backwards clock must not produce
    // an unsigned underflow and an immediate false timeout.
    assert(!ShouldTimeoutPendingBackupDispatch(
        start + kPendingBackupDispatchTimeoutMs, 0, true, false));
    assert(!ShouldTimeoutPendingBackupDispatch(start, start + 1, true, false));
    return 0;
}
