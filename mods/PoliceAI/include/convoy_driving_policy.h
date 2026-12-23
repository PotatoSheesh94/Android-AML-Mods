#pragma once

#include <algorithm>

namespace policeai
{
    // Cruise speed for one escort car.
    // gap: distance to its formation point. toPlayer: distance to the player.
    // slotBack: how far behind the player its formation point is.
    // Match the player's road speed and add stronger catch-up when the escort falls behind.
    inline float EscortCruiseSpeed(float playerSpeed, float gap, float toPlayer,
        float slotBack, bool carAhead) noexcept
    {
        const bool playerStopped = playerSpeed < 2.0f;
        float speed = playerSpeed + std::min((gap - 2.0f) * 1.0f, 20.0f);
        if (playerStopped)
            // Keep creeping until actually lined up behind the player.
            speed = (gap < 2.5f || toPlayer < slotBack - 2.0f) ? 0.0f : std::max(speed, 4.0f);
        else if (toPlayer < slotBack - 2.0f)
            speed = playerSpeed - 6.0f; // too close to the player: drop back
        if (carAhead)
            speed = std::min(speed, playerStopped ? 0.0f : playerSpeed - 2.0f);
        return std::clamp(speed, 0.0f, 65.0f);
    }
}
