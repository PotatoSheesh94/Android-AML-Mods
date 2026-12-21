#pragma once

namespace policeai
{
    // A nearby criminal, gang member, or shooter is not automatically an
    // attacker. Only native damage attribution against the player qualifies.
    inline bool ShouldRetaliateToPed(
        bool damagedPlayer,
        bool isPlayer,
        bool isManagedOfficer) noexcept
    {
        return damagedPlayer && !isPlayer && !isManagedOfficer;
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
