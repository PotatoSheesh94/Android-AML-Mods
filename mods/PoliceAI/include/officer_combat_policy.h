#pragma once

#include <cstddef>
#include <cstdint>

namespace policeai
{
    // TASK_SHOOT_AT_CHAR is the bounded native shooting response. Refresh it
    // before its duration expires so officers keep defending without issuing
    // a new task every game tick.
    constexpr uint64_t kDefensiveShootTaskDurationMs = 10000;
    constexpr uint64_t kDefensiveShootTaskRefreshMs = 8000;
    constexpr uint64_t kConfirmedThreatRetentionMs = 15000;
    // Per-ped SET_CHAR_ACQUAINTANCE (077A): 2 means LIKE. Backup officers
    // must treat both local PLAYER1 (0) and SA:COOP PLAYER2 (1) as allies.
    constexpr int kBackupOfficerPlayerAcquaintanceLike = 2;
    constexpr int kLocalPlayerPedType = 0;
    constexpr int kRemotePlayerPedType = 1;
    constexpr int kSwatSingleMicroSmgSkill = 1;
    constexpr int kBackupWeaponAccuracyPercent = 100;

    // Bounded air-support acquisition and firing parameters.
    constexpr float kAirSupportThreatScanRadius = 80.0f;
    constexpr float kAirSupportPlayerEngagementRadiusSquared = 10000.0f;
    constexpr float kAirSupportMinimumPlayerClearanceSquared = 36.0f;
    constexpr uint64_t kAirSupportOrderRefreshMs = 2500;
    constexpr uint64_t kAirSupportManualShotIntervalMs = 200;
    constexpr float kAirSupportFootFollowRadius = 45.0f;
    constexpr float kAirSupportVehicleFollowRadius = 65.0f;
    constexpr float kAirSupportFollowRecoveryDistanceSquared = 14400.0f;
    constexpr float kAirSupportFollowTargetTravelSquared = 10000.0f;
    constexpr uint64_t kAirSupportFollowRecoveryIntervalMs = 8000;
    constexpr float kAirSupportDepartureWaypointDistance = 1200.0f;
    constexpr float kAirSupportDepartureAltitudeGain = 180.0f;
    constexpr float kAirSupportDepartureMinimumDistanceSquared = 250000.0f;
    constexpr float kAirSupportDepartureOriginClearDistanceSquared = 90000.0f;
    // True when a protected ped is within 1.5 m of the bullet path, including a
    // short overshoot past the target.
    inline bool IsNearAirSupportLineOfFire(float fromX, float fromY, float fromZ,
        float aimX, float aimY, float aimZ, float atX, float atY, float atZ) noexcept
    {
        const float dx = aimX - fromX, dy = aimY - fromY, dz = aimZ - fromZ;
        const float lengthSquared = dx * dx + dy * dy + dz * dz;
        if (lengthSquared <= 0.01f)
            return true;
        float t = ((atX - fromX) * dx + (atY - fromY) * dy + (atZ - fromZ) * dz) / lengthSquared;
        t = t < 0.0f ? 0.0f : (t > 1.15f ? 1.15f : t);
        const float ox = atX - (fromX + dx * t);
        const float oy = atY - (fromY + dy * t);
        const float oz = atZ - (fromZ + dz * t);
        return ox * ox + oy * oy + oz * oz < 2.25f;
    }
    inline bool ShouldFinishMaverickDeparture(float playerDistanceSquared,
        float originDistanceSquared, bool helicopterOnScreen) noexcept
    {
        return !helicopterOnScreen &&
            playerDistanceSquared >= kAirSupportDepartureMinimumDistanceSquared &&
            originDistanceSquared >= kAirSupportDepartureOriginClearDistanceSquared;
    }
    inline float SelectAirSupportFollowRadius(bool playerInVehicle) noexcept
    {
        return playerInVehicle ? kAirSupportVehicleFollowRadius : kAirSupportFootFollowRadius;
    }
    inline bool ShouldRecoverAirSupportFollow(bool followingPlayer, uint64_t now,
        uint64_t lastOrderAt, float helicopterDistanceSquared, float playerTravelSquared) noexcept
    {
        if (!followingPlayer || lastOrderAt == 0 || now < lastOrderAt ||
            now - lastOrderAt < kAirSupportFollowRecoveryIntervalMs)
            return false;
        return helicopterDistanceSquared >= kAirSupportFollowRecoveryDistanceSquared ||
            playerTravelSquared >= kAirSupportFollowTargetTravelSquared;
    }
    inline int ResolveAirSupportTargetVehicleHandle(int damageAttributedVehicleHandle,
        int pedCurrentVehicleHandle) noexcept
    {
        return damageAttributedVehicleHandle >= 0
            ? damageAttributedVehicleHandle : pedCurrentVehicleHandle;
    }

