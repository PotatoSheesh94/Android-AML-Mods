#include "behavior.h"

#include <cmath>

namespace cjai
{
    namespace
    {
        constexpr float kArrivalDistance = 1.25f;
        constexpr uint32_t kAvoidDurationMs = 900;
        constexpr uint32_t kRecoverAfterMs = 1800;
        constexpr int16_t kForwardInput = -90;
    }

    BehaviorOutput BehaviorController::Update(const BehaviorInput& input)
    {
        BehaviorOutput output;
        if (!input.hasTarget || !std::isfinite(input.position.x)
            || !std::isfinite(input.position.y) || !std::isfinite(input.target.x)
            || !std::isfinite(input.target.y))
        {
            state_ = BehaviorState::Idle;
            blockedMs_ = 0;
            avoidMs_ = 0;
            output.state = state_;
            output.requestNewDestination = !input.hasTarget;
            return output;
        }

        const float dx = input.target.x - input.position.x;
        const float dy = input.target.y - input.position.y;
        if (dx * dx + dy * dy <= kArrivalDistance * kArrivalDistance)
        {
            state_ = BehaviorState::Idle;
            blockedMs_ = 0;
            avoidMs_ = 0;
            output.state = state_;
            output.requestNewDestination = true;
            return output;
        }

        if (input.obstacleAhead)
        {
            state_ = BehaviorState::AvoidingObstacle;
            avoidMs_ = kAvoidDurationMs;
            avoidDirection_ = (dx >= 0.0f) ? -100 : 100;
            blockedMs_ += input.elapsedMs;
        }
        else if (!input.movementProgress)
        {
            blockedMs_ += input.elapsedMs;
            if (blockedMs_ >= kRecoverAfterMs)
                state_ = BehaviorState::Recovering;
            else if (avoidMs_ > 0)
                state_ = BehaviorState::AvoidingObstacle;
            else
                state_ = BehaviorState::Walking;
        }
        else
        {
            blockedMs_ = 0;
            if (avoidMs_ > input.elapsedMs)
                avoidMs_ -= input.elapsedMs;
            else
                avoidMs_ = 0;
            state_ = avoidMs_ > 0 ? BehaviorState::AvoidingObstacle
                                  : BehaviorState::Walking;
        }

        output.state = state_;
        if (state_ == BehaviorState::Walking)
        {
            output.forward = kForwardInput;
            output.lateral = (dx > 0.5f) ? 24 : ((dx < -0.5f) ? -24 : 0);
        }
        else if (state_ == BehaviorState::AvoidingObstacle)
        {
            output.forward = -55;
            output.lateral = avoidDirection_;
        }
        else if (state_ == BehaviorState::Recovering)
        {
            output.forward = 0;
            output.lateral = avoidDirection_;
            output.requestNewDestination = true;
        }
        return output;
    }

    void BehaviorController::Reset()
    {
        state_ = BehaviorState::Idle;
        blockedMs_ = 0;
        avoidMs_ = 0;
        avoidDirection_ = 100;
    }
}
