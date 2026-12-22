#pragma once

namespace policeai
{
    // A nearby criminal, gang member, or shooter is not automatically an
    // attacker. Only native damage attribution against the actual victim qualifies.
    inline bool ShouldRetaliateToPed(
        bool damagedVictim,
        bool isPlayer,
        bool isManagedOfficer,
        bool playerVsPlayerEnabled) noexcept
    {
        return damagedVictim && (!isPlayer || playerVsPlayerEnabled) && !isManagedOfficer;
    }

}
