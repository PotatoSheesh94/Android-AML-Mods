#include "ride_along_timing.h"
#include "officer_combat_policy.h"
#include "shared_protection_policy.h"
#include "backup_arrival_policy.h"
#include "backup_request_policy.h"
#include "backup_driving_policy.h"
#include "convoy_driving_policy.h"
#include "backup_wanted_policy.h"
#include "backup_follow_policy.h"
#include "backup_teleport_policy.h"
#include "backup_road_node_policy.h"
#include "backup_blip_policy.h"
#include "collision_suppression_policy.h"
#include "native_crash_guard_policy.h"
#include "shared_squad_lifecycle.h"

#include <cassert>
#include <cstdint>
#include <limits>

int main()
{
    using policeai::HasTimedOut;

    // Disconnected remote-player squads survive transient stream gaps, then
    // expire so their officers can be reassigned to players still connected.
    using policeai::ShouldExpireSharedSquad;
    assert(!ShouldExpireSharedSquad(true, 20000, 0, 10000));
    assert(!ShouldExpireSharedSquad(false, 5000, 0, 10000));
    assert(ShouldExpireSharedSquad(false, 10000, 0, 10000));
    assert(!ShouldExpireSharedSquad(false, 5000, 10000, 10000));

    // LAPD backup uses a full four-officer detail in its four-seat cruiser.
    assert(policeai::kLAPDBackupOfficerCount == 4);
    assert(!policeai::CanAdoptLAPDPatrolCrew(2));
    assert(policeai::CanAdoptLAPDPatrolCrew(3));
    assert(policeai::CanAdoptLAPDPatrolCrew(4));
    assert(!policeai::CanAdoptLAPDPatrolCrew(5));
    const auto lsPolice = policeai::GetLAPDBackupCityProfile(policeai::kLAPDCityLosSantos);
    const auto sfPolice = policeai::GetLAPDBackupCityProfile(policeai::kLAPDCitySanFierro);
    const auto lvPolice = policeai::GetLAPDBackupCityProfile(policeai::kLAPDCityLasVenturas);
    const auto unknownPolice = policeai::GetLAPDBackupCityProfile(0);
    assert(lsPolice.pedModel == 280 && lsPolice.cruiserModel == 596);
    assert(sfPolice.pedModel == 281 && sfPolice.cruiserModel == 597);
    assert(lvPolice.pedModel == 282 && lvPolice.cruiserModel == 598);
    assert(unknownPolice.pedModel == 280 && unknownPolice.cruiserModel == 596);
    assert(policeai::IsLAPDBackupPedModel(280));
    assert(policeai::IsLAPDBackupPedModel(281));
    assert(policeai::IsLAPDBackupPedModel(282));
    assert(policeai::kLAPDMotorOfficerPedModel == 284);
    assert(policeai::kMotorcycleBackupMinimumVehicleSeparation == 22.0f);
    assert(policeai::IsSeparatedMotorcycleBackupSpawn(false, 0.0f));
    assert(policeai::IsSeparatedMotorcycleBackupSpawn(true, 22.0f * 22.0f));
    assert(!policeai::IsSeparatedMotorcycleBackupSpawn(true, 21.9f * 21.9f));
    assert(policeai::kMotorcycleBackupFollowStopDistance == 10.0f);

    // NPC revival only accepts a nearby dead NPC in the same area. Player
    // entities, managed backup officers, and vehicle occupants are excluded.
    assert(policeai::IsNpcReviveCandidate(0.0f, true, true, false, false, false));
    assert(policeai::IsNpcReviveCandidate(1.0f * 1.0f, true, true, false, false, false));
    assert(policeai::IsNpcReviveCandidate(2.5f * 2.5f, true, true, false, false, false));
    assert(!policeai::IsNpcReviveCandidate(3.01f * 3.01f, true, true, false, false, false));
    assert(!policeai::IsNpcReviveCandidate(1.0f, false, true, false, false, false));
    assert(!policeai::IsNpcReviveCandidate(1.0f, true, false, false, false, false));
    assert(!policeai::IsNpcReviveCandidate(1.0f, true, true, true, false, false));
    assert(!policeai::IsNpcReviveCandidate(1.0f, true, true, false, true, false));
    assert(!policeai::IsNpcReviveCandidate(1.0f, true, true, false, false, true));
    assert(policeai::ShouldDismountMotorcycleOfficer(10.0f * 10.0f, false));
    assert(policeai::ShouldDismountMotorcycleOfficer(10.0f * 10.0f, false));
    assert(!policeai::ShouldDismountMotorcycleOfficer(10.1f * 10.1f, false));
    assert(!policeai::ShouldDismountMotorcycleOfficer(0.0f, true));
    assert(policeai::IsLAPDBackupPedModel(policeai::kLAPDMotorOfficerPedModel));
    assert(!policeai::IsLAPDBackupPedModel(285));

    assert(policeai::SelectLAPDBackupDispatchType(false, false, 1) ==
        policeai::LAPDBackupDispatchType::Precinct);
    assert(policeai::SelectLAPDBackupDispatchType(false, false, 0) ==
        policeai::LAPDBackupDispatchType::RuralSheriff);
    assert(policeai::SelectLAPDBackupDispatchType(true, false, 0) ==
        policeai::LAPDBackupDispatchType::CoastGuard);
    assert(policeai::SelectLAPDBackupDispatchType(false, true, 1) ==
        policeai::LAPDBackupDispatchType::CoastGuard);
    const auto sheriffDispatch = policeai::GetLAPDBackupDispatchProfile(
        policeai::LAPDBackupDispatchType::RuralSheriff, 0);
    const auto coastGuardDispatch = policeai::GetLAPDBackupDispatchProfile(
        policeai::LAPDBackupDispatchType::CoastGuard, 2);
    const auto ruralCoastGuardDispatch = policeai::GetLAPDBackupDispatchProfile(
        policeai::LAPDBackupDispatchType::CoastGuard, 0);
    assert(sheriffDispatch.pedModel == 283 && sheriffDispatch.vehicleModel == 599);
    assert(sheriffDispatch.officerCount == 4);
    assert(coastGuardDispatch.pedModel == 281 && coastGuardDispatch.vehicleModel == 430);
    assert(coastGuardDispatch.officerCount == 2);
    assert(ruralCoastGuardDispatch.pedModel == 283 && ruralCoastGuardDispatch.vehicleModel == 430);
    assert(ruralCoastGuardDispatch.officerCount == 2);
    assert(policeai::IsRuralSheriffPedModel(283));
    assert(!policeai::IsRuralSheriffPedModel(288));
    assert(policeai::IsCoastGuardPredatorModel(430));
    assert(!policeai::IsCoastGuardPredatorModel(599));


    // Ground response and escort cars use GTA's native AVOID_CARS style.
    assert(policeai::kEmergencyDrivingStyle == 2);
    assert(policeai::kEmergencyResponseCruiseSpeed == 42.0f);
    assert(policeai::kEmergencyResponseRecoverySpeed == 20.0f);
    assert(policeai::kEscortMaximumSpeed == 55.0f);
    assert(policeai::kConvoyRoadTargetMaxOffsetSquared == 22.0f * 22.0f);
    assert(policeai::kConvoyRoadTargetMaxHeightDifference == 8.0f);
    assert(policeai::kConvoyRoadTargetRefreshDistanceSquared == 12.0f * 12.0f);
    using policeai::IsUsableConvoyRoadTarget;
    assert(IsUsableConvoyRoadTarget(0.0f, 0.0f));
    assert(IsUsableConvoyRoadTarget(22.0f * 22.0f, 8.0f));
    assert(!IsUsableConvoyRoadTarget(22.1f * 22.1f, 0.0f));
    assert(!IsUsableConvoyRoadTarget(10.0f * 10.0f, 8.1f));

    // Close-range escort vehicles may approach the player's actual formation
    // point over same-level open ground. Distant or elevated targets stay on
    // the GTA road graph, with stalled direct approaches using road recovery.
    using policeai::IsUsableDirectEscortTarget;
    using policeai::kDirectEscortTargetMaxDistanceSquared;
    using policeai::kDirectEscortTargetMaxHeightDifference;
    assert(IsUsableDirectEscortTarget(0.0f, 0.0f));
    assert(IsUsableDirectEscortTarget(28.0f * 28.0f, 3.5f));
    assert(!IsUsableDirectEscortTarget(28.1f * 28.1f, 0.0f));
    assert(!IsUsableDirectEscortTarget(10.0f * 10.0f, 3.6f));
    assert(kDirectEscortTargetMaxDistanceSquared == 28.0f * 28.0f);
    assert(kDirectEscortTargetMaxHeightDifference == 3.5f);
    using policeai::ShouldRecoverStalledEscortVehicle;
    using policeai::kDirectEscortStallMinimumRemainingDistanceSquared;
    assert(!ShouldRecoverStalledEscortVehicle(10000, 3000, 7.9f * 7.9f, 0.0f));
    assert(!ShouldRecoverStalledEscortVehicle(10000, 3000, 10.0f * 10.0f, 2.0f * 2.0f));
    assert(!ShouldRecoverStalledEscortVehicle(9999, 3000, 10.0f * 10.0f, 0.0f));
    assert(ShouldRecoverStalledEscortVehicle(10000, 3000, 10.0f * 10.0f, 0.0f));
    assert(kDirectEscortStallMinimumRemainingDistanceSquared == 8.0f * 8.0f);
    using policeai::kFlexibleEscortRoadTargetMaxPlayerOffset;
    using policeai::kFlexibleEscortAlternateMaxPlayerOffset;
    assert(kFlexibleEscortRoadTargetMaxPlayerOffset == 70.0f);
    assert(kFlexibleEscortAlternateMaxPlayerOffset == 88.0f);
    using policeai::ShouldRecoverStalledResponseVehicle;
    assert(!ShouldRecoverStalledResponseVehicle(6000, 0, 10000.0f, 0.0f));
    assert(!ShouldRecoverStalledResponseVehicle(6000, 1000, 10000.0f, 9.0f));
    assert(!ShouldRecoverStalledResponseVehicle(6000, 1000, 400.0f, 0.0f));
    assert(!ShouldRecoverStalledResponseVehicle(7999, 1000, 10000.0f, 0.0f));
    assert(ShouldRecoverStalledResponseVehicle(8000, 1000, 10000.0f, 0.0f));
    using policeai::ResponseCruiseSpeed;
    assert(policeai::TrafficFlowSpeed(0.0f, 15.0f) == 14.0f);
    assert(policeai::CreepPastSpeed(0.0f, 1999) == 0.0f);
    assert(policeai::CreepPastSpeed(0.0f, 2000) == 8.0f);
    assert(policeai::CornerSpeed(40.0f, 120.0f, 20.0f) == 14.0f);
    assert(policeai::CornerSpeed(40.0f, 60.0f, 20.0f) == 28.0f);
    assert(policeai::CornerSpeed(40.0f, 120.0f, 80.0f) == 40.0f);
    assert(policeai::CornerSpeed(40.0f, 0.0f, 3.0f) == 6.0f);
    assert(policeai::CornerSpeed(40.0f, 0.0f, 6.0f) == 10.0f);
    assert(policeai::CornerSpeed(40.0f, 130.0f, 20.0f) == 10.0f);
    assert(ResponseCruiseSpeed(10000.0f, 0) == 42.0f);
    assert(ResponseCruiseSpeed(10000.0f, 1) == 20.0f);
    assert(ResponseCruiseSpeed(100.0f, 0) == 12.0f);
    assert(ResponseCruiseSpeed(10000.0f, 0, true) == 12.0f);
    using policeai::IsUsableAlternateResponseNode;
    assert(!IsUsableAlternateResponseNode(39.0f * 39.0f, 20.0f * 20.0f));
    assert(!IsUsableAlternateResponseNode(20.0f * 20.0f, 7.0f * 7.0f));
    assert(IsUsableAlternateResponseNode(30.0f * 30.0f, 10.0f * 10.0f));
    using policeai::ResponseObstacleSpeed;
    assert(ResponseObstacleSpeed(4.0f) == 0.0f);
    assert(ResponseObstacleSpeed(8.0f) == 12.0f);
    assert(ResponseObstacleSpeed(14.0f) == 22.0f);
    assert(ResponseObstacleSpeed(22.0f) == 32.0f);
    assert(ResponseObstacleSpeed(30.0f) == 55.0f);
    assert(ResponseCruiseSpeed(10000.0f, 0, false, 4.0f) == 0.0f);
    assert(ResponseCruiseSpeed(10000.0f, 0, false, 8.0f) == 12.0f);
    assert(ResponseCruiseSpeed(10000.0f, 0, false, 14.0f) == 22.0f);
    assert(policeai::EscortObstacleSpeed(false, -1.0f) == 55.0f);
    assert(policeai::EscortObstacleSpeed(true, -1.0f) == 12.0f);
    assert(policeai::EscortObstacleSpeed(false, 8.0f) == 12.0f);
    assert(policeai::EscortObstacleSpeed(false, 14.0f) == 22.0f);
    // Escort speed follows the player's speed and adds catch-up when behind.
    assert(policeai::EscortCruiseSpeed(10.0f, 2.0f, 20.0f, 12.0f, false) == 10.0f);
    assert(policeai::EscortCruiseSpeed(28.0f, 30.0f, 40.0f, 12.0f, false) == 48.0f);
    assert(policeai::EscortCruiseSpeed(45.0f, 30.0f, 40.0f, 12.0f, false) == 55.0f);
    assert(policeai::EscortCruiseSpeed(30.0f, 30.0f, 40.0f, 12.0f, true) == 28.0f);

    using policeai::IsPedestrianInResponsePath;
    assert(IsPedestrianInResponsePath(1.0f, 0.0f));
    assert(IsPedestrianInResponsePath(17.9f, 2.9f));
    assert(!IsPedestrianInResponsePath(0.0f, 0.0f));
    assert(!IsPedestrianInResponsePath(22.0f, 0.0f));
    assert(!IsPedestrianInResponsePath(5.0f, 3.5f));

    // Multiple dispatch requests are accepted, but no more than one per five seconds.
    using policeai::IsBackupRequestOnCooldown;
    assert(!IsBackupRequestOnCooldown(10000, 0));
    assert(IsBackupRequestOnCooldown(10001, 10000));
    assert(IsBackupRequestOnCooldown(14999, 10000));
    assert(!IsBackupRequestOnCooldown(15000, 10000));
    assert(IsBackupRequestOnCooldown(9999, 10000));

    // Native wanted-level response starts at four stars and only once per wanted episode.
    using policeai::ShouldAutoDispatchSwat;
    assert(!ShouldAutoDispatchSwat(3, false));
    assert(ShouldAutoDispatchSwat(4, false));
    assert(ShouldAutoDispatchSwat(6, false));
    assert(!ShouldAutoDispatchSwat(4, true));

    // Response vehicles must spawn inside the nearby streamed area.
    using policeai::IsUsableBackupRoadNode;
    assert(!IsUsableBackupRoadNode(19.0f * 19.0f, 0.0f));
    assert(IsUsableBackupRoadNode(20.0f * 20.0f, 0.0f));
    assert(IsUsableBackupRoadNode(50.0f * 50.0f, 14.0f));
    assert(IsUsableBackupRoadNode(80.0f * 80.0f, 10.0f));
    assert(!IsUsableBackupRoadNode(81.0f * 81.0f, 0.0f));
    assert(!IsUsableBackupRoadNode(50.0f * 50.0f, 14.1f));

    // Teleport recovery is reserved for genuinely distant squads, and
    // landing positions must be well clear of the protected player and peers.
    using policeai::ShouldTeleportDistantOfficer;
    using policeai::IsSafeSquadTeleportLanding;
    using policeai::kFollowTeleportDistanceSquared;
    using policeai::kSafeTeleportMinPlayerDistanceSquared;
    using policeai::kSafeTeleportMaxPlayerDistanceSquared;
    using policeai::kSafeTeleportSquadSpacingSquared;
    using policeai::kDistantOfficerTeleportCooldownMs;
    assert(kFollowTeleportDistanceSquared == 250.0f * 250.0f);
    assert(!ShouldTeleportDistantOfficer(0.0f));
    assert(!ShouldTeleportDistantOfficer(200.0f * 200.0f));
    assert(!ShouldTeleportDistantOfficer(249.0f * 249.0f));
    assert(!ShouldTeleportDistantOfficer(250.0f * 250.0f));
    assert(ShouldTeleportDistantOfficer(251.0f * 251.0f));
    assert(IsSafeSquadTeleportLanding(14.0f * 14.0f, true));
    assert(IsSafeSquadTeleportLanding(28.0f * 28.0f, true));
    assert(!IsSafeSquadTeleportLanding(13.9f * 13.9f, true));
    assert(!IsSafeSquadTeleportLanding(28.1f * 28.1f, true));
    assert(!IsSafeSquadTeleportLanding(16.0f * 16.0f, false));
    assert(kSafeTeleportMinPlayerDistanceSquared == 196.0f);
    assert(kSafeTeleportMaxPlayerDistanceSquared == 784.0f);
    assert(kSafeTeleportSquadSpacingSquared == 100.0f);
    assert(kDistantOfficerTeleportCooldownMs == 30000);
    assert(policeai::IsSafeInteriorSquadTeleportLanding(5.0f * 5.0f, true));
    assert(policeai::IsSafeInteriorSquadTeleportLanding(12.0f * 12.0f, true));
    assert(!policeai::IsSafeInteriorSquadTeleportLanding(4.9f * 4.9f, true));
    assert(!policeai::IsSafeInteriorSquadTeleportLanding(12.1f * 12.1f, true));
    assert(!policeai::IsSafeInteriorSquadTeleportLanding(7.0f * 7.0f, false));
    assert(policeai::kSafeInteriorTeleportSquadSpacingSquared == 6.0f * 6.0f);

    // Follow footsteps is issued once, not replaced with repeated coordinate movement.
    using policeai::ShouldIssueFollowFootsteps;
    assert(ShouldIssueFollowFootsteps(false));
    assert(!ShouldIssueFollowFootsteps(true));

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
    using policeai::IsNearAirSupportLineOfFire;
    // Player 3 m beside the target is clear; player on the bullet path is not.
    assert(!IsNearAirSupportLineOfFire(0, 0, 20, 30, 0, 0, 30, 3, 0));
    assert(IsNearAirSupportLineOfFire(0, 0, 20, 30, 0, 0, 30, 1, 0));
    assert(IsNearAirSupportLineOfFire(0, 0, 20, 30, 0, 0, 28.5f, 0, 1));
    using policeai::ShouldDisembarkOnArrival;
    assert(ShouldDisembarkOnArrival(true, true, false));
    assert(ShouldDisembarkOnArrival(true, false, false));
    assert(!ShouldDisembarkOnArrival(true, false, true));
    assert(ShouldDisembarkOnArrival(true, true, true));
    assert(!ShouldDisembarkOnArrival(false, true, false));
    assert(!ShouldDisembarkOnArrival(false, false, false));

    // Combat tasks may only use the exact live ped handle selected by the scan.
    using policeai::IsCurrentPedHandle;
    assert(!IsCurrentPedHandle(-1, -1));
    assert(!IsCurrentPedHandle(12, -1));
    assert(!IsCurrentPedHandle(12, 13));
    assert(IsCurrentPedHandle(12, 12));

    assert(policeai::kBackupOfficerBlipColor == 2);
    assert(policeai::kBackupOfficerBlipScale == 2);
    assert(policeai::IsBackupOfficerBlipModel(280));
    assert(policeai::IsBackupOfficerBlipModel(281));
    assert(policeai::IsBackupOfficerBlipModel(282));
    assert(policeai::IsBackupOfficerBlipModel(283));
    assert(policeai::IsBackupOfficerBlipModel(284));
    assert(policeai::IsBackupOfficerBlipModel(285));
    assert(policeai::IsBackupOfficerBlipModel(286));
    assert(policeai::IsBackupOfficerBlipModel(287));
    assert(!policeai::IsBackupOfficerBlipModel(279));
    assert(!policeai::IsBackupOfficerBlipModel(288));

    // Maverick target acquisition preserves damage-attributed and occupied vehicle handles.
    assert(policeai::kAirSupportThreatScanRadius == 80.0f);
    assert(policeai::kAirSupportPlayerEngagementRadiusSquared == 10000.0f);
    assert(policeai::kAirSupportMinimumPlayerClearanceSquared == 36.0f);
    assert(policeai::kAirSupportOrderRefreshMs == 2500);
    assert(policeai::kAirSupportManualShotIntervalMs == 200);
    assert(policeai::ResolveAirSupportTargetVehicleHandle(-1, -1) == -1);
    assert(policeai::ResolveAirSupportTargetVehicleHandle(-1, 42) == 42);
    assert(policeai::ResolveAirSupportTargetVehicleHandle(51, 42) == 51);
    assert(policeai::ResolveAirSupportTargetVehicleHandle(51, -1) == 51);
    assert(policeai::SelectAirSupportFollowRadius(false) == 45.0f);
    assert(policeai::SelectAirSupportFollowRadius(true) == 65.0f);
    using policeai::ShouldRecoverAirSupportFollow;
    assert(!ShouldRecoverAirSupportFollow(false, 20000, 1000, 20000.0f, 20000.0f));
    assert(!ShouldRecoverAirSupportFollow(true, 8000, 1000, 20000.0f, 0.0f));
    assert(!ShouldRecoverAirSupportFollow(true, 8999, 1000, 20000.0f, 0.0f));
    assert(ShouldRecoverAirSupportFollow(true, 9000, 1000, 20000.0f, 0.0f));
    assert(ShouldRecoverAirSupportFollow(true, 9000, 1000, 100.0f, 11000.0f));
    assert(!ShouldRecoverAirSupportFollow(true, 9000, 1000, 100.0f, 100.0f));
    assert(policeai::kAirSupportFollowRecoveryIntervalMs == 8000);
    using policeai::ShouldFinishMaverickDeparture;
    assert(!ShouldFinishMaverickDeparture(300000.0f, 100000.0f, true));
    assert(ShouldFinishMaverickDeparture(300000.0f, 100000.0f, false));
    assert(!ShouldFinishMaverickDeparture(200000.0f, 100000.0f, false));
    assert(!ShouldFinishMaverickDeparture(300000.0f, 80000.0f, false));
    assert(ShouldFinishMaverickDeparture(300000.0f, 100000.0f, false));
    assert(policeai::kAirSupportDepartureWaypointDistance == 1200.0f);
    assert(policeai::kAirSupportDepartureAltitudeGain == 180.0f);

    // Managed backup peds are individually assigned LIKE relationships
    // with both local PLAYER1 and remote SA:COOP PLAYER2.
    using policeai::kBackupOfficerPlayerAcquaintanceLike;
    using policeai::kLocalPlayerPedType;
    using policeai::kRemotePlayerPedType;
    assert(kBackupOfficerPlayerAcquaintanceLike == 2);
    assert(kLocalPlayerPedType == 0);
    assert(kRemotePlayerPedType == 1);
    assert(policeai::IsProtectedPlayerPedType(kLocalPlayerPedType));
    assert(policeai::IsProtectedPlayerPedType(kRemotePlayerPedType));

    // Collision attribution stays active, but queued task cleanup is edge-triggered.
    using policeai::ShouldClearCollisionRetaliationTasks;
    assert(!ShouldClearCollisionRetaliationTasks(false, false));
    assert(ShouldClearCollisionRetaliationTasks(true, false));
    assert(!ShouldClearCollisionRetaliationTasks(true, true));
    assert(!ShouldClearCollisionRetaliationTasks(false, true));

    // Null native RenderWare objects must not enter engine render/upgrade code.
    using policeai::ShouldRenderObjectWithRwInstance;
    assert(!ShouldRenderObjectWithRwInstance(false, true));
    assert(!ShouldRenderObjectWithRwInstance(true, false));
    assert(ShouldRenderObjectWithRwInstance(true, true));
    using policeai::ShouldCreateVehicleUpgradeAtomic;
    assert(!ShouldCreateVehicleUpgradeAtomic(false, true, true));
    assert(!ShouldCreateVehicleUpgradeAtomic(true, false, true));
    assert(!ShouldCreateVehicleUpgradeAtomic(true, true, false));
    assert(ShouldCreateVehicleUpgradeAtomic(true, true, true));

    // Nearby gunfire, nearby criminals, and unrelated damage do not justify retaliation.
    using policeai::ShouldRetaliateToPed;
    assert(!ShouldRetaliateToPed(false, false, false, false, false));
    assert(!ShouldRetaliateToPed(true, true, false, false, false));
    assert(!ShouldRetaliateToPed(true, false, true, false, false));
    assert(!ShouldRetaliateToPed(true, false, false, true, false));
    assert(ShouldRetaliateToPed(true, false, false, true, true));
    assert(ShouldRetaliateToPed(true, false, false, false, false));
    using policeai::IsMissionPedType;
    using policeai::IsHostileMissionRelationship;
    assert(!IsMissionPedType(23));
    assert(IsMissionPedType(24));
    assert(IsMissionPedType(25));
    assert(IsMissionPedType(26));
    assert(IsMissionPedType(27));
    assert(IsMissionPedType(28));
    assert(IsMissionPedType(29));
    assert(IsMissionPedType(30));
    assert(IsMissionPedType(31));
    assert(!IsMissionPedType(32));
    assert(!IsHostileMissionRelationship(0));
    assert(!IsHostileMissionRelationship(1));
    assert(!IsHostileMissionRelationship(2));
    assert(!IsHostileMissionRelationship(3));
    assert(policeai::IsProtectedMissionFriendlyModel(105)); // Grove Street
    assert(policeai::IsProtectedMissionFriendlyModel(106)); // Grove Street
    assert(policeai::IsProtectedMissionFriendlyModel(107)); // Grove Street
    assert(policeai::IsProtectedMissionFriendlyModel(269)); // Big Smoke
    assert(policeai::IsProtectedMissionFriendlyModel(270)); // Sweet
    assert(policeai::IsProtectedMissionFriendlyModel(271)); // Ryder
    assert(policeai::IsProtectedMissionFriendlyModel(300)); // Ryder alternate
    assert(policeai::IsProtectedMissionFriendlyModel(301)); // Ryder masked
    assert(policeai::IsProtectedMissionFriendlyModel(311)); // Big Smoke armored
    assert(!policeai::IsProtectedMissionFriendlyModel(102));
    assert(policeai::IsRivalGangModel(102));
    assert(policeai::IsRivalGangModel(103));
    assert(policeai::IsRivalGangModel(104));
    assert(policeai::IsRivalGangModel(108));
    assert(policeai::IsRivalGangModel(109));
    assert(policeai::IsRivalGangModel(110));
    assert(!policeai::IsRivalGangModel(105)); // Grove Street
    assert(!policeai::IsRivalGangModel(106)); // Grove Street
    assert(!policeai::IsRivalGangModel(107)); // Grove Street
    assert(policeai::ShouldEngageRivalGangModel(102, false, false, false));
    assert(!policeai::ShouldEngageRivalGangModel(102, true, false, false));
    assert(!policeai::ShouldEngageRivalGangModel(102, false, true, false));
    assert(!policeai::ShouldEngageRivalGangModel(102, false, false, true));
    assert(!policeai::ShouldEngageRivalGangModel(105, false, false, false));
    assert(IsHostileMissionRelationship(4));
    assert(IsHostileMissionRelationship(5));

    // Preemptive response covers mission and ambient non-mission hostile
    // NPCs while excluding neutral pedestrians, players, cops, and officers.
    using policeai::ShouldEngagePreemptiveThreat;
    assert(ShouldEngagePreemptiveThreat(true, false, false, false));
    assert(!ShouldEngagePreemptiveThreat(false, false, false, false));
    assert(!ShouldEngagePreemptiveThreat(true, true, false, false));
    assert(!ShouldEngagePreemptiveThreat(true, false, true, false));
    assert(!ShouldEngagePreemptiveThreat(true, false, false, true));

    // Passenger drive-by activates for officers seated beside a protected
    // player when a confirmed attacker or verified preemptive threat is found.
    using policeai::ShouldStartPassengerDriveBy;
    assert(ShouldStartPassengerDriveBy(true, true, true, true));
    assert(!ShouldStartPassengerDriveBy(false, true, true, true));
    assert(!ShouldStartPassengerDriveBy(true, false, true, true));
    assert(!ShouldStartPassengerDriveBy(true, true, false, true));
    assert(!ShouldStartPassengerDriveBy(true, true, true, false));

    // Every Police AI attack target path rejects both local and remote players.
    // SA:COOP skins change the model, not the remote copy's PLAYER2 ped type.
    // Therefore every skin uses the same player-identity protection check.
    using policeai::IsProtectedPlayerPedType;
    assert(IsProtectedPlayerPedType(0));
    assert(IsProtectedPlayerPedType(1));
    assert(!IsProtectedPlayerPedType(2));
    assert(!IsProtectedPlayerPedType(7));
    assert(!IsProtectedPlayerPedType(27));

    // Squads have no fixed three-officer cap. Assignment is bounded by
    // available live officers and fairly fills the least-populated squad.
    using policeai::kMaxSharedSquadOfficers;
    using policeai::CanAssignSharedSquadOfficer;
    using policeai::FindLeastPopulatedSharedSquad;
    assert(kMaxSharedSquadOfficers > 4);
    assert(CanAssignSharedSquadOfficer(0));
    assert(CanAssignSharedSquadOfficer(3));
    assert(CanAssignSharedSquadOfficer(4));
    assert(CanAssignSharedSquadOfficer(15));
    assert(!CanAssignSharedSquadOfficer(kMaxSharedSquadOfficers));

    const std::size_t unevenSquads[] = {4, 2, 5, 3};
    assert(FindLeastPopulatedSharedSquad(unevenSquads, 4, 0) == 1);
    const std::size_t tiedSquads[] = {4, 4, 4, 4};
    assert(FindLeastPopulatedSharedSquad(tiedSquads, 4, 0) == 0);
    assert(FindLeastPopulatedSharedSquad(tiedSquads, 4, 2) == 2);
    const std::size_t balancedAfterAssignment[] = {5, 4, 4, 4};
    assert(FindLeastPopulatedSharedSquad(balancedAfterAssignment, 4, 0) == 1);
    assert(FindLeastPopulatedSharedSquad(nullptr, 4, 0) == kMaxSharedSquadOfficers);
    assert(FindLeastPopulatedSharedSquad(tiedSquads, 0, 0) == kMaxSharedSquadOfficers);

    // Legacy index helper remains tested but no longer controls live ownership.
    using policeai::SharedProtectionPlayerIndex;
    assert(SharedProtectionPlayerIndex(0, 0) == 0);
    assert(SharedProtectionPlayerIndex(0, 1) == 0);
    assert(SharedProtectionPlayerIndex(1, 2) == 1);
    assert(SharedProtectionPlayerIndex(2, 2) == 0);
    assert(SharedProtectionPlayerIndex(7, 3) == 1);
    using policeai::IsUnclaimedSharedThreatTarget;
    const int claimedThreats[] = {41, 52};
    assert(IsUnclaimedSharedThreatTarget(63, claimedThreats, 2));
    assert(!IsUnclaimedSharedThreatTarget(41, claimedThreats, 2));
    assert(!IsUnclaimedSharedThreatTarget(52, claimedThreats, 2));
    assert(!IsUnclaimedSharedThreatTarget(-1, claimedThreats, 2));

    // Shared remote-player ride-along requires a valid driver and passenger seats.
    using policeai::ShouldBoardSharedPlayerVehicle;
    assert(ShouldBoardSharedPlayerVehicle(true, true, true));
    assert(!ShouldBoardSharedPlayerVehicle(false, true, true));
    assert(!ShouldBoardSharedPlayerVehicle(true, false, true));
    assert(!ShouldBoardSharedPlayerVehicle(true, true, false));
    assert(!ShouldBoardSharedPlayerVehicle(false, false, false));

    // Collision immunity covers local/remote player vehicles and ejection grace.
    const int protectedVehicles[] = {1201, 2202, 3303};
    assert(policeai::IsProtectedPlayerVehicleHandle(1201, protectedVehicles, 3));
    assert(policeai::IsProtectedPlayerVehicleHandle(2202, protectedVehicles, 3));
    assert(!policeai::IsProtectedPlayerVehicleHandle(4404, protectedVehicles, 3));
    assert(!policeai::IsProtectedPlayerVehicleHandle(-1, protectedVehicles, 3));
    assert(!policeai::IsProtectedPlayerVehicleHandle(1201, nullptr, 3));
    assert(policeai::ShouldRetainProtectedVehicle(15000, 10000, 10000));
    assert(!policeai::ShouldRetainProtectedVehicle(20001, 10000, 10000));
    assert(policeai::ShouldRetainProtectedVehicle(9000, 10000, 10000));
    assert(policeai::ShouldSuppressPlayerDamageResponse(true, false));
    assert(policeai::ShouldSuppressPlayerDamageResponse(false, true));
    assert(!policeai::ShouldSuppressPlayerDamageResponse(false, false));

    // Defensive shooting uses a ten-second native task and refreshes before
    // expiry without spamming task creation on every controller update.
    using policeai::kDefensiveShootTaskDurationMs;
    using policeai::kDefensiveShootTaskRefreshMs;
    using policeai::ShouldIssueDefensiveShootTask;
    assert(kDefensiveShootTaskDurationMs == 10000);
    assert(kDefensiveShootTaskRefreshMs == 8000);
    assert(ShouldIssueDefensiveShootTask(false, 1000, 0, kDefensiveShootTaskRefreshMs));
    assert(!ShouldIssueDefensiveShootTask(true, 8999, 1000, kDefensiveShootTaskRefreshMs));
    assert(ShouldIssueDefensiveShootTask(true, 9000, 1000, kDefensiveShootTaskRefreshMs));
    assert(ShouldIssueDefensiveShootTask(true, 999, 1000, kDefensiveShootTaskRefreshMs));

    using policeai::kConfirmedThreatRetentionMs;
    using policeai::ShouldRetainConfirmedThreat;
    using policeai::ShouldEngagePreemptiveThreat;
    using policeai::ShouldClearWantedLevel;
    assert(ShouldEngagePreemptiveThreat(true, false));
    assert(ShouldEngagePreemptiveThreat(false, true));
    assert(!ShouldEngagePreemptiveThreat(false, false));
    assert(ShouldClearWantedLevel(1));
    assert(ShouldClearWantedLevel(6));
    assert(!ShouldClearWantedLevel(0));
    assert(kConfirmedThreatRetentionMs == 15000);
    assert(ShouldRetainConfirmedThreat(10000, 5000, kConfirmedThreatRetentionMs));
    assert(ShouldRetainConfirmedThreat(20000, 5000, kConfirmedThreatRetentionMs));
    assert(!ShouldRetainConfirmedThreat(20001, 5000, kConfirmedThreatRetentionMs));
    assert(!ShouldRetainConfirmedThreat(4000, 5000, kConfirmedThreatRetentionMs));
    assert(!ShouldRetainConfirmedThreat(10000, 0, kConfirmedThreatRetentionMs));

    // Adaptive follow mirrors the target player's walking, running, and sprinting.
    // It also uses temporary run/sprint catch-up only when an officer falls behind.
    using policeai::SelectFollowMoveMode;
    using policeai::kFollowSprintMovementSpeed;
    using policeai::kFollowRunMovementSpeed;
    using policeai::kFollowRunCatchUpDistance;
    using policeai::kFollowSprintCatchUpDistance;
    using policeai::kFollowCloseWalkDistance;
    using policeai::kFollowBurstTaskDurationMs;
    using policeai::kFollowTaskRefreshMs;
    using policeai::kFollowTargetRefreshDistance;
    assert(SelectFollowMoveMode(0.0f, 2.0f) == 4);
    assert(SelectFollowMoveMode(0.0f, 8.0f) == 4);
    assert(SelectFollowMoveMode(0.0f, 10.0f) == 6);
    assert(SelectFollowMoveMode(0.0f, 19.0f) == 7);
    assert(SelectFollowMoveMode(kFollowRunMovementSpeed, 6.0f) == 6);
    assert(SelectFollowMoveMode(kFollowSprintMovementSpeed, 6.0f) == 7);
    assert(SelectFollowMoveMode(kFollowSprintMovementSpeed, kFollowCloseWalkDistance) == 4);
    assert(kFollowRunCatchUpDistance == 9.0f);
    assert(kFollowSprintCatchUpDistance == 18.0f);
    assert(kFollowBurstTaskDurationMs == 2500);
    assert(kFollowTaskRefreshMs == 2200);
    assert(kFollowTargetRefreshDistance == 4.0f);

    // Running and sprinting use GTA's native pedestrian path network.
    // Retry a blocked path only after sustained lack of progress while distant.
    using policeai::IsFollowPathStalled;
    using policeai::kFollowPathStallMinDistance;
    using policeai::kFollowPathProgressThreshold;
    using policeai::kFollowPathProgressSampleMs;
    using policeai::kFollowPathStallRecoveryMs;
    assert(kFollowPathStallMinDistance == 8.0f);
    assert(kFollowPathProgressThreshold == 1.25f);
    assert(kFollowPathProgressSampleMs == 1500);
    assert(kFollowPathStallRecoveryMs == 4500);
    assert(!IsFollowPathStalled(7.9f, 0.0f, 9000));
    assert(!IsFollowPathStalled(12.0f, 1.25f, 9000));
    assert(!IsFollowPathStalled(12.0f, 0.5f, 4499));
    assert(IsFollowPathStalled(12.0f, 0.5f, 4500));
    assert(!IsFollowPathStalled(30.0f, 2.0f, 9000));

    // Automatic defense only interrupts idle team modes.
    using policeai::ShouldAutoDefend;
    assert(ShouldAutoDefend(true, false, false));
    assert(ShouldAutoDefend(false, true, false));
    assert(ShouldAutoDefend(false, false, true));
    assert(!ShouldAutoDefend(false, false, false));


    // Story-friendly mission actors remain protected, while explicitly
    // identified Ballas and Vagos can be selected as nearby rival threats.
    assert(policeai::IsProtectedMissionFriendlyModel(269));
    assert(policeai::IsProtectedMissionFriendlyModel(270));
    assert(policeai::IsProtectedMissionFriendlyModel(271));
    assert(!policeai::ShouldEngageRivalGangModel(269, false, false, false));
    assert(!policeai::ShouldEngageRivalGangModel(270, false, false, false));
    assert(!policeai::ShouldEngageRivalGangModel(271, false, false, false));

    // Backup agency weapon policy: SWAT has one Micro SMG at Gangster
    // skill, while military soldiers retain an M4-only kit.
    assert(policeai::kSwatSingleMicroSmgSkill == 1);
    assert(policeai::kBackupWeaponAccuracyPercent == 100);
    assert(policeai::ShouldIssuePassengerDriveByWithAssignedWeapon());

    // Combat target selection favours active shooters and armed threats over
    // closer unarmed attackers, while distance remains a tie-breaker.
    using policeai::IsRangedCombatWeapon;
    using policeai::CombatThreatPriorityScore;
    assert(!IsRangedCombatWeapon(0));
    assert(!IsRangedCombatWeapon(21));
    assert(IsRangedCombatWeapon(22));
    assert(IsRangedCombatWeapon(31));
    assert(IsRangedCombatWeapon(38));
    assert(!IsRangedCombatWeapon(39));
    const float nearbyUnarmed = CombatThreatPriorityScore(true, false, false, false, false, 25.0f);
    const float distantActiveGunner = CombatThreatPriorityScore(false, true, true, false, false, 900.0f);
    const float activeVehicleGunner = CombatThreatPriorityScore(false, true, true, true, false, 1600.0f);
    const float nearbyActiveMelee = CombatThreatPriorityScore(false, true, false, false, false, 4.0f);
    assert(distantActiveGunner > nearbyUnarmed);
    assert(activeVehicleGunner > distantActiveGunner);
    assert(nearbyActiveMelee > nearbyUnarmed);
    assert(CombatThreatPriorityScore(true, true, true, false, false, 100.0f) >
        CombatThreatPriorityScore(true, false, false, false, false, 1.0f));
    // Coordinated combat distributes officers across distinct active threats.
    assert(policeai::kMaxCoordinatedCombatTargets == 4);
    assert(policeai::SelectCoordinatedCombatTargetIndex(0, 3) == 0);
    assert(policeai::SelectCoordinatedCombatTargetIndex(1, 3) == 1);
    assert(policeai::SelectCoordinatedCombatTargetIndex(2, 3) == 2);
    assert(policeai::SelectCoordinatedCombatTargetIndex(3, 3) == 0);
    assert(policeai::SelectCoordinatedCombatTargetIndex(4, 2) == 0);
    assert(policeai::SelectCoordinatedCombatTargetIndex(5, 2) == 1);
    assert(policeai::SelectCoordinatedCombatTargetIndex(0, 0) == 0);

    return 0;
}