    // GTA SA weapon types 22 through 38 cover firearm classes, including
    // pistols, shotguns, SMGs, rifles, snipers, launchers, and heavy guns.
    inline bool IsRangedCombatWeapon(int weaponType) noexcept
    {
        return weaponType >= 22 && weaponType <= 38;
    }

    // Prefer an NPC who is actively targeting the protected person, then
    // confirmed damage, firearms, and vehicle occupants. Distance breaks ties
    // without allowing a nearby unarmed attacker to outrank a live gun threat.
    inline float CombatThreatPriorityScore(
        bool damageConfirmed,
        bool activelyTargeting,
        bool rangedWeapon,
        bool inVehicle,
        bool rivalGang,
        float distanceSquared) noexcept
    {
        float score = 0.0f;
        if (activelyTargeting) score += 500.0f;
        if (damageConfirmed) score += 300.0f;
        if (rangedWeapon) score += 160.0f;
        if (inVehicle) score += 80.0f;
        if (rivalGang) score += 40.0f;
        return score - (distanceSquared * 0.02f);
    }

    constexpr int kMaxCoordinatedCombatTargets = 4;

    // Stable squad order distributes officers across distinct hostile targets.
    // When there are fewer targets than officers, multiple officers reinforce
    // each target evenly instead of leaving a threat unattended.
    inline std::size_t SelectCoordinatedCombatTargetIndex(
        std::size_t officerIndex,
        std::size_t threatCount) noexcept
    {
        return threatCount == 0 ? 0 : officerIndex % threatCount;
    }

    // Passenger drive-by must never alter an officer's agency loadout.
    // LAPD, SWAT, FBI, and military retain their currently selected weapon.
    inline bool ShouldIssuePassengerDriveByWithAssignedWeapon() noexcept
    {
        return true;
    }

    // Follow gait uses the target ped's GTA movement_speed value. Native
    // TASK_GO_STRAIGHT_TO_COORD modes are 4=walk, 6=run, and 7=sprint.
    constexpr float kFollowSprintMovementSpeed = 5.0f;
    constexpr float kFollowRunMovementSpeed = 2.5f;
    constexpr float kFollowRunCatchUpDistance = 9.0f;
    constexpr float kFollowSprintCatchUpDistance = 18.0f;
    constexpr float kFollowCloseWalkDistance = 4.5f;
    constexpr uint64_t kFollowBurstTaskDurationMs = 2500;
    constexpr uint64_t kFollowTaskRefreshMs = 2200;
    constexpr float kFollowTargetRefreshDistance = 4.0f;

    inline int SelectFollowMoveMode(float targetMovementSpeed, float distanceToTarget) noexcept
    {
        if (distanceToTarget <= kFollowCloseWalkDistance)
            return 4;
        if (targetMovementSpeed >= kFollowSprintMovementSpeed ||
            distanceToTarget >= kFollowSprintCatchUpDistance)
            return 7;
        if (targetMovementSpeed >= kFollowRunMovementSpeed ||
            distanceToTarget >= kFollowRunCatchUpDistance)
            return 6;
        return 4;
    }
    inline bool ShouldEngagePreemptiveThreat(bool damageConfirmed, bool activelyTargetingProtectedPlayer) noexcept
    {
        return damageConfirmed || activelyTargetingProtectedPlayer;
    }

    inline bool ShouldStartPassengerDriveBy(
        bool playerInVehicle,
        bool officerInSameVehicle,
        bool officerIsPassenger,
        bool hasConfirmedOrPreemptiveThreat) noexcept
    {
        return playerInVehicle && officerInSameVehicle && officerIsPassenger &&
            hasConfirmedOrPreemptiveThreat;
    }

    inline bool ShouldClearWantedLevel(int wantedLevel) noexcept
    {
        return wantedLevel > 0;
    }

    inline bool ShouldRetainConfirmedThreat(
        uint64_t now,
        uint64_t lastConfirmedAt,
        uint64_t retentionMs) noexcept
    {
        return lastConfirmedAt != 0 && now >= lastConfirmedAt &&
            now - lastConfirmedAt <= retentionMs;
    }
    inline bool ShouldIssueDefensiveShootTask(
        bool alreadyIssued,
        uint64_t now,
        uint64_t lastIssuedAt,
        uint64_t refreshMs) noexcept
    {
        return !alreadyIssued || lastIssuedAt == 0 || now < lastIssuedAt ||
            now - lastIssuedAt >= refreshMs;
    }

