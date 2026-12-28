#include "player_police_identity_policy.h"

#include <cassert>
#include <initializer_list>

int main()
{
    using policeai::GetPlayerPoliceIdentityRelationship;
    using policeai::PlayerPoliceRelationship;

    assert(GetPlayerPoliceIdentityRelationship(6) == static_cast<int>(PlayerPoliceRelationship::Respect));
    for (int gangType = 7; gangType <= 16; ++gangType)
        assert(GetPlayerPoliceIdentityRelationship(gangType) == static_cast<int>(PlayerPoliceRelationship::Hate));
    assert(GetPlayerPoliceIdentityRelationship(20) == static_cast<int>(PlayerPoliceRelationship::Hate));
    assert(GetPlayerPoliceIdentityRelationship(17) == static_cast<int>(PlayerPoliceRelationship::Dislike));

    for (int civilianType : {4, 5, 18, 19, 21, 22, 23})
        assert(GetPlayerPoliceIdentityRelationship(civilianType) == static_cast<int>(PlayerPoliceRelationship::Like));

    // Player and mission-specific ped types are not globally rewritten.
    for (int excludedType : {0, 1, 2, 3, 24, 25, 26, 27, 28, 29, 30, 31})
        assert(GetPlayerPoliceIdentityRelationship(excludedType) == static_cast<int>(PlayerPoliceRelationship::None));

    using policeai::ShouldRefreshPlayerPoliceIdentity;
    assert(ShouldRefreshPlayerPoliceIdentity(true, true, 1000, 0));
    assert(ShouldRefreshPlayerPoliceIdentity(true, true, 7000, 1000));
    assert(ShouldRefreshPlayerPoliceIdentity(true, true, 500, 1000));
    assert(!ShouldRefreshPlayerPoliceIdentity(false, true, 7000, 1000));
    assert(!ShouldRefreshPlayerPoliceIdentity(true, false, 7000, 1000));
    assert(!ShouldRefreshPlayerPoliceIdentity(true, true, 5999, 1000));
}
