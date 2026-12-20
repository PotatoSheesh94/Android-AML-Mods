#include "vehicle_threat.h"

#include <cmath>

namespace cjai
{
    VehicleThreat EvaluateVehicleThreat(const VehicleThreatInput& input)
    {
        constexpr float kEpsilon = 0.0001f;

        const float rx = input.relativePosition.x;
        const float ry = input.relativePosition.y;
        const float vx = input.relativeVelocity.x;
        const float vy = input.relativeVelocity.y;
        const float speedSquared = vx * vx + vy * vy;
        const float closingDot = rx * vx + ry * vy;

        VehicleThreat result{false, 0.0f, 0.0f, 1};

        if (!std::isfinite(rx) || !std::isfinite(ry)
            || !std::isfinite(vx) || !std::isfinite(vy)
            || !std::isfinite(input.predictionHorizonSeconds)
            || !std::isfinite(input.safetyRadius)
            || input.predictionHorizonSeconds <= 0.0f
            || input.safetyRadius <= 0.0f
            || speedSquared <= kEpsilon
            || closingDot >= -kEpsilon)
            return result;

        const float time = -closingDot / speedSquared;
        if (!std::isfinite(time) || time < 0.0f
            || time > input.predictionHorizonSeconds)
            return result;

        const float closestX = rx + vx * time;
        const float closestY = ry + vy * time;
        const float closestDistance = std::sqrt(
            closestX * closestX + closestY * closestY);

        result.timeToClosestApproach = time;
        result.closestDistance = closestDistance;

        if (!std::isfinite(closestDistance)
            || closestDistance > input.safetyRadius)
            return result;

        // Pick the side that increases separation at the predicted closest point.
        // For a perfectly head-on approach, choose +1 consistently.
        const float inverseSpeed = 1.0f / std::sqrt(speedSquared);
        const float lateralX = -vy * inverseSpeed;
        const float lateralY = vx * inverseSpeed;
        const float awayX = -closestX;
        const float awayY = -closestY;
        const float sideDot = lateralX * awayX + lateralY * awayY;

        result.imminent = true;
        result.dodgeSide = sideDot < -kEpsilon ? -1 : 1;
        return result;
    }
}
