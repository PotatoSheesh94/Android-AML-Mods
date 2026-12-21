#pragma once

#include <cstdint>

namespace cjai
{
    struct NavigationVector2
    {
        float x;
        float y;
    };

    struct NavigationAxes
    {
        int16_t leftRight;
        int16_t upDown;
    };

    NavigationAxes CalculateNavigationAxes(
        NavigationVector2 direction,
        NavigationVector2 cameraRight,
        NavigationVector2 cameraForward,
        float inputMagnitude = 1.0f);
}
