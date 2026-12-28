#pragma once
namespace policeai
{
    inline bool IsWithinBackupArrivalPlayerRadius(
        bool playerOnFoot,
        float playerDistanceSquared) noexcept
    {
        constexpr float kOnFootArrivalRadiusSquared = 9.0f * 9.0f;
        constexpr float kVehicleArrivalRadiusSquared = 14.0f * 14.0f;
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
