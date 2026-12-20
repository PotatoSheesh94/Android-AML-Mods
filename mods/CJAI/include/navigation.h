#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace cjai
{
    struct NavPoint
    {
        float x;
        float y;
    };

    struct NavNode
    {
        uint32_t id;
        NavPoint position;
        std::vector<uint32_t> links;
    };

    struct NavRoute
    {
        std::vector<uint32_t> nodeIds;
        float totalDistance = 0.0f;
        bool found = false;
    };

    // A* over a caller-supplied graph. The game adapter must provide verified
    // pedestrian path nodes before this planner can be used in live gameplay.
    NavRoute FindRoute(const std::vector<NavNode>& graph,
                       uint32_t startId,
                       uint32_t goalId);
    bool FindNearestNode(const std::vector<NavNode>& graph,
                         NavPoint position,
                         uint32_t& nodeId,
                         float maxDistance);
}
