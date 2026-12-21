#include "ai_controller.h"

#include <atomic>

namespace
{
    std::atomic<cjai::State> gState{cjai::State::Disabled};
    std::atomic<bool> gBackendReady{false};
    std::atomic<uint32_t> gActivationGeneration{0};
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

        // Each explicit enable starts a fresh backend activation epoch. This
        // is observed on the game thread so rapid OFF/ON taps cannot leave
        // stale vehicle-exit or task-suppression latches behind.
        gActivationGeneration.fetch_add(1U, std::memory_order_acq_rel);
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

    uint32_t GetActivationGeneration()
    {
        return gActivationGeneration.load(std::memory_order_acquire);
    }
}
