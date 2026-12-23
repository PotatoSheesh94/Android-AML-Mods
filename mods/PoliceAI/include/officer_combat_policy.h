#pragma once

namespace policeai
{
    // GTA reserves ped types 24 through 31 for mission actors.
    inline bool IsMissionPedType(int pedType) noexcept
    {
        return pedType >= 24 && pedType <= 31;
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

    // A mission enemy can be engaged before damage when GTA's relationship
    // table marks it hostile. Other NPCs must be actively aiming at a protected
    // player or backup officer. Player peds, cops, and managed officers are
    // never valid suspects.
    inline bool ShouldEngagePreemptiveThreat(
        bool isMissionActor,
        bool isHostileMissionActor,
        bool isAimingAtProtectedTarget,
        bool isProtectedPlayer,
        bool isCop,
        bool isManagedOfficer) noexcept
    {
        return !isProtectedPlayer && !isCop && !isManagedOfficer &&
            ((isMissionActor && isHostileMissionActor) || isAimingAtProtectedTarget);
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
