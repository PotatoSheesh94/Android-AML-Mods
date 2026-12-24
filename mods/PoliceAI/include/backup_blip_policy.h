#pragma once

namespace policeai
{
    constexpr int kBackupOfficerBlipColor = 2; // BLIP_COLOUR_BLUE
    constexpr int kBackupOfficerBlipScale = 2;
    constexpr unsigned long long kBackupOfficerBlipScanIntervalMs = 500;

    inline bool IsBackupOfficerBlipModel(int model) noexcept
    {
        return model == 280 || model == 281 || model == 282 || model == 283 || model == 284 || model == 285 || model == 286 || model == 287;
    }

    inline bool IsBackupVehicleBlipModel(int model) noexcept
    {
        return model == 430; // Coast Guard Predator
    }

}
