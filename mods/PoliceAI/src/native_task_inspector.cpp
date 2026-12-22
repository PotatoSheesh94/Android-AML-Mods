#include "native_task_inspector.h"

#include <cstdio>
#include <cstring>

#include <mod/iaml.h>

#include "native_gtasa_211311.h"

namespace policeai::native
{
    namespace
    {
        using FindActiveTaskFn = void* (*)(void*, int);
        using GetTaskUseGunFn = void* (*)(void*);
        using ClearTasksFn = void (*)(void*, bool, bool);

        FindActiveTaskFn g_findActiveTask = nullptr;
        GetTaskUseGunFn g_getTaskUseGun = nullptr;
        ClearTasksFn g_clearTasks = nullptr;

#if defined(__aarch64__) || defined(AML64)
        template <typename T>
        T ReadField(const void* base, size_t offset)
        {
            T value{};
            if (base)
                std::memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(value));
            return value;
        }

        void* GetIntelligence(const void* ped)
        {
            return ped ? ReadField<void*>(ped, kPedIntelligenceOffset) : nullptr;
        }
#endif
    }

    NativeTaskApiStatus ResolveNativeTaskApi(IAML* aml, uintptr_t gameBase)
    {
        g_findActiveTask = nullptr;
        g_getTaskUseGun = nullptr;
        g_clearTasks = nullptr;

#if defined(__aarch64__) || defined(AML64)
        if (aml && gameBase)
        {
            g_findActiveTask = reinterpret_cast<FindActiveTaskFn>(
                aml->GetSym(gameBase, kSymTaskManagerFindActiveTaskByType));
            g_getTaskUseGun = reinterpret_cast<GetTaskUseGunFn>(
                aml->GetSym(gameBase, kSymPedIntelligenceGetTaskUseGun));
            g_clearTasks = reinterpret_cast<ClearTasksFn>(
                aml->GetSym(gameBase, kSymPedIntelligenceClearTasks));
        }
#else
        (void)aml;
        (void)gameBase;
#endif
        return GetNativeTaskApiStatus();
    }

    NativeTaskApiStatus GetNativeTaskApiStatus()
    {
        return NativeTaskApiStatus{
            g_findActiveTask != nullptr,
            g_getTaskUseGun != nullptr,
            g_clearTasks != nullptr,
        };
    }

    void* FindActiveTask(void* ped, int taskType)
    {
#if defined(__aarch64__) || defined(AML64)
        if (!ped || !g_findActiveTask)
            return nullptr;
        void* intel = GetIntelligence(ped);
        if (!intel)
            return nullptr;
        void* taskMgr = static_cast<uint8_t*>(intel) + kIntelligenceTaskMgrOffset;
        return g_findActiveTask(taskMgr, taskType);
#else
        (void)ped;
        (void)taskType;
        return nullptr;
#endif
    }

    bool HasActiveTask(void* ped, int taskType)
    {
        return FindActiveTask(ped, taskType) != nullptr;
    }

    void* GetActiveGunTask(void* ped)
    {
#if defined(__aarch64__) || defined(AML64)
        if (!ped || !g_getTaskUseGun)
            return nullptr;
        void* intel = GetIntelligence(ped);
        return intel ? g_getTaskUseGun(intel) : nullptr;
#else
        (void)ped;
        return nullptr;
#endif
    }

    bool IsPedEnteringVehicle(void* ped, void* targetVehicle)
    {
#if defined(__aarch64__) || defined(AML64)
        if (!ped || !g_findActiveTask)
            return false;
        const int enterTasks[] = {
            TASK_COMPLEX_ENTER_CAR_AS_DRIVER,
            TASK_COMPLEX_ENTER_CAR_AS_DRIVER_TIMED,
            TASK_COMPLEX_ENTER_CAR_AS_PASSENGER,
            TASK_COMPLEX_ENTER_CAR_AS_PASSENGER_TIMED,
        };
        for (int taskType : enterTasks)
        {
            void* task = FindActiveTask(ped, taskType);
            if (!task)
                continue;
            if (!targetVehicle)
                return true;
            if (ReadField<void*>(task, kEnterCarTaskVehicleOffset) == targetVehicle)
                return true;
        }
        return false;
#else
        (void)ped;
        (void)targetVehicle;
        return false;
#endif
    }

    bool IsPedLeavingVehicle(void* ped)
    {
        return HasActiveTask(ped, TASK_COMPLEX_LEAVE_CAR) ||
            HasActiveTask(ped, TASK_COMPLEX_LEAVE_ANY_CAR);
    }

    bool IsPedInCombat(void* ped)
    {
        return GetActiveGunTask(ped) != nullptr ||
            HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT) ||
            HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT_MELEE) ||
            HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT_ARMED) ||
            HasActiveTask(ped, TASK_SIMPLE_GANG_DRIVEBY);
    }

    bool ClearPedTasks(void* ped, bool primary, bool secondary)
    {
#if defined(__aarch64__) || defined(AML64)
        if (!ped || !g_clearTasks)
            return false;
        void* intel = GetIntelligence(ped);
        if (!intel)
            return false;
        g_clearTasks(intel, primary, secondary);
        return true;
#else
        (void)ped;
        (void)primary;
        (void)secondary;
        return false;
#endif
    }

    size_t FormatPedTaskSnapshot(void* ped, char* outBuf, size_t outBufSize)
    {
        if (!outBuf || outBufSize == 0)
            return 0;
        if (!ped)
        {
            const int written = std::snprintf(outBuf, outBufSize, "ped=null");
            return written > 0 ? static_cast<size_t>(written) : 0;
        }
#if defined(__aarch64__) || defined(AML64)
        if (!g_findActiveTask && !g_getTaskUseGun)
        {
            const int written = std::snprintf(outBuf, outBufSize, "native_task_api=unavailable");
            return written > 0 ? static_cast<size_t>(written) : 0;
        }
        const int enterDriver = (HasActiveTask(ped, TASK_COMPLEX_ENTER_CAR_AS_DRIVER) ||
            HasActiveTask(ped, TASK_COMPLEX_ENTER_CAR_AS_DRIVER_TIMED)) ? 1 : 0;
        const int enterPassenger = (HasActiveTask(ped, TASK_COMPLEX_ENTER_CAR_AS_PASSENGER) ||
            HasActiveTask(ped, TASK_COMPLEX_ENTER_CAR_AS_PASSENGER_TIMED)) ? 1 : 0;
        const int leaving = IsPedLeavingVehicle(ped) ? 1 : 0;
        const int combat = (HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT) ||
            HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT_MELEE) ||
            HasActiveTask(ped, TASK_COMPLEX_KILL_PED_ON_FOOT_ARMED)) ? 1 : 0;
        const int driveby = HasActiveTask(ped, TASK_SIMPLE_GANG_DRIVEBY) ? 1 : 0;
        const int gun = GetActiveGunTask(ped) != nullptr ? 1 : 0;
        const int playerData = HasPlayerDataPointer(ped) ? 1 : 0;
        const int written = std::snprintf(
            outBuf, outBufSize,
            "enter_drv=%d enter_pas=%d leave=%d combat=%d gun=%d driveby=%d player_data=%d",
            enterDriver, enterPassenger, leaving, combat, gun, driveby, playerData);
        return written > 0 ? static_cast<size_t>(written) : 0;
#else
        const int written = std::snprintf(outBuf, outBufSize, "abi=armv7_disabled");
        return written > 0 ? static_cast<size_t>(written) : 0;
#endif
    }

    bool SyncOfficerCopWeaponSkillByte(void* ped, int weaponType, uint8_t skill)
    {
#if defined(__aarch64__) || defined(AML64)
        if (!ped || weaponType != 22)
            return false;
        static_cast<uint8_t*>(ped)[kPedWeaponSkillOffset] = skill;
        return true;
#else
        (void)ped;
        (void)weaponType;
        (void)skill;
        return false;
#endif
    }

    bool HasPlayerDataPointer(void* ped)
    {
#if defined(__aarch64__) || defined(AML64)
        return ped && ReadField<void*>(ped, kPedPlayerDataOffset) != nullptr;
#else
        (void)ped;
        return false;
#endif
    }
}
