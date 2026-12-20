#include "../include/vehicle_threat.h"

#include <cassert>
#include <cmath>
#include <limits>

int main()
{
    using cjai::VehicleThreatInput;
    using cjai::EvaluateVehicleThreat;

    // A vehicle approaching directly should be identified as a threat.
    auto headOn = EvaluateVehicleThreat({{0.0f, 12.0f}, {0.0f, -6.0f}, 3.0f, 2.0f});
    assert(headOn.imminent);
    assert(std::fabs(headOn.timeToClosestApproach - 2.0f) < 0.001f);
    assert(headOn.closestDistance < 0.001f);
    assert(headOn.dodgeSide == 1 || headOn.dodgeSide == -1);

    // A vehicle travelling away from CJ is not a threat.
    auto receding = EvaluateVehicleThreat({{0.0f, 8.0f}, {0.0f, 4.0f}, 3.0f, 2.0f});
    assert(!receding.imminent);

    // A crossing vehicle with a close predicted pass is a threat.
    auto crossing = EvaluateVehicleThreat({{8.0f, 0.0f}, {-4.0f, 0.0f}, 3.0f, 1.5f});
    assert(crossing.imminent);
    assert(crossing.closestDistance < 0.001f);

    // A near miss outside the safety radius is not a threat.
    auto nearMiss = EvaluateVehicleThreat({{8.0f, 2.5f}, {-4.0f, 0.0f}, 3.0f, 2.0f});
    assert(!nearMiss.imminent);
    assert(std::fabs(nearMiss.closestDistance - 2.5f) < 0.001f);

    // A diagonal approach chooses the side that increases separation.
    auto diagonalLeft = EvaluateVehicleThreat({{10.0f, 0.0f}, {-4.0f, 1.0f}, 3.0f, 2.0f});
    auto diagonalRight = EvaluateVehicleThreat({{10.0f, 0.0f}, {-4.0f, -1.0f}, 3.0f, 2.0f});
    assert(diagonalLeft.imminent);
    assert(diagonalRight.imminent);
    assert(diagonalLeft.dodgeSide == -diagonalRight.dodgeSide);

    // Vehicles that cannot reach the predicted closest point within the horizon are ignored.
    auto distant = EvaluateVehicleThreat({{0.0f, 40.0f}, {0.0f, -2.0f}, 3.0f, 2.0f});
    assert(!distant.imminent);

    // Stationary and invalid observations fail closed.
    auto stationary = EvaluateVehicleThreat({{0.0f, 1.0f}, {0.0f, 0.0f}, 3.0f, 2.0f});
    assert(!stationary.imminent);

    auto invalid = EvaluateVehicleThreat({
        {std::numeric_limits<float>::quiet_NaN(), 1.0f},
        {0.0f, -1.0f}, 3.0f, 2.0f
    });
    assert(!invalid.imminent);

    auto invalidRange = EvaluateVehicleThreat({{0.0f, 1.0f}, {0.0f, -1.0f}, 3.0f, 0.0f});
    assert(!invalidRange.imminent);

    return 0;
}
