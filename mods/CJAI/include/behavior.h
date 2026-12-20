#pragma once

#include "navigation.h"

#include <cstdint>

namespace cjai
{
    enum class BehaviorState
    {
        Idle,
        Walking,
        AvoidingObstacle,
        Recovering
    };

    struct BehaviorInput
    {
        NavPoint position{};
        NavPoint target{};
        bool hasTarget = false;
        bool obstacleAhead = false;
        bool movementProgress = true;
        uint32_t elapsedMs = 0;
    };

    struct BehaviorOutput
    {
        BehaviorState state = BehaviorState::Idle;
        int16_t forward = 0;
        int16_t lateral = 0;
        bool requestNewDestination = false;
    };

    class BehaviorController
    {
    public:
        BehaviorOutput Update(const BehaviorInput& input);
        void Reset();

    private:
        BehaviorState state_ = BehaviorState::Idle;
        uint32_t blockedMs_ = 0;
        uint32_t avoidMs_ = 0;
        int16_t avoidDirection_ = 100;
    };
}
