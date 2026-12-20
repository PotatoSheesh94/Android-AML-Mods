#include "ai_controller.h"

#include <atomic>

namespace
{
    std::atomic<cjai::State> gState{cjai::State::Disabled};
}

namespace cjai
{
    void RequestEnable()
    {
        // Do not take over CJ until game-specific calls are verified for 2.11.311.
        gState.store(State::AwaitingVerifiedGameBackend, std::memory_order_release);
    }

    void RequestStop()
    {
        gState.store(State::Disabled, std::memory_order_release);
    }

    State GetState()
    {
        return gState.load(std::memory_order_acquire);
    }

    bool IsGameplayBackendReady()
    {
        return false;
    }
}
