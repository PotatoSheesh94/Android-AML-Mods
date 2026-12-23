#pragma once
namespace policeai
{
    inline bool ShouldDisembarkOnArrival(
        bool vehicleStopped,
        bool awaitingChoice,
        bool ridingInResponseVehicle) noexcept
    {
        return vehicleStopped && (!ridingInResponseVehicle || awaitingChoice);
    }
}
