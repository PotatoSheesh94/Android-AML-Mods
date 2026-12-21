#pragma once

namespace policeai
{
    // A nearby criminal, gang member, or shooter is not automatically an
    // attacker. Only native damage attribution against the actual victim qualifies.
    inline bool ShouldRetaliateToPed(
        bool damagedVictim,
        bool isPlayer,
        bool isManagedOfficer) noexcept
    {
        return damagedVictim && !isPlayer && !isManagedOfficer;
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
