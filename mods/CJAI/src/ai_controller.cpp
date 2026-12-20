#include "ai_controller.h"

#include <atomic>

namespace
{
    std::atomic<cjai::State> gState{cjai::State::Disabled};
    std::atomic<bool> gBackendReady{false};
}

namespace cjai
{
    void SetGameplayBackendReady(bool ready)
    {
        gBackendReady.store(ready, std::memory_order_release);
        if (!ready)
            RequestStop();
    }

    void RequestEnable()
    {
        if (!gBackendReady.load(std::memory_order_acquire))
        {
            gState.store(State::AwaitingVerifiedGameBackend, std::memory_order_release);
            return;
        }

        gState.store(State::Requested, std::memory_order_release);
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
        return gBackendReady.load(std::memory_order_acquire);
    }
}
