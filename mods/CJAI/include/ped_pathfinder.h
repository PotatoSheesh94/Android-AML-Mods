#pragma once

#include "navigation.h"

#include <cstdint>
#include <vector>

namespace cjai
{
    // Read-only adapter for GTA SA 2.11.311's native CPathFind pedestrian
    // graph. It resolves exported symbols and reads path nodes only.
    // Keep live calls disabled until validated in a real game process.
    class PedPathfinder
    {
    public:
        bool Initialize(uintptr_t gameLibrary);
        bool IsAvailable() const;
        bool FindRoute(NavPoint origin,
                       NavPoint destination,
                       float maxDistance,
                       std::vector<NavPoint>& route) const;

    private:
        uintptr_t paths_ = 0;
        uintptr_t closestNode_ = 0;
        uintptr_t pathSearch_ = 0;
    };
}
