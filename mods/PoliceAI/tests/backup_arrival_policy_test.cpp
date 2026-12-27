#include "backup_arrival_policy.h"
#include <cassert>

int main()
{
    using policeai::IsWithinBackupArrivalPlayerRadius;

    // Keep the existing tighter arrival radius for a player on foot.
    assert(IsWithinBackupArrivalPlayerRadius(true, 12.0f * 12.0f));
    assert(!IsWithinBackupArrivalPlayerRadius(true, 12.1f * 12.1f));

    // A cruiser may finish its response near the player's vehicle instead of
    // circling indefinitely while trying to reach an awkward road-node point.
    assert(IsWithinBackupArrivalPlayerRadius(false, 20.0f * 20.0f));
    assert(!IsWithinBackupArrivalPlayerRadius(false, 20.1f * 20.1f));
    assert(!IsWithinBackupArrivalPlayerRadius(false, 21.0f * 21.0f));
    return 0;
}
