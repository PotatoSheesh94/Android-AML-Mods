#pragma once

#include <cstdint>

namespace policeai
{
    constexpr uint64_t kBackupRequestCooldownMs = 5000;
    constexpr int kLAPDBackupOfficerCount = 4;
    constexpr int kLAPDMotorOfficerPedModel = 284;
    constexpr float kMotorcycleBackupMinimumVehicleSeparation = 22.0f;
    constexpr float kMotorcycleBackupFollowStopDistance = 18.0f;
    constexpr float kNpcReviveMaximumDistance = 2.5f;
    constexpr uint64_t kNpcReviveAnimationLoadTimeoutMs = 10000;
    constexpr uint64_t kNpcReviveTaskStartGraceMs = 1500;
    constexpr int kTaskComplexTreatAccidentType = 101;
    constexpr int kTaskSimpleGiveCprType = 102;

    inline bool IsNpcReviveCandidate(float distanceSquared, bool sameArea,
        bool dead, bool playerPed, bool managedOfficer, bool inVehicle) noexcept
    {
        return sameArea && dead && !playerPed && !managedOfficer && !inVehicle &&
            distanceSquared <= kNpcReviveMaximumDistance * kNpcReviveMaximumDistance;
    }

    inline bool ShouldDismountMotorcycleOfficer(float distanceSquared,
        bool alreadyDismounted) noexcept
    {
        return !alreadyDismounted && distanceSquared <=
            kMotorcycleBackupFollowStopDistance * kMotorcycleBackupFollowStopDistance;
    }

    inline bool IsSeparatedMotorcycleBackupSpawn(bool hasReferenceVehicle,
        float referenceVehicleDistanceSquared) noexcept
    {
        return !hasReferenceVehicle || referenceVehicleDistanceSquared >=
            kMotorcycleBackupMinimumVehicleSeparation * kMotorcycleBackupMinimumVehicleSeparation;
    }

    constexpr int kLAPDCityLosSantos = 1;
    constexpr int kLAPDCitySanFierro = 2;
    constexpr int kLAPDCityLasVenturas = 3;

    struct LAPDBackupCityProfile
    {
        int pedModel;
        int cruiserModel;
    };

    inline LAPDBackupCityProfile GetLAPDBackupCityProfile(int cityId) noexcept
    {
        switch (cityId)
        {
            case kLAPDCitySanFierro: return {281, 597};
            case kLAPDCityLasVenturas: return {282, 598};
            case kLAPDCityLosSantos:
            default: return {280, 596};
        }
    }

    inline bool IsLAPDBackupPedModel(int model) noexcept
    {
        return model == 280 || model == 281 || model == 282 || model == kLAPDMotorOfficerPedModel;
    }


    constexpr int kCountySheriffPedModel = 283;
    constexpr int kRangerVehicleModel = 599;
    constexpr int kPredatorVehicleModel = 430;
    constexpr int kCoastGuardCrewCount = 2;

    enum class LAPDBackupDispatchType : uint8_t
    {
        Precinct,
        RuralSheriff,
        CoastGuard
    };

    struct LAPDBackupDispatchProfile
    {
        int pedModel;
        int vehicleModel;
        int officerCount;
    };

    inline LAPDBackupDispatchType SelectLAPDBackupDispatchType(
        bool playerInWater, bool playerInBoat, int cityId) noexcept
    {
        if (playerInWater || playerInBoat)
            return LAPDBackupDispatchType::CoastGuard;
        return cityId == 0
            ? LAPDBackupDispatchType::RuralSheriff
            : LAPDBackupDispatchType::Precinct;
    }

    inline LAPDBackupDispatchProfile GetLAPDBackupDispatchProfile(
        LAPDBackupDispatchType dispatchType, int cityId) noexcept
    {
        if (dispatchType == LAPDBackupDispatchType::RuralSheriff)
            return {kCountySheriffPedModel, kRangerVehicleModel, kLAPDBackupOfficerCount};
        if (dispatchType == LAPDBackupDispatchType::CoastGuard)
        {
            const LAPDBackupCityProfile localPolice = GetLAPDBackupCityProfile(cityId);
            const int localPedModel = cityId == 0 ? kCountySheriffPedModel : localPolice.pedModel;
            return {localPedModel, kPredatorVehicleModel, kCoastGuardCrewCount};
        }
        const LAPDBackupCityProfile localPolice = GetLAPDBackupCityProfile(cityId);
        return {localPolice.pedModel, localPolice.cruiserModel, kLAPDBackupOfficerCount};
    }

    inline bool IsRuralSheriffPedModel(int model) noexcept
    {
        return model == kCountySheriffPedModel;
    }

    inline bool IsCoastGuardPredatorModel(int model) noexcept
    {
        return model == kPredatorVehicleModel;
    }

    inline bool CanAdoptLAPDPatrolCrew(int crewCount) noexcept
    {
        return crewCount >= 3 && crewCount <= kLAPDBackupOfficerCount;
    }

    inline bool IsBackupRequestOnCooldown(uint64_t now, uint64_t lastRequest) noexcept
    {
        return lastRequest != 0 &&
            (now < lastRequest || now - lastRequest < kBackupRequestCooldownMs);
    }
}
