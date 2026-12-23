#pragma once

namespace policeai
{
    // GTA SA Android CPed::bDontDragMeOutCar is bit 29 of CPed::m_nPedFlags.
    // SA:COOP carries this existing state as F_NO_DRAG in G_PED_SYNC.
    constexpr unsigned int kBackupOfficerSyncMarker = 1u << 29;
    constexpr int kBackupOfficerBlipColor = 2; // BLIP_COLOUR_BLUE
    constexpr int kBackupOfficerBlipScale = 2;
    constexpr unsigned long long kBackupOfficerBlipScanIntervalMs = 500;

    inline bool IsBackupOfficerBlipModel(int model) noexcept
    {
        return model == 280 || model == 285 || model == 286 || model == 287;
    }

    // SA:COOP creates remote mirrors of mission-type backup peds as civilian
    // peds (type 4 or 5), then applies the synced F_NO_DRAG marker bit.
    inline bool IsBackupOfficerBlipPedType(int pedType) noexcept
    {
        return pedType == 4 || pedType == 5 || pedType == 27;
    }

    inline bool IsBackupOfficerBlipSignature(int model, int pedType, int weapon) noexcept
    {
        if (!IsBackupOfficerBlipModel(model) || !IsBackupOfficerBlipPedType(pedType))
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
