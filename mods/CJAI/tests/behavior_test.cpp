#include "../include/behavior.h"

#include <cassert>

int main()
{
    cjai::BehaviorController controller;
    cjai::BehaviorInput input;
    input.hasTarget = true;
    input.position = {0.0f, 0.0f};
    input.target = {10.0f, 0.0f};
    input.movementProgress = true;

    auto output = controller.Update(input);
    assert(output.state == cjai::BehaviorState::Walking);
    assert(output.forward < 0);

    input.obstacleAhead = true;
    output = controller.Update(input);
    assert(output.state == cjai::BehaviorState::AvoidingObstacle);
    assert(output.lateral != 0);

    input.obstacleAhead = false;
    input.movementProgress = false;
    input.elapsedMs = 1900;
    output = controller.Update(input);
    assert(output.state == cjai::BehaviorState::Recovering);
    assert(output.requestNewDestination);

    input.position = {9.5f, 0.0f};
    output = controller.Update(input);
    assert(output.state == cjai::BehaviorState::Idle);
    assert(output.requestNewDestination);

    controller.Reset();
    input.hasTarget = false;
    output = controller.Update(input);
    assert(output.state == cjai::BehaviorState::Idle);
    return 0;
}
