#pragma once

namespace policeai
{
    // GTA mission actors must never become backup-officer retaliation targets.
    // PEDTYPE_MISSION1 through PEDTYPE_MISSION4 are reserved for mission actors.
    inline bool IsMissionPedType(int pedType) noexcept
    {
        return pedType >= 25 && pedType <= 28;
    }

    // A nearby criminal, gang member, or shooter is not automatically an
    // attacker. Only native damage attribution against the actual victim qualifies.
    // Mission actors are excluded even when a mission script or cutscene causes damage.
    inline bool ShouldRetaliateToPed(
        bool damagedVictim,
        bool isPlayer,
        bool isManagedOfficer,
        bool isMissionActor) noexcept
    {
        return damagedVictim && !isPlayer && !isManagedOfficer && !isMissionActor;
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
