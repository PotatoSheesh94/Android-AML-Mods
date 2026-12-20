#include "navigation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace cjai
{
    namespace
    {
        float Distance(NavPoint a, NavPoint b)
        {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            return std::sqrt(dx * dx + dy * dy);
        }
    }

    NavRoute FindRoute(const std::vector<NavNode>& graph,
                       uint32_t startId,
                       uint32_t goalId)
    {
        NavRoute result;
        std::unordered_map<uint32_t, const NavNode*> nodes;
        nodes.reserve(graph.size());
        for (const NavNode& node : graph)
            nodes.emplace(node.id, &node);

        const auto start = nodes.find(startId);
        const auto goal = nodes.find(goalId);
        if (start == nodes.end() || goal == nodes.end())
            return result;
        if (startId == goalId)
        {
            result.nodeIds.push_back(startId);
            result.found = true;
            return result;
        }

        struct Entry { uint32_t id; float score; };
        struct Greater
        {
            bool operator()(const Entry& a, const Entry& b) const
            {
                return a.score > b.score;
            }
        };

        std::priority_queue<Entry, std::vector<Entry>, Greater> open;
        std::unordered_map<uint32_t, float> cost;
        std::unordered_map<uint32_t, uint32_t> parent;
        std::unordered_set<uint32_t> closed;
        cost[startId] = 0.0f;
        open.push({startId, Distance(start->second->position, goal->second->position)});

        while (!open.empty())
        {
            const uint32_t currentId = open.top().id;
            open.pop();
            if (!closed.insert(currentId).second)
                continue;
            if (currentId == goalId)
                break;

            const NavNode* current = nodes.at(currentId);
            for (uint32_t nextId : current->links)
            {
                const auto next = nodes.find(nextId);
                if (next == nodes.end() || closed.count(nextId) != 0)
                    continue;
                const float candidate = cost[currentId]
                    + Distance(current->position, next->second->position);
                const auto known = cost.find(nextId);
                if (known != cost.end() && candidate >= known->second)
                    continue;
                cost[nextId] = candidate;
                parent[nextId] = currentId;
                const float heuristic = Distance(next->second->position, goal->second->position);
                open.push({nextId, candidate + heuristic});
            }
        }

        if (cost.find(goalId) == cost.end())
            return result;

        for (uint32_t at = goalId;; at = parent.at(at))
        {
            result.nodeIds.push_back(at);
            if (at == startId)
                break;
        }
        std::reverse(result.nodeIds.begin(), result.nodeIds.end());
        result.totalDistance = cost[goalId];
        result.found = true;
        return result;
    }

    bool FindNearestNode(const std::vector<NavNode>& graph,
                         NavPoint position,
                         uint32_t& nodeId,
                         float maxDistance)
    {
        if (!std::isfinite(position.x) || !std::isfinite(position.y)
            || !std::isfinite(maxDistance) || maxDistance < 0.0f)
            return false;

        float best = maxDistance;
        bool found = false;
        for (const NavNode& node : graph)
        {
            if (!std::isfinite(node.position.x) || !std::isfinite(node.position.y))
                continue;
            const float distance = Distance(position, node.position);
            if (distance <= best)
            {
                best = distance;
                nodeId = node.id;
                found = true;
            }
        }
        return found;
    }
}
