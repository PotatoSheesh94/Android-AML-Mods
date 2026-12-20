#include "gang_interaction_policy.h"

#include <cmath>

namespace cjai
{
    int FindClosestGangInteractionCandidate(
        const GangInteractionCandidate* candidates,
        std::size_t count,
        uintptr_t playerPed,
        int groveStreetPedType,
        int randomPedCreationType,
        float minimumDistanceSquared,
        float maximumDistanceSquared)
    {
        if (!candidates || count == 0 || playerPed == 0 ||
            !std::isfinite(minimumDistanceSquared) ||
            !std::isfinite(maximumDistanceSquared) ||
            minimumDistanceSquared < 0.0f ||
            maximumDistanceSquared < minimumDistanceSquared)
        {
            return -1;
        }

        int closestIndex = -1;
        float closestDistanceSquared = maximumDistanceSquared;

        for (std::size_t i = 0; i < count; ++i)
        {
            const GangInteractionCandidate& candidate = candidates[i];
            if (candidate.ped == 0 || candidate.ped == playerPed ||
                candidate.pedType != groveStreetPedType ||
                candidate.createdBy != randomPedCreationType ||
                !std::isfinite(candidate.health) || candidate.health <= 0.0f ||
                candidate.inVehicle ||
                !std::isfinite(candidate.distanceSquared) ||
                candidate.distanceSquared < minimumDistanceSquared ||
                candidate.distanceSquared > maximumDistanceSquared)
            {
                continue;
            }

            if (closestIndex < 0 || candidate.distanceSquared < closestDistanceSquared)
            {
                closestIndex = static_cast<int>(i);
                closestDistanceSquared = candidate.distanceSquared;
            }
        }

        return closestIndex;
    }
}
