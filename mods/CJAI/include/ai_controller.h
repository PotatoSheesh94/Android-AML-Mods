#pragma once

namespace cjai
{
    enum class State
    {
        Disabled,
        Requested,
        AwaitingVerifiedGameBackend
    };

    void RequestEnable();
    void RequestStop();
    State GetState();
    bool IsGameplayBackendReady();
}
