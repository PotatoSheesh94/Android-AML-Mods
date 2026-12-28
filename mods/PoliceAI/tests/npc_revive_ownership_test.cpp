#include "npc_revive_ownership_policy.h"

#include <cassert>
#include <cstdint>

int main()
{
    using policeai::IsLocallyReviveablePed;
    using policeai::kPedCreatedByGame;

    assert(kPedCreatedByGame == 1);
    assert(IsLocallyReviveablePed(1, false));
    assert(!IsLocallyReviveablePed(2, false));
    assert(!IsLocallyReviveablePed(0, false));
    assert(!IsLocallyReviveablePed(3, false));
    assert(IsLocallyReviveablePed(2, true));
    assert(IsLocallyReviveablePed(1, true));
    return 0;
}
