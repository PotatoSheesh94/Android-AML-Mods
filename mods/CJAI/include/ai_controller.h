#pragma once

#include <cstdint>

namespace cjai
{
    enum class State
    {
        Disabled,
        Requested,
        AwaitingVerifiedGameBackend
    };

    void SetGameplayBackendReady(bool ready);
    void RequestEnable();
    void RequestStop();
    State GetState();
    bool IsGameplayBackendReady();
    uint32_t GetActivationGeneration();
}
