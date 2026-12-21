#pragma once

namespace cjai
{
    bool InitializeGameBackend();
    void SetRideWithGroveEnabled(bool enabled);
    void SetGangCigaretteEnabled(bool enabled);
    void SetGangBeerEnabled(bool enabled);
    void ShutdownGameBackend();
}
