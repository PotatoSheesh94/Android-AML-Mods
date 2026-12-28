#include "backup_arrival_policy.h"
#include <cassert>

int main()
{
    using policeai::IsWithinBackupArrivalPlayerRadius;

    // Keep the existing tighter arrival radius for a player on foot.
    assert(IsWithinBackupArrivalPlayerRadius(true, 9.0f * 9.0f));
    assert(!IsWithinBackupArrivalPlayerRadius(true, 9.1f * 9.1f));

    // A cruiser may finish its response near the player's vehicle instead of
    // circling indefinitely while trying to reach an awkward road-node point.
    assert(IsWithinBackupArrivalPlayerRadius(false, 14.0f * 14.0f));
    assert(!IsWithinBackupArrivalPlayerRadius(false, 14.1f * 14.1f));
    assert(!IsWithinBackupArrivalPlayerRadius(false, 15.0f * 15.0f));
    return 0;
}
