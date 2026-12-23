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

    // Player ped types are always protected. They must never become a
    // Police AI suspect, regardless of damage attribution or mission state.
    inline bool IsProtectedPlayerPedType(int pedType) noexcept
    {
        return pedType == 0 || pedType == 1;
    }

    // SA:COOP remote player copies use GTA player ped types 0 and 1.
    // Only live copies in the same area and within range are protection targets.
    inline bool ShouldScanCoopPlayerForDefense(
        int pedType, bool alive, bool sameArea, bool nearby) noexcept
    {
        return (pedType == 0 || pedType == 1) && alive && sameArea && nearby;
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
