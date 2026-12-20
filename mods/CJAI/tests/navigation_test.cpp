#include "../include/navigation.h"

#include <cassert>
#include <cmath>
#include <vector>

int main()
{
    const std::vector<cjai::NavNode> graph{
        {1, {0.0f, 0.0f}, {2, 3}},
        {2, {1.0f, 0.0f}, {1, 4}},
        {3, {0.0f, 3.0f}, {1, 4}},
        {4, {2.0f, 0.0f}, {2, 3}}
    };

    const cjai::NavRoute route = cjai::FindRoute(graph, 1, 4);
    assert(route.found);
    assert(route.nodeIds.size() == 3);
    assert(route.nodeIds.front() == 1);
    assert(route.nodeIds.back() == 4);
    assert(std::fabs(route.totalDistance - 2.0f) < 0.001f);

    assert(!cjai::FindRoute(graph, 1, 99).found);
    assert(cjai::FindRoute(graph, 2, 2).nodeIds.size() == 1);

    uint32_t nearest = 0;
    assert(cjai::FindNearestNode(graph, {1.8f, 0.1f}, nearest, 1.0f));
    assert(nearest == 4);
    assert(!cjai::FindNearestNode(graph, {20.0f, 20.0f}, nearest, 1.0f));
    assert(!cjai::FindNearestNode(graph, {NAN, 0.0f}, nearest, 5.0f));
    return 0;
}
