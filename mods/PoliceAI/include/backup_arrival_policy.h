#pragma once
namespace policeai
{
    inline bool IsWithinBackupArrivalPlayerRadius(
        bool playerOnFoot,
        float playerDistanceSquared) noexcept
    {
        constexpr float kOnFootArrivalRadiusSquared = 12.0f * 12.0f;
        constexpr float kVehicleArrivalRadiusSquared = 20.0f * 20.0f;
        return playerDistanceSquared <= (playerOnFoot
            ? kOnFootArrivalRadiusSquared
            : kVehicleArrivalRadiusSquared);
    }

    inline bool ShouldDisembarkOnArrival(
        bool vehicleStopped,
        bool awaitingChoice,
        bool ridingInResponseVehicle) noexcept
    {
        return vehicleStopped && (!ridingInResponseVehicle || awaitingChoice);
    }
}
