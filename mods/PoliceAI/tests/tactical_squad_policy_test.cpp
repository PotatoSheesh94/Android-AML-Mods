#include "tactical_squad_policy.h"
#include <cassert>

int main()
{
    using namespace policeai;

    assert(SelectTacticalOfficerRole(0, true) == TacticalOfficerRole::Driver);
    assert(SelectTacticalOfficerRole(0, false) == TacticalOfficerRole::Advance);
    assert(SelectTacticalOfficerRole(1, false) == TacticalOfficerRole::Flank);
    assert(SelectTacticalOfficerRole(2, false) == TacticalOfficerRole::Perimeter);
    assert(SelectTacticalOfficerRole(3, false) == TacticalOfficerRole::Patrol);
    assert(SelectTacticalOfficerRole(4, false) == TacticalOfficerRole::Advance);

    const TacticalOffset a = SelectMilitaryFormationOffset(0);
    const TacticalOffset b = SelectMilitaryFormationOffset(1);
    assert(a.x < 0.0f && b.x > 0.0f && a.y == b.y);
    assert(SelectMilitaryFormationOffset(8).x == a.x);
    assert(SelectMilitaryFormationOffset(8).y == a.y);

    assert(!ShouldRunDistantSquadRecoveryScan(1000, 500));
    assert(ShouldRunDistantSquadRecoveryScan(2000, 500));
    assert(ShouldRunDistantSquadRecoveryScan(100, 500));

    assert(ShouldRetainTemporarilyMissingOfficer(1000, 1000));
    assert(ShouldRetainTemporarilyMissingOfficer(
        1000 + kMissingOfficerGraceMs - 1, 1000));
    assert(!ShouldRetainTemporarilyMissingOfficer(
        1000 + kMissingOfficerGraceMs, 1000));

    assert(ShouldRefreshTacticalPosition(1000, 900, true, false));
    assert(ShouldRefreshTacticalPosition(1000, 900, false, true));
    assert(!ShouldRefreshTacticalPosition(1000, 900, false, false));
    assert(ShouldRefreshTacticalPosition(
        900 + kTacticalPositionRefreshMs, 900, false, false));

    assert(!ShouldMarkAreaSecured(true, 20000, 1000));
    assert(!ShouldMarkAreaSecured(false, 10999, 1000));
    assert(ShouldMarkAreaSecured(false, 11000, 1000));

    assert(!ShouldRequestNearbySquadReinforcement(
        false, false, false, 10000, 0, 5000));
    assert(!ShouldRequestNearbySquadReinforcement(
        true, true, false, 10000, 0, 5000));
    assert(!ShouldRequestNearbySquadReinforcement(
        true, false, true, 10000, 0, 5000));
    assert(ShouldRequestNearbySquadReinforcement(
        true, false, false, 10000, 0, 5000));
    assert(!ShouldRequestNearbySquadReinforcement(
        true, false, false, 12000, 10000, 5000));
    assert(ShouldRequestNearbySquadReinforcement(
        true, false, false, 15000, 10000, 5000));

    assert(!ShouldReplaceMissingGroundVehicle(2000, 1000, true, false, false));
    assert(ShouldReplaceMissingGroundVehicle(
        4000, 1000, true, false, false));
    assert(!ShouldReplaceMissingGroundVehicle(
        4000, 1000, false, false, false));
    assert(!ShouldReplaceMissingGroundVehicle(
        4000, 1000, true, true, false));
    assert(!ShouldReplaceMissingGroundVehicle(
        4000, 1000, true, false, true));
    assert(!ShouldReplaceMissingGroundVehicle(
        1000, 2000, true, false, false));
    assert(!ShouldReplaceMissingGroundVehicle(
        4000, 0, true, false, false));

    assert(!ShouldReplaceMissingAirSupport(2000, 1000, true, false));
    assert(ShouldReplaceMissingAirSupport(4000, 1000, true, false));
    assert(!ShouldReplaceMissingAirSupport(4000, 1000, false, false));
    assert(!ShouldReplaceMissingAirSupport(4000, 1000, true, true));
    return 0;
}
