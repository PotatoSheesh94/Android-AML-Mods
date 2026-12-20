#pragma once

namespace cjai
{
    struct Vector2
    {
        float x;
        float y;
    };

    struct VehicleThreatInput
    {
        // Vehicle position and velocity relative to CJ, in world-space XY.
        Vector2 relativePosition;
        Vector2 relativeVelocity;
        float predictionHorizonSeconds;
        float safetyRadius;
    };

    struct VehicleThreat
    {
        bool imminent;
        float timeToClosestApproach;
        float closestDistance;
        int dodgeSide;
    };

    // Predicts whether a moving vehicle will enter CJ's safety radius.
    // dodgeSide is -1 or +1 and describes a lateral direction, not a game input value.
    VehicleThreat EvaluateVehicleThreat(const VehicleThreatInput& input);
}
