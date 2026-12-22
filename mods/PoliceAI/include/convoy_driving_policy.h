#pragma once

#include <algorithm>

namespace policeai
{
    // Cruise speed for one escort car.
    // gap: distance to its formation point. toPlayer: distance to the player.
    // slotBack: how far behind the player its formation point is.
    inline float EscortCruiseSpeed(float playerSpeed, float gap, float toPlayer,
        float slotBack, bool carAhead) noexcept
    {
        float speed = playerSpeed + std::min((gap - 6.0f) * 0.6f, 15.0f);
        if (toPlayer < slotBack - 5.0f)
            speed = playerSpeed - 6.0f; // too close to the player: drop back
        if (playerSpeed < 2.0f && gap < 8.0f)
            speed = 0.0f;               // player stopped and escort is in place
        if (carAhead)
            speed = std::min(speed, 6.0f); // do not ram the car in front
        return std::clamp(speed, 0.0f, 45.0f);
    }
}
