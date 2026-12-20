#include "ped_pathfinder.h"

#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

int main()
{
    cjai::PedPathfinder pathfinder;
    std::vector<cjai::NavPoint> route{{1.0f, 2.0f}};

    assert(!pathfinder.IsAvailable());
    assert(!pathfinder.Initialize(0));
    assert(!pathfinder.IsAvailable());
    assert(!pathfinder.FindRoute({0.0f, 0.0f}, {10.0f, 10.0f}, 100.0f, route));
    assert(route.empty());

    route.push_back({3.0f, 4.0f});
    assert(!pathfinder.FindRoute(
        {std::numeric_limits<float>::quiet_NaN(), 0.0f},
        {10.0f, 10.0f}, 100.0f, route));
    assert(route.empty());

    assert(!pathfinder.FindRoute(
        {0.0f, 0.0f}, {10.0f, 10.0f}, -1.0f, route));
    assert(route.empty());
    return 0;
}
