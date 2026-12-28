#pragma once

#include <cstdint>

namespace policeai
{
    // SA:COOP's exact GTA SA Android 2.11.311 source identifies
    // CPed::m_nCreatedBy as 0x548. Value 1 is PED_GAME. Value 2 is
    // PED_MISSION, used by script-created and mirrored network pedestrians.
    constexpr uint8_t kPedCreatedByGame = 1;

    // Only game-created pedestrians are locally owned ambient NPCs that can
    // safely receive this client's native CPR task. Managed backup officers
    // are deliberately allowed because their creator type is temporarily
    // switched to PED_GAME around CAccidentManager::ReportAccident.
    inline bool IsLocallyReviveablePed(uint8_t createdBy, bool managedOfficer)
    {
        return managedOfficer || createdBy == kPedCreatedByGame;
    }
}
