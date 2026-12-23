#pragma once

namespace policeai
{
    // SA:COOP uses the existing WirePedState::extra byte. X_BACKUP is a
    // separate bit from X_WAVE and does not alter the network packet layout.
    constexpr unsigned char kBackupOfficerSyncExtraFlag = 1u << 1;
    constexpr int kBackupOfficerBlipColor = 2; // BLIP_COLOUR_BLUE
    constexpr int kBackupOfficerBlipScale = 2;
    constexpr unsigned long long kBackupOfficerBlipScanIntervalMs = 500;

    inline bool IsBackupOfficerBlipModel(int model) noexcept
    {
        return model == 280 || model == 285 || model == 286 || model == 287;
    }

    // Police AI creates managed officers with PEDTYPE_MISSION4 (27).
    // The model and active weapon signature distinguishes each backup agency.
    inline bool IsBackupOfficerBlipSignature(int model, int pedType, int weapon) noexcept
    {
        if (pedType != 27 || !IsBackupOfficerBlipModel(model))
            return false;

        switch (model)
        {
            case 280: return weapon == 22; // LAPD1 with Colt .45
            case 285: return weapon == 28; // SWAT with Micro SMG
            case 286: return weapon == 29; // FBI with MP5
            case 287: return weapon == 31; // Soldier with M4
            default: return false;
        }
    }
}
