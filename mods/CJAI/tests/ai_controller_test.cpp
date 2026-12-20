#include "../include/ai_controller.h"

#include <cassert>

int main()
{
    using cjai::State;

    // A fresh controller must never move before a verified backend is ready.
    assert(cjai::GetState() == State::Disabled);
    assert(!cjai::IsGameplayBackendReady());

    cjai::RequestEnable();
    assert(cjai::GetState() == State::AwaitingVerifiedGameBackend);

    // Backend initialization alone must not silently start autonomous input.
    cjai::SetGameplayBackendReady(true);
    assert(cjai::GetState() == State::AwaitingVerifiedGameBackend);

    // Explicit user action starts the controller only after backend readiness.
    cjai::RequestEnable();
    assert(cjai::GetState() == State::Requested);

    // The explicit STOP AI control disables autonomous movement immediately.
    cjai::RequestStop();
    assert(cjai::GetState() == State::Disabled);

    cjai::RequestEnable();
    assert(cjai::GetState() == State::Requested);

    // Losing backend readiness must fail closed and stop movement.
    cjai::SetGameplayBackendReady(false);
    assert(!cjai::IsGameplayBackendReady());
    assert(cjai::GetState() == State::Disabled);

    cjai::RequestEnable();
    assert(cjai::GetState() == State::AwaitingVerifiedGameBackend);

    return 0;
}
