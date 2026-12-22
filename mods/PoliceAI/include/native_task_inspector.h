#pragma once

#include <cstddef>
#include <cstdint>

class IAML;

namespace policeai::native
{
    struct NativeTaskApiStatus
    {
        bool findActiveTask = false;
        bool getTaskUseGun = false;
        bool clearTasks = false;
    };

    // Resolves verified GTA SA 2.11.311 ARM64 native task APIs via AML.
    // On ARMv7 builds, returns all false and leaves every helper a safe no-op.
    NativeTaskApiStatus ResolveNativeTaskApi(IAML* aml, uintptr_t gameBase);
    NativeTaskApiStatus GetNativeTaskApiStatus();

    // Queries CTaskManager::FindActiveTaskByType on CPed::m_pIntelligence + 0x08.
    void* FindActiveTask(void* ped, int taskType);
    bool HasActiveTask(void* ped, int taskType);

    // Queries CPedIntelligence::GetTaskUseGun.
    void* GetActiveGunTask(void* ped);

    // True when ped has a native enter-car task (700/701/712/713).
    // When targetVehicle is non-null, requires the task's target vehicle (+0x18) to match.
    bool IsPedEnteringVehicle(void* ped, void* targetVehicle = nullptr);

    // True when ped has a native leave-car task (704/714).
    bool IsPedLeavingVehicle(void* ped);

    // True when ped has a native combat, drive-by, or active gun task (1000-1002, 1022).
    bool IsPedInCombat(void* ped);

    // Wraps CPedIntelligence::ClearTasks(primary, secondary) when resolved.
    bool ClearPedTasks(void* ped, bool primary, bool secondary);

    // Formats a compact live native task snapshot for crash/co-op diagnostic logs.
    size_t FormatPedTaskSnapshot(void* ped, char* outBuf, size_t outBufSize);

    // Mirrors SA:COOP Peds.cpp handling of CPed::m_nWeaponSkill (+0x8FC) for
    // mission-ped backup officers holding a Colt .45 (weapon 22 -> skill 3).
    bool SyncOfficerCopWeaponSkillByte(void* ped, int weaponType, uint8_t skill);

    // Returns true when CPed::m_pPlayerData (+0x540) is non-null (local or remote player).
    bool HasPlayerDataPointer(void* ped);
}
