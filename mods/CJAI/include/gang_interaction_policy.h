#pragma once

#include <cstddef>
#include <cstdint>

namespace cjai
{
    struct GangInteractionCandidate
    {
        uintptr_t ped;
        int pedType;
        int createdBy;
        float health;
        bool inVehicle;
        float distanceSquared;
    };

    int FindClosestGangInteractionCandidate(
        const GangInteractionCandidate* candidates,
        std::size_t count,
        uintptr_t playerPed,
        int groveStreetPedType,
        int randomPedCreationType,
        float minimumDistanceSquared,
        float maximumDistanceSquared);
}