    // Story-character models that must never be selected as defensive targets.
    // Includes the alternate mission models used for Ryder and Big Smoke.
    inline bool IsProtectedMissionFriendlyModel(int modelId) noexcept
    {
        return (modelId >= 105 && modelId <= 107) ||
            modelId == 269 || modelId == 270 || modelId == 271 ||
            modelId == 300 || modelId == 301 || modelId == 311;
    }

    // Grove Street's nearby rival factions in Los Santos. Keep this explicit
    // instead of treating every gang ped type as hostile.
    inline bool IsRivalGangModel(int modelId) noexcept
    {
        return (modelId >= 102 && modelId <= 104) ||
            (modelId >= 108 && modelId <= 110);
    }

    inline bool ShouldEngageRivalGangModel(
        int modelId,
        bool isProtectedPlayer,
        bool isCop,
        bool isManagedOfficer) noexcept
    {
        return IsRivalGangModel(modelId) && !isProtectedPlayer &&
            !isCop && !isManagedOfficer;
    }

    // GTA reserves ped types 24 through 31 for mission actors.
    inline bool IsMissionPedType(int pedType) noexcept
    {
        return pedType >= 24 && pedType <= 31;
    }

    // A combat handle is usable only when the pool resolves it back to the
    // same handle. This rejects stale handles recycled for another ped.
    inline bool IsCurrentPedHandle(int expectedHandle, int resolvedHandle) noexcept
    {
        return expectedHandle >= 0 && resolvedHandle == expectedHandle;
    }

    // Only mission actors that GTA's own acquaintance table marks as wanted
    // or hated by the player or backup officers may be retaliation targets.
    inline bool IsHostileMissionRelationship(int relationship) noexcept
    {
        return relationship == 4 || relationship == 5;
    }

    // A nearby criminal, gang member, or shooter is not automatically an
    // attacker. Only native damage attribution against the actual victim qualifies.
    // Friendly mission actors remain protected, while hostile mission actors qualify.
    inline bool ShouldRetaliateToPed(
        bool damagedVictim,
        bool isPlayer,
        bool isManagedOfficer,
        bool isMissionActor,
        bool isHostileMissionActor) noexcept
    {
        return damagedVictim && !isPlayer && !isManagedOfficer &&
            (!isMissionActor || isHostileMissionActor);
    }

    // Any NPC that GTA's live relationship table marks hostile can be
    // engaged before damage. Player peds, cops, and managed officers stay safe.
    inline bool ShouldEngagePreemptiveThreat(
        bool isHostileActor,
        bool isProtectedPlayer,
        bool isCop,
        bool isManagedOfficer) noexcept
    {
        return isHostileActor && !isProtectedPlayer && !isCop && !isManagedOfficer;
    }

    // SA:COOP remote copies are PLAYER2 CPlayerPeds (ped type 1). Their
    // selected pedestrian skin changes the model, not their player identity
    // or ped type. Keep this check model-independent so custom and ordinary
    // pedestrian skins receive exactly the same protection.
    // Player ped types are never valid Police AI suspects, regardless of
    // damage attribution, mission state, or the selected skin.
    inline bool IsProtectedPlayerPedType(int pedType) noexcept
    {
        return pedType == 0 || pedType == 1;
    }

    // Protected local and remote SA:COOP player vehicles are never hostile.
    inline bool IsProtectedPlayerVehicleHandle(int candidateHandle, const int* protectedHandles, int count) noexcept
    {
        if (candidateHandle < 0 || !protectedHandles || count <= 0) return false;
        for (int i = 0; i < count; ++i) if (protectedHandles[i] == candidateHandle) return true;
        return false;
    }
    inline bool ShouldRetainProtectedVehicle(uint64_t now, uint64_t lastSeen, uint64_t graceMs) noexcept
    {
        return lastSeen != 0 && (now < lastSeen || now - lastSeen <= graceMs);
    }
    inline bool ShouldSuppressPlayerDamageResponse(bool damagedByProtectedPlayer, bool damagedByProtectedVehicle) noexcept
    {
        return damagedByProtectedPlayer || damagedByProtectedVehicle;
    }

    // Automatic defense may interrupt only idle team behavior, never a
    // player-issued Patrol, Investigate, Pursuit, or Arrest order.
    inline bool ShouldAutoDefend(
        bool followMode,
        bool guardMode,
        bool holdMode) noexcept
    {
        return followMode || guardMode || holdMode;
    }
}
