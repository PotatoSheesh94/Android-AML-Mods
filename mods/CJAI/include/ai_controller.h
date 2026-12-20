#pragma once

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
}
