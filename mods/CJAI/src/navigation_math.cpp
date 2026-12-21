#include "navigation_math.h"

#include <algorithm>
#include <cmath>

namespace
{
    bool Normalize(cjai::NavigationVector2& value)
    {
        const float lengthSquared = value.x * value.x + value.y * value.y;
        if (!std::isfinite(lengthSquared) || lengthSquared < 0.000001f)
            return false;

        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        value.x *= inverseLength;
        value.y *= inverseLength;
        return std::isfinite(value.x) && std::isfinite(value.y);
    }

    int16_t Axis(float value, float magnitude)
    {
        if (!std::isfinite(value) || !std::isfinite(magnitude))
            return 0;
        const float scaled = std::clamp(value * std::clamp(magnitude, 0.0f, 1.0f), -1.0f, 1.0f) * 127.0f;
        return static_cast<int16_t>(scaled);
    }
}

namespace cjai
{
    NavigationAxes CalculateNavigationAxes(
        NavigationVector2 direction,
        NavigationVector2 cameraRight,
        NavigationVector2 cameraForward,
        float inputMagnitude)
    {
        if (!Normalize(direction) || !Normalize(cameraRight) || !Normalize(cameraForward))
            return {0, 0};

        const float horizontal = direction.x * cameraRight.x + direction.y * cameraRight.y;
        const float forward = direction.x * cameraForward.x + direction.y * cameraForward.y;

        // GTA's walk-up/down accessor uses negative values for forward movement.
        return {Axis(horizontal, inputMagnitude), Axis(-forward, inputMagnitude)};
    }
}
