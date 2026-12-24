#pragma once

#include <cstdint>

namespace policeai
{
    constexpr uint64_t kBackupRequestCooldownMs = 5000;
    constexpr int kLAPDBackupOfficerCount = 4;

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
        return model == 280 || model == 281 || model == 282;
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
