#pragma once

#include <cstddef>
#include <cstdint>

namespace policeai::native
{
    // Verified native GTA SA Android 2.11.311 ARM64 mangled symbols.
    // Independently confirmed against Karimov-Akbar/sa-coop-android:
    //   src/android/entities/ped/Peds.cpp
    //   src/android/entities/player/CopyPed.cpp
    constexpr const char* kSymTaskManagerFindActiveTaskByType =
        "_ZNK12CTaskManager20FindActiveTaskByTypeEi";
    constexpr const char* kSymPedIntelligenceGetTaskUseGun =
        "_ZNK16CPedIntelligence13GetTaskUseGunEv";
    constexpr const char* kSymPedIntelligenceClearTasks =
        "_ZN16CPedIntelligence10ClearTasksEbb";

    // Verified native GTA SA eTaskType identifiers (from sampzone/GTA_2.11.311
    // eTaskType.h and cross-checked with sa-coop-android Peds.cpp).
    enum eNativeTaskType : int
    {
        TASK_COMPLEX_ENTER_CAR_AS_PASSENGER = 700,
        TASK_COMPLEX_ENTER_CAR_AS_DRIVER = 701,
        TASK_COMPLEX_LEAVE_CAR = 704,
        TASK_COMPLEX_ENTER_CAR_AS_PASSENGER_TIMED = 712,
        TASK_COMPLEX_ENTER_CAR_AS_DRIVER_TIMED = 713,
        TASK_COMPLEX_LEAVE_ANY_CAR = 714,
        TASK_COMPLEX_KILL_PED_ON_FOOT = 1000,
        TASK_COMPLEX_KILL_PED_ON_FOOT_MELEE = 1001,
        TASK_COMPLEX_KILL_PED_ON_FOOT_ARMED = 1002,
        TASK_SIMPLE_GANG_DRIVEBY = 1022,
    };

#if defined(__aarch64__) || defined(AML64)
    // Verified GTA SA Android 2.11.311 ARM64 field offsets.
    // Do not expose these offsets on ARMv7 because only the ARM64 build is verified.
    constexpr size_t kPedSpeechOffset = 0x340;
    constexpr size_t kPedSpeechSize = 0x130;
    constexpr size_t kPedSpeechInitializedOffset = 0xB8;
    constexpr size_t kPedSpeechVoiceTypeOffset = 0xBA;
    constexpr size_t kPedSpeechVoiceIdOffset = 0xBC;

    constexpr size_t kPedIntelligenceOffset = 0x538;
    constexpr size_t kIntelligenceTaskMgrOffset = 0x08;
    constexpr size_t kPedPlayerDataOffset = 0x540;
    constexpr size_t kPedCreatedByOffset = 0x548;
    constexpr size_t kPedWeaponSkillOffset = 0x8FC;

    // CTaskComplexEnterCar / CTaskComplexEnterCarAsDriverTimed target CVehicle*.
    constexpr size_t kEnterCarTaskVehicleOffset = 0x18;

    // Native CPed::m_nWeaponSkill values used by GTA SA weapon tasks.
    constexpr uint8_t kWeaponSkillStandard = 1;
    constexpr uint8_t kWeaponSkillCop = 3;
#endif
}
