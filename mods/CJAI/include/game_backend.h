#pragma once

namespace cjai
{
    enum class GangAction
    {
        Greet = 1,
        Talk = 2,
        GangSign = 3,
        Smoke = 4,
        Drink = 5,
        HangOut = 6
    };

    enum class GangMovement
    {
        Walk = 0,
        Run = 1,
        Wander = 2
    };

    bool InitializeGameBackend();
    void SetRideWithGroveEnabled(bool enabled);
    void SetGangCigaretteEnabled(bool enabled);
    void SetGangBeerEnabled(bool enabled);
    void SetManualControlEnabled(bool enabled);
    void RequestGangAction(GangAction action);
    void RequestGangMovement(GangMovement movement);
    void RequestGangGroupJoin();
    void RequestGangGroupLeave();
    void ShutdownGameBackend();
}
