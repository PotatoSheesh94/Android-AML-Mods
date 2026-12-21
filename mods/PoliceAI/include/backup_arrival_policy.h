#pragma once
namespace policeai
{
    inline bool ShouldDisembarkOnArrival(bool awaitingChoice, bool ridingInResponseVehicle) noexcept
    {
        return !ridingInResponseVehicle || awaitingChoice;
    }
}
