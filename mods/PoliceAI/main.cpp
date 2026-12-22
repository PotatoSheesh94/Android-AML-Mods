#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdarg>
#include <ctime>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>
#include "include/ride_along_timing.h"
#include "include/convoy_driving_policy.h"
#include "include/officer_combat_policy.h"
#include "include/backup_arrival_policy.h"
#include "include/backup_request_policy.h"
#include "include/backup_wanted_policy.h"
#include "include/backup_follow_policy.h"
#include "include/scripted_task_guard.h"

#include <jni.h>
#include <mod/amlmod.h>
#include <mod/logger.h>

#include "police_crash_logger.h"

#if defined(__aarch64__) || defined(AML64)
#include <elf.h>
#include <link.h>
#endif

#include "police_ai_overlay_dex.h"

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "Police AI requires AML headers with IAML_VER 1.5.0 or newer."
#endif

MYMOD(net.potatosheesh.policeai, Police AI, 0.9.38, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.5.0)
END_DEPLIST()

namespace
{
    constexpr const char* kGamePackage = "com.rockstargames.gtasa";
    constexpr const char* kGameVersion = "2.11.311";
    constexpr const char* kOverlayClass = "net.potatosheesh.policeai.PoliceAIOverlay";

    constexpr int kLAPD1Model = 280;
    constexpr int kColt45WeaponType = 22;
    constexpr int8_t kColt45CopWeaponSkill = 3;
    constexpr int kLAPDCruiserModel = 596;
    constexpr int kFBIRancherModel = 490;
    constexpr int kSWATEnforcerModel = 427;
    constexpr int kPoliceMaverickModel = 497;
    constexpr int kMilitaryPatriotModel = 470; // GTA SA Patriot, four seats
    constexpr int kMilitarySoldierModel = 287;
    constexpr int kM4WeaponType = 31;
    constexpr int kM4WeaponModel = 356;
    constexpr int kCopPedType = 6;
    // Managed backup officers use a reserved mission ped type, not native
    // COP type. This prevents GTA's autonomous CCopPed criminal-hunt behavior.
    // Their police appearance and loadout remain unchanged.
    constexpr int kBackupOfficerPedType = 27; // PEDTYPE_MISSION4
    constexpr int kMicroSmgWeaponType = 28; // WEAPONTYPE_MICRO_UZI
    constexpr int kMicroSmgWeaponModel = 352; // weapon model for WEAPONTYPE_MICRO_UZI
    constexpr float kBackupResponseCruiseSpeed = 45.0f;
    // GTA SA DRIVING_STYLE_AVOID_CARS: steer around obstructing cars.
    constexpr int kBackupResponseDrivingStyle = 5;
    // Native GTA SA DRIVING_STYLE_AVOID_CARS. The convoy still uses the
    // road-network TASK_CAR_DRIVE_TO_COORD task, but steers around traffic.
    constexpr int kBackupConvoyDrivingStyle = 5;
    constexpr int kPedModel = 0x32;
    constexpr int kPedArea = 0x4B;
    constexpr int kPedHealth = 0x6AC;
    constexpr int kPedType = 0x720;
    constexpr int kCriminalPedType = 20;
    constexpr int kFirstGangPedType = 7;
    constexpr int kLastGangPedType = 16;
    constexpr int kPedMatrix = 0x18;
    constexpr int kPedPlacement = 0x08;
    constexpr int kPedPoolKeepFree = 8;
    constexpr int kPedVehicle = 0x708;
    constexpr int kPedFlags1 = 0x585;

    struct Vec3
    {
        float x;
        float y;
        float z;
    };

    struct TaskCommandStamp
    {
        int pedHandle = -1;
        uint16_t opcode = 0;
        uint64_t fingerprint = 0;
        uint64_t issuedAtMs = 0;
    };
    std::vector<TaskCommandStamp> g_taskCommandStamps;

    struct ConvoyExitState
    {
        int officerHandle = -1;
        uint64_t lastIssuedAtMs = 0;
    };

    struct ConvoyCruiser
    {
        int officerHandle = -1;
        int vehicleHandle = -1;
        int vehicleModel = kLAPDCruiserModel;
        int formationSlot = 0;
        uint64_t lastOrderMs = 0;
        Vec3 lastTarget{};
        bool taskIssued = false;
        bool boarding = false;
        bool ownedVehicle = false;
        uint64_t boardingStartedAtMs = 0;
    };


    struct RunningScript
    {
        void* next;
        void* prev;
        char name[8];
        uint8_t* baseIP;
        uint8_t* currentIP;
        uint8_t* stack[8];
        uint16_t sp;
        int32_t locals[40];
        int32_t timers[2];
        uint8_t isActive;
        uint8_t condResult;
        uint8_t useMissionCleanup;
        uint8_t isExternal;
        uint8_t textBlockOverride;
        int8_t brainType;
        uint32_t wakeTime;
        uint16_t logicalOp;
        uint8_t notFlag;
        uint8_t wastedBustedCheck;
        uint8_t wastedOrBusted;
        int32_t sceneSkipIP;
        uint8_t isMission;
    };
#if defined(__aarch64__)
    static_assert(sizeof(RunningScript) == 0x130, "2.11.311 script layout mismatch");
    static_assert(offsetof(RunningScript, currentIP) == 0x20, "script IP offset mismatch");
    static_assert(offsetof(RunningScript, locals) == 0x6C, "script locals offset mismatch");
    static_assert(offsetof(RunningScript, condResult) == 0x115, "script condition offset mismatch");
    static_assert(offsetof(RunningScript, isMission) == 0x12C, "script mission offset mismatch");
#endif

    using ScriptInitFn = void (*)(RunningScript*);
    using ProcessOneCommandFn = int8_t (*)(RunningScript*);
    using FindPlayerPedFn = void* (*)(int);
    using GetPedFn = void* (*)(int);
    using GetPedRefFn = int (*)(void*);
    using FindPlayerVehicleFn = void* (*)(int, bool);
    using GetVehicleRefFn = int (*)(void*);
    using GetVehicleFn = void* (*)(int);
    using ApplicationTickFn = bool (*)(float);
    using GetPedWeaponSkillFn = int8_t (*)(void*, int);
    using GetPedTypeAcquaintancesFn = uint32_t (*)(int, int);
    using SetPedTypeAsAcquaintanceFn = void (*)(int, int, int);
    using ClearPedTypeAsAcquaintanceFn = void (*)(int, int, int);
    using PedTypeSaveFn = void (*)();
    using PedSayScriptFn = void (*)(void*, int, bool, bool, bool);
    using PedSayContextFn = int16_t (*)(void*, uint16_t, uint32_t, float, bool, bool, bool);
    using PedGetTalkingFn = bool (*)(void*);
    using PedSpeechInitialiseFn = void (*)(void*, void*);
    using PedSpeechStopFn = void (*)(void*);
    using PedSetDefaultDecisionMakerFn = void (*)(void*);

    uintptr_t g_gameBase = 0;
    uintptr_t g_pedPoolSlotAddress = 0;
    uintptr_t g_vehiclePoolSlotAddress = 0;
    uintptr_t g_scriptedTaskRecordsAddress = 0;
    ScriptInitFn g_scriptInit = nullptr;
    ProcessOneCommandFn g_processOneCommand = nullptr;
    FindPlayerPedFn g_findPlayerPed = nullptr;
    GetPedFn g_getPed = nullptr;
    GetPedRefFn g_getPedRef = nullptr;
    FindPlayerVehicleFn g_findPlayerVehicle = nullptr;
    GetVehicleRefFn g_getVehicleRef = nullptr;
    GetVehicleFn g_getVehicle = nullptr;
    ApplicationTickFn g_originalApplicationTick = nullptr;
    GetPedWeaponSkillFn g_getPedWeaponSkill = nullptr;
    GetPedTypeAcquaintancesFn g_getPedTypeAcquaintances = nullptr;
    SetPedTypeAsAcquaintanceFn g_setPedTypeAsAcquaintance = nullptr;
    ClearPedTypeAsAcquaintanceFn g_clearPedTypeAsAcquaintance = nullptr;
    PedTypeSaveFn g_originalPedTypeSave = nullptr;
    bool g_pedTypeSaveHookInstalled = false;
    GetPedWeaponSkillFn g_originalGetPedWeaponSkill = nullptr;
    PedSayScriptFn g_pedSayScript = nullptr;
    PedSayContextFn g_pedSayContext = nullptr;
    PedGetTalkingFn g_pedGetTalking = nullptr;
    PedSpeechInitialiseFn g_pedSpeechInitialise = nullptr;
    PedSpeechStopFn g_pedSpeechStop = nullptr;
    PedSetDefaultDecisionMakerFn g_pedSetDefaultDecisionMaker = nullptr;
    bool g_coltCopWeaponSkillHookInstalled = false;
    bool g_coltCopSkillUseLogged = false;
    bool g_colt45AnimationLoaded = false;
    uint64_t g_lastColt45AnimationCheckMs = 0;
    void* g_lapd1SpeechPed = nullptr;
    bool g_lapd1SpeechReady = false;
    bool g_lapd1SpeechInitWarningLogged = false;
    bool g_lapd1SpeechNoVoiceWarningLogged = false;
    uint64_t g_lapd1SpeechLastInitAttemptMs = 0;
    bool g_lapd1SpeechSampleValid = false;
    Vec3 g_lapd1SpeechLastPosition{};
    uint64_t g_lapd1SpeechLastSampleMs = 0;
    uint64_t g_lapd1LastWalkVoiceMs = 0;
    uint64_t g_lapd1LastWalkVoiceAttemptMs = 0;
    uint64_t g_lapd1LastChaseVoiceMs = 0;
    uint64_t g_lapd1LastKillVoiceMs = 0;
    bool g_lapd1PendingKillVoice = false;
    std::vector<int> g_lapd1ReportedKillHandles;

    struct LAPD1RecognitionPedState
    {
        int handle = -1;
        int pedType = -1;
        uint8_t originalRelationshipMask = 0;
    };
    std::vector<LAPD1RecognitionPedState> g_lapd1RecognitionPeds;
    uint64_t g_lapd1RecognitionLastUpdateMs = 0;
    bool g_lapd1RecognitionWarningLogged = false;

    struct LAPD1GangRelationshipState
    {
        int pedType = -1;
        int originalNativeRelationship = -1;
    };
    std::vector<LAPD1GangRelationshipState> g_lapd1GangRelationships;
    bool g_lapd1GangRelationshipWarningLogged = false;

    alignas(16) RunningScript g_script{};
    jobject g_overlay = nullptr;
    jobject g_activity = nullptr;

    std::mutex g_actionMutex;
    std::mutex g_logMutex;
    FILE* g_logFile = nullptr;
    std::deque<int> g_actionQueue;
    std::vector<int> g_officers;
    std::vector<int> g_backupOfficerHandles;
    std::vector<int> g_backupRappelHandles;
    std::vector<int> g_swatKnownPedHandles;
    std::vector<int> g_backupArrivalExitIssuedHandles;
    uint64_t g_backupRappelReleaseAtMs = 0;
    uint64_t g_backupNextExitTaskAtMs = 0;
    uint64_t g_backupArrivalHandledAtMs = 0;
    uint64_t g_backupChoiceDeadlineAtMs = 0;
    Vec3 g_swatLastHeliSamplePosition{};
    uint64_t g_swatHeliLeaveStartedAtMs = 0;
    int g_swatRappellersCreated = 0;
    uint64_t g_lastSwatPoolDiagnosticMs = 0;
    bool g_swatHelicopterLeaving = false;
    bool g_swatPoliceIgnorePlayerActive = false;
    bool g_swatTeamActive = false;
    bool g_swatWantedDispatchTriggered = false;
    Vec3 g_swatHelicopterLeaveTarget{};
    int g_airSupportVehicleHandle = -1;
    int g_airSupportPilotHandle = -1;
    int g_airSupportTargetHandle = -1;
    int g_airSupportTargetVehicleHandle = -1;
    uint64_t g_airSupportLastModelRequestMs = 0;
    uint64_t g_airSupportLastOrderMs = 0;
    uint64_t g_airSupportLastDepartureOrderMs = 0;
    uint64_t g_airSupportPilotInitAtMs = 0;
    uint64_t g_airSupportLastPositionLogMs = 0;
    bool g_airSupportPending = false;
    bool g_airSupportLeaving = false;
    bool g_airSupportFlightInitialized = false;
    bool g_airSupportFollowingPlayer = false;
    Vec3 g_airSupportLeaveTarget{};
    Vec3 g_airSupportLeaveOrigin{};
    std::vector<int> g_backupPassengerSeats;
    std::vector<int> g_rideAlongPendingHandles;
    std::vector<int> g_rideAlongPendingSeats;
    std::vector<int> g_rideAlongBoardedHandles;
    // Prevent automatic passenger-entry retries from fighting GTA/SA:COOP tasks.
    std::vector<int> g_rideAlongAttemptedHandles;
    std::vector<uint64_t> g_rideAlongPendingSinceMs;
    std::vector<int> g_rideAlongExitIssuedHandles;
    std::vector<uint64_t> g_rideAlongExitIssuedAtMs;
    std::vector<int> g_guardAnimated;

    enum class BackupTransportMode
    {
        AwaitingChoice,
        PatrolCruiser,
        RideWithPlayer
    };

    enum class BackupAgency
    {
        LAPD,
        SWAT,
        FBI,
        Military
    };

    struct BackupRequest
    {
        BackupAgency agency;
        int requestedCount;
    };

    std::deque<BackupRequest> g_backupRequestQueue;
    uint64_t g_lastBackupRequestAtMs = 0;
    BackupAgency g_backupAgency = BackupAgency::LAPD;
    BackupTransportMode g_backupTransportMode = BackupTransportMode::AwaitingChoice;
    bool g_backupPatrolWanderIssued = false;

    enum class OfficerMode
    {
        Off,
        Follow,
        Patrol,
        Hold,
        Guard,
        Investigate,
        Pursuit,
        Protect,
        Arrest
    };

    OfficerMode g_mode = OfficerMode::Off;
    bool g_enabled = false;
    bool g_neverWantedApplied = false;
    void* g_lapd1LoadoutPed = nullptr;
    int g_lapd1LoadoutHandle = -1;
    bool g_lapd1LoadoutWarningLogged = false;
    int g_pendingBackup = 0;
    int g_backupVoiceSlot = -1;
    int g_backupVoicePhase = 0; // 0 idle, 1 waiting for load, 2 playing
    uint64_t g_backupVoiceRequestedAtMs = 0;
    uint64_t g_backupVoiceLoadAtMs = 0;
    uint64_t g_backupVoicePlayAtMs = 0;
    int g_backupVehicleHandle = -1;
    int g_backupDriverHandle = -1;
    int g_backupVehicleModel = 0;
    int g_backupPedModel = kLAPD1Model;
    bool g_backupIsHelicopter = false;
    bool g_swatDeploymentPending = false;
    int g_backupRequestedCount = 0;
    Vec3 g_backupArrivalNode{};
    bool g_backupArrivalNodeValid = false;
    Vec3 g_backupLastDriveTarget{};
    bool g_backupDriveTaskIssued = false;
    uint64_t g_lastBackupModelRequestMs = 0;
    uint64_t g_lastBackupOrderMs = 0;
    uint64_t g_backupSpawnedAtMs = 0;
    uint64_t g_lastBackupEntryRetryMs = 0;
    uint64_t g_lastRideAlongOrderMs = 0;
    uint64_t g_rideAlongNextExitTaskAtMs = 0;
    int g_rideAlongVehicleHandle = -1;
    bool g_rideAlongPlayerExited = false;
    uint64_t g_rideAlongNotDrivingSinceMs = 0;
    std::vector<int> g_followFootstepsIssuedHandles;
    std::vector<int> g_protectTaskIssuedHandles;
    uint64_t g_lastWantedProtectionMs = 0;
    bool g_backupArrivalHandled = false;
    int g_suspectHandle = -1;
    uint64_t g_lastTickMs = 0;
    uint64_t g_lastTaskRecordDiagnosticMs = 0;
    uint64_t g_suppressedTaskCommandCount = 0;
    uint64_t g_lastOrderMs = 0;
    uint64_t g_lastPlayerMissingMs = 0;
    uint64_t g_actionHoldUntilMs = 0;
    int g_trafficGestureIndex = 0;
    bool g_unloading = false;
    bool g_poolWarning = false;
    bool g_pendingCruiserSpawn = false;
    bool g_cruiserPoolWarning = false;
    int g_cruiserHandle = -1;
    int g_cruiserDriverHandle = -1;
    int g_cruiserTargetHandle = -1;
    bool g_cruiserSirenActive = false;
    uint64_t g_lastCruiserOrderMs = 0;
    uint64_t g_lastCruiserModelRequestMs = 0;
    std::vector<int> g_convoyPendingOfficerHandles;
    std::vector<ConvoyExitState> g_convoyExitStates;
    std::vector<ConvoyExitState> g_convoyDismountStates;
    std::vector<ConvoyCruiser> g_convoyCruisers;
    struct ConvoyRider
    {
        int officerHandle;
        int vehicleHandle;
        int seat;
        uint64_t startedAtMs;
        bool boarded;
    };
    std::vector<ConvoyRider> g_convoyRiders; // passengers in escort cars
    std::vector<int> g_convoyRetiredVehicleHandles;
    bool g_convoyModeActive = false;
    bool g_convoyForceAll = false;
    bool g_convoyPlayerDriving = false;
    bool g_convoySingleFile = false; // for one-way and narrow roads
    uint64_t g_convoyPlayerOutSinceMs = 0;
    std::vector<Vec3> g_playerTrail; // where the player has driven, newest last
    Vec3 g_playerLastSample{};
    uint64_t g_playerLastSampleMs = 0;
    float g_playerSpeed = 0.0f;
    std::vector<int> g_convoyBlockedVehicleHandles; // cars an officer failed to enter
    bool g_convoyPoolWarning = false;
    uint64_t g_convoyLastModelRequestMs = 0;
    uint64_t g_convoyNextSpawnAtMs = 0;
    uint64_t g_convoyNextHoldAtMs = 0;
    int g_convoyNextFormationSlot = 0;

    void WriteLog(const char* level, const char* format, ...);

    uint64_t NowMs()
    {
        return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    uint64_t TaskCommandFingerprint(const uint8_t* code, size_t size)
    {
        uint64_t hash = 1469598103934665603ULL;
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= code[i];
            hash *= 1099511628211ULL;
        }
        return hash;
    }

    bool IsTrackedTaskOpcode(uint16_t opcode)
    {
        switch (opcode)
        {
            case 0x05B9: // TASK_STAND_STILL
            case 0x05BF: // TASK_LOOK_AT_CHAR
            case 0x05C4: // TASK_HANDS_UP
            case 0x05C8: // TASK_LOOK_AROUND
            case 0x05CA: // TASK_ENTER_CAR_AS_PASSENGER
            case 0x05CB: // TASK_ENTER_CAR_AS_DRIVER
            case 0x05CD: // TASK_LEAVE_CAR
            case 0x05D3: // TASK_GO_TO_COORD_ANY_MEANS / on-foot coordinate task
            case 0x05D9: // TASK_GOTO_CHAR_ON_FOOT
            case 0x05DE: // TASK_WANDER_STANDARD
            case 0x05E2: // TASK_KILL_CHAR_ON_FOOT
            case 0x0633: // TASK_LEAVE_ANY_CAR
            case 0x0687:
                return true;
            default:
                return false;
        }
    }

    uint64_t TaskCommandMinimumInterval(uint16_t opcode)
    {
        switch (opcode)
        {
            case 0x05B9: return 3000;
            case 0x05BF: return 2500;
            case 0x05C4: return 12000;
            case 0x05C8: return 10000;
            case 0x05CA: return 12000;
            case 0x05CB: return 10000;
            case 0x05CD: return 3000;
            case 0x05D3: return 2200;
            case 0x05D9: return 2500;
            case 0x05DE: return 15000;
            case 0x05E2: return 8000;
            case 0x0633: return 3000;
            case 0x0687: return 3000;
            default: return 0;
        }
    }

    bool HasActiveTaskRecord(uint16_t opcode, void* ped)
    {
        if (!g_scriptedTaskRecordsAddress || !ped)
            return false;

        const uint8_t* records = reinterpret_cast<const uint8_t*>(g_scriptedTaskRecordsAddress);
        for (int i = 0; i < 128; ++i)
        {
            const uint8_t* record = records + i * 0x28;
            int32_t recordOpcode = 0;
            void* recordPed = nullptr;
            std::memcpy(&recordOpcode, record, sizeof(recordOpcode));
            std::memcpy(&recordPed, record + 0x18, sizeof(recordPed));
            if ((recordOpcode & 0xFFFF) == opcode && recordPed == ped)
                return true;
        }
        return false;
    }

    bool ShouldSuppressDuplicateTaskCommand(uint16_t opcode, const uint8_t* code, size_t size, uint64_t now)
    {
        if (!IsTrackedTaskOpcode(opcode) || size < 7 || code[2] != 0x01 ||
            !g_scriptedTaskRecordsAddress || !g_getPed)
            return false;

        int32_t pedHandle = -1;
        std::memcpy(&pedHandle, code + 3, sizeof(pedHandle));
        if (pedHandle < 0)
            return false;
        void* ped = g_getPed(pedHandle);
        if (!ped || !HasActiveTaskRecord(opcode, ped))
            return false;

        const uint64_t fingerprint = TaskCommandFingerprint(code, size);
        auto stamp = std::find_if(g_taskCommandStamps.begin(), g_taskCommandStamps.end(),
            [pedHandle, opcode](const TaskCommandStamp& item) {
                return item.pedHandle == pedHandle && item.opcode == opcode;
            });
        if (stamp == g_taskCommandStamps.end())
            return false;

        const uint64_t minimumInterval = TaskCommandMinimumInterval(opcode);
        const bool sameCommand = stamp->fingerprint == fingerprint;
        if (policeai::ShouldSuppressTaskRecordCommand(
            true, true, sameCommand, now, stamp->issuedAtMs, minimumInterval))
        {
            ++g_suppressedTaskCommandCount;
            return true;
        }
        return false;
    }

    void RememberTaskCommand(uint16_t opcode, const uint8_t* code, size_t size, uint64_t now)
    {
        if (!IsTrackedTaskOpcode(opcode) || size < 7 || code[2] != 0x01)
            return;
        int32_t pedHandle = -1;
        std::memcpy(&pedHandle, code + 3, sizeof(pedHandle));
        if (pedHandle < 0)
            return;
        const uint64_t fingerprint = TaskCommandFingerprint(code, size);
        auto stamp = std::find_if(g_taskCommandStamps.begin(), g_taskCommandStamps.end(),
            [pedHandle, opcode](const TaskCommandStamp& item) {
                return item.pedHandle == pedHandle && item.opcode == opcode;
            });
        if (stamp == g_taskCommandStamps.end())
        {
            if (g_taskCommandStamps.size() >= 256)
                g_taskCommandStamps.erase(g_taskCommandStamps.begin(), g_taskCommandStamps.begin() + 64);
            g_taskCommandStamps.push_back({pedHandle, opcode, fingerprint, now});
        }
        else
        {
            stamp->fingerprint = fingerprint;
            stamp->issuedAtMs = now;
        }
    }

    void UpdateTaskRecordDiagnostics(uint64_t now)
    {
        if (!g_scriptedTaskRecordsAddress ||
            (g_lastTaskRecordDiagnosticMs && now - g_lastTaskRecordDiagnosticMs < 10000))
            return;

        g_lastTaskRecordDiagnosticMs = now;
        const uint8_t* records = reinterpret_cast<const uint8_t*>(g_scriptedTaskRecordsAddress);
        int total = 0;
        int policeAI = 0;
        for (int i = 0; i < 128; ++i)
        {
            const uint8_t* record = records + i * 0x28;
            void* recordPed = nullptr;
            std::memcpy(&recordPed, record + 0x18, sizeof(recordPed));
            if (!recordPed)
                continue;
            ++total;
            bool managed = false;
            for (int handle : g_officers)
                if (g_getPed && g_getPed(handle) == recordPed) { managed = true; break; }
            if (!managed)
                for (int handle : g_backupOfficerHandles)
                    if (g_getPed && g_getPed(handle) == recordPed) { managed = true; break; }
            if (!managed && g_backupDriverHandle >= 0 && g_getPed &&
                g_getPed(g_backupDriverHandle) == recordPed)
                managed = true;
            if (managed)
                ++policeAI;
        }
        const char* level = total >= 96 ? "WARN" : "INFO";
        WriteLog(level, "SA:COOP scripted task-record usage. occupied=%d/128 police_ai=%d duplicate_task_commands_suppressed=%llu.",
            total, policeAI, (unsigned long long)g_suppressedTaskCommandCount);
        g_suppressedTaskCommandCount = 0;
    }

    void WriteLog(const char* level, const char* format, ...)
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        if (!g_logFile)
            return;

        const std::time_t now = std::time(nullptr);
        std::tm localTime{};
        localtime_r(&now, &localTime);
        char timestamp[32] = {};
        std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &localTime);
        std::fprintf(g_logFile, "%s [%s] ", timestamp, level ? level : "INFO");

        va_list args;
        va_start(args, format);
        std::vfprintf(g_logFile, format, args);
        va_end(args);

        std::fputc('\n', g_logFile);
        std::fflush(g_logFile);
    }

    void InitLogFile()
    {
        {
            std::lock_guard<std::mutex> lock(g_logMutex);
            if (!g_logFile)
            {
                g_logFile = std::fopen("/storage/emulated/0/Download/policeai.log", "w");
                if (!g_logFile)
                    g_logFile = std::fopen("/sdcard/Download/policeai.log", "w");
            }
        }
        WriteLog("INFO", "============================================================");
        WriteLog("INFO", "Police AI %s session started. Build=policeai-0.9.38-20261222. Target=GTA SA Android %s. Log file reset for this session.", "0.9.38", kGameVersion);
        WriteLog("INFO", "============================================================");
        if (!g_logFile && logger)
            logger->Print(LogP_Warn, "Police AI 0.9.38 could not open Download/policeai.log. File logging is unavailable. Check Android storage access.");
    }

    void CloseLogFile()
    {
        WriteLog("INFO", "===== Police AI session ended =====");
        std::lock_guard<std::mutex> lock(g_logMutex);
        if (g_logFile)
        {
            std::fclose(g_logFile);
            g_logFile = nullptr;
        }
    }

    template <typename T>
    T Resolve(const char* symbol)
    {
        return reinterpret_cast<T>(aml->GetSym(g_gameBase, symbol));
    }

    class ScriptCommand
    {
    public:
        explicit ScriptCommand(uint16_t opcode)
        {
            Put(&opcode, sizeof(opcode));
        }

        ScriptCommand& I(int32_t value)
        {
            const uint8_t type = 0x01;
            Put(&type, 1);
            Put(&value, sizeof(value));
            return *this;
        }

        ScriptCommand& F(float value)
        {
            const uint8_t type = 0x06;
            Put(&type, 1);
            Put(&value, sizeof(value));
            return *this;
        }

        ScriptCommand& S(const char* value)
        {
            if (!value)
            {
                m_overflow = true;
                return *this;
            }
            const size_t length = std::min<size_t>(std::strlen(value), 23);
            const uint8_t type[2] = {0x0E, (uint8_t)length};            Put(type, sizeof(type));            Put(value, length);            return *this;
        }

        ScriptCommand& Out(int32_t* value)
        {
            if (m_outputCount >= 8)
            {
                m_overflow = true;
                return *this;
            }
            const uint8_t type = 0x03;
            const uint16_t index = (uint16_t)m_outputCount;
            Put(&type, 1);
            Put(&index, sizeof(index));
            m_outputs[m_outputCount++] = value;
            return *this;
        }

        bool Run()
        {
            if (m_overflow || !g_scriptInit || !g_processOneCommand)
                return false;

            uint16_t opcode = 0;
            if (m_size >= sizeof(opcode))
                std::memcpy(&opcode, m_code, sizeof(opcode));
            const uint64_t now = NowMs();
            if (ShouldSuppressDuplicateTaskCommand(opcode, m_code, m_size, now))
                return true;

            std::memset(&g_script, 0, sizeof(g_script));
            g_scriptInit(&g_script);
            std::memcpy(g_script.name, "policeai", 8);
            g_script.baseIP = m_code;
            g_script.currentIP = m_code;
            g_script.isMission = 0;
            g_processOneCommand(&g_script);
            RememberTaskCommand(opcode, m_code, m_size, now);

            for (int i = 0; i < m_outputCount; ++i)
            {
                if (m_outputs[i])
                    *m_outputs[i] = g_script.locals[i];
            }
            return g_script.condResult != 0;
        }

    private:
        void Put(const void* data, size_t size)
        {
            if (m_size + size > sizeof(m_code))
            {
                m_overflow = true;
                return;
            }
            std::memcpy(m_code + m_size, data, size);
            m_size += size;
        }

        uint8_t m_code[128]{};
        size_t m_size = 0;
        int m_outputCount = 0;
        int32_t* m_outputs[8]{};
        bool m_overflow = false;
    };

    void GrantBackupAgencyLoadout(int pedHandle, BackupAgency agency)
    {
        if (pedHandle < 0)
            return;
        if (agency == BackupAgency::LAPD)
        {
            ScriptCommand(0x01B2).I(pedHandle).I(3).I(999999).Run();
            ScriptCommand(0x01B2).I(pedHandle).I(22).I(999999).Run();
        }
        else if (agency == BackupAgency::SWAT)
        {
            ScriptCommand(0x01B2).I(pedHandle).I(kMicroSmgWeaponType).I(1000).Run();
        }
        else if (agency == BackupAgency::Military)
        {
            ScriptCommand(0x01B2).I(pedHandle).I(kM4WeaponType).I(999999).Run();
        }
        else
        {
            ScriptCommand(0x01B2).I(pedHandle).I(29).I(999999).Run();
        }
    }

    int GetBackupCombatWeapon(BackupAgency agency)
    {
        switch (agency)
        {
            case BackupAgency::SWAT: return kMicroSmgWeaponType;
            case BackupAgency::FBI: return 29; // MP5
            case BackupAgency::Military: return kM4WeaponType;
            case BackupAgency::LAPD: return kColt45WeaponType;
            default: return kColt45WeaponType;
        }
    }

    void ApplyBackupCombatProfile(int pedHandle, BackupAgency agency)
    {
        if (pedHandle < 0)
            return;
        void* ped = g_getPed ? g_getPed(pedHandle) : nullptr;
        if (!ped || *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f)
            return;

        // Native GTA SA SCM fields consumed directly by the weapon tasks:
        // 02E2 = SET_CHAR_ACCURACY, 07DD = SET_CHAR_SHOOT_RATE,
        // 081A = SET_CHAR_WEAPON_SKILL (0 poor, 1 standard, 2 pro, 3 cop).
        ScriptCommand(0x02E2).I(pedHandle).I(100).Run();
        ScriptCommand(0x07DD).I(pedHandle).I(100).Run();
        // LAPD officers use GTA's dedicated COP Colt .45 skill (3), not PRO
        // Hitman skill (2), which enables dual wielding. The COP skill uses
        // the native single-pistol police animation. Accuracy and fire rate
        // remain at 100. FBI and SWAT retain PRO skill for automatic weapons.
        const int weaponSkill = agency == BackupAgency::LAPD ? kColt45CopWeaponSkill : 2;
        ScriptCommand(0x081A).I(pedHandle).I(weaponSkill).Run();

        // Restore the game's standard event/decision response so managed
        // mission peds can perceive and react to nearby world events.
        if (g_pedSetDefaultDecisionMaker)
            g_pedSetDefaultDecisionMaker(ped);

        const int combatWeapon = GetBackupCombatWeapon(agency);
        ScriptCommand(0x01B9).I(pedHandle).I(combatWeapon).Run();
        WriteLog("INFO", "Applied elite backup combat profile. ped=%d agency=%d accuracy=100 shoot_rate=100 weapon_skill=%s weapon=%d default_decision_maker=%d.",
            pedHandle, (int)agency, weaponSkill == kColt45CopWeaponSkill ? "COP_SINGLE_WIELD" : "PRO", combatWeapon,
            g_pedSetDefaultDecisionMaker ? 1 : 0);
    }

    void Toast(const char* message)
    {
        if (aml && message)
            aml->ShowToast(false, "%s", message);
    }

#if defined(__aarch64__) || defined(AML64)
    struct BuildIdSearch
    {
        uintptr_t expectedBase;
        bool foundLibrary = false;
        bool matched = false;
    };

    int FindBuildId(struct dl_phdr_info* info, size_t, void* opaque)
    {
        BuildIdSearch* search = static_cast<BuildIdSearch*>(opaque);
        if (!info || !info->dlpi_name || !std::strstr(info->dlpi_name, "libGame.so"))
            return 0;

        if (search->expectedBase && (uintptr_t)info->dlpi_addr != search->expectedBase)
            return 0;

        search->foundLibrary = true;
        static const uint8_t expected[] = {
            0x84, 0xA3, 0xAF, 0x6E, 0x60, 0x20, 0x3E, 0xFE, 0x45, 0xDC,
            0x9F, 0x06, 0xB7, 0x7C, 0xE5, 0xCA, 0x9E, 0x9D, 0xAC, 0xC9
        };

        for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i)
        {
            const ElfW(Phdr)& ph = info->dlpi_phdr[i];
            if (ph.p_type != PT_NOTE || ph.p_memsz < sizeof(ElfW(Nhdr)))
                continue;

            const uint8_t* cursor = reinterpret_cast<const uint8_t*>(info->dlpi_addr + ph.p_vaddr);
            size_t remaining = (size_t)ph.p_memsz;

            while (remaining >= sizeof(ElfW(Nhdr)))
            {
                const ElfW(Nhdr)* note = reinterpret_cast<const ElfW(Nhdr)*>(cursor);
                cursor += sizeof(ElfW(Nhdr));
                remaining -= sizeof(ElfW(Nhdr));

                const size_t nameSize = (note->n_namesz + 3u) & ~3u;
                const size_t descSize = (note->n_descsz + 3u) & ~3u;
                if (nameSize + descSize > remaining)
                    break;

                const uint8_t* name = cursor;
                const uint8_t* desc = cursor + nameSize;
                if (note->n_type == NT_GNU_BUILD_ID &&
                    note->n_namesz >= 3 &&
                    std::memcmp(name, "GNU", 3) == 0 &&
                    note->n_descsz == sizeof(expected))
                {
                    search->matched = std::memcmp(desc, expected, sizeof(expected)) == 0;
                    return 1;
                }

                cursor += nameSize + descSize;
                remaining -= nameSize + descSize;
            }
        }
        return 1;
    }
#endif

    bool VerifyExactGameBuild()
    {
#if defined(__aarch64__) || defined(AML64)
        BuildIdSearch search{};
        search.expectedBase = g_gameBase;
        dl_iterate_phdr(FindBuildId, &search);
        if (!search.foundLibrary)
        {
            logger->Error("Could not inspect the loaded libGame.so ELF build ID.");
            return false;
        }
        if (!search.matched)
        {
            logger->Error("libGame.so build ID does not match the verified GTA SA 2.11.311 ARM64 reference.");
            return false;
        }
        return true;
#else
        logger->Error("Police AI gameplay is disabled on ARMv7 because only the exact ARM64 game build is verified.");
        return false;
#endif
    }

    Vec3 PedPosition(void* ped)
    {
        Vec3 result{};
        if (!ped)
            return result;

        uint8_t* matrix = *reinterpret_cast<uint8_t**>((uint8_t*)ped + kPedMatrix);
        if (matrix)
            result = *reinterpret_cast<Vec3*>(matrix + 0x30);
        else
            result = *reinterpret_cast<Vec3*>((uint8_t*)ped + kPedPlacement);
        return result;
    }

    float DistanceSquared(const Vec3& a, const Vec3& b)
    {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz;
    }

    bool IsOfficerHandle(int handle)
    {
        for (int officer : g_officers)
            if (officer == handle)
                return true;
        return false;
    }

    int VehiclePoolFreeSlots()
    {
        if (!g_vehiclePoolSlotAddress)
            return 0;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
            return 0;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return 0;

        int used = 0;
        for (int i = 0; i < size; ++i)
            if (map[i] >= 0)
                ++used;
        return size - used;
    }

    bool VehiclePoolHasRoom()
    {
        return VehiclePoolFreeSlots() > 4;
    }

    int PedPoolFreeSlots()
    {
        if (!g_pedPoolSlotAddress)
            return 0;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return 0;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return 0;

        int used = 0;
        for (int i = 0; i < size; ++i)
            if (map[i] >= 0)
                ++used;
        return size - used;
    }

    bool PedPoolHasRoom()
    {
        return PedPoolFreeSlots() > kPedPoolKeepFree;
    }

    void CaptureExistingSwatPedHandles()
    {
        g_swatKnownPedHandles.clear();
        if (!g_pedPoolSlotAddress || !g_getPed || !g_getPedRef)
            return;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return;

        for (int32_t index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            // CPools::GetPed requires the complete generation-encoded handle,
            // not the pool slot index. Passing index alone silently misses most
            // live peds and caused every native SWAT rappeller to go untracked.
            const int pedHandle = (index << 8) | (uint8_t)map[index];
            void* ped = g_getPed(pedHandle);
            if (!ped || *(int16_t*)((uint8_t*)ped + kPedModel) != 285)
                continue;
            const int handle = g_getPedRef(ped);
            if (handle >= 0)
                g_swatKnownPedHandles.push_back(handle);
        }
        WriteLog("INFO", "Captured %zu pre-existing SWAT-model pedestrians before native helicopter deployment.",
            g_swatKnownPedHandles.size());
    }

    void TrackNativeSwatRappellers(const Vec3& helicopterPosition, uint64_t now)
    {
        if (!g_pedPoolSlotAddress || !g_getPed || !g_getPedRef)
            return;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return;

        int liveSwatModelPeds = 0;
        for (int32_t index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            // CPools::GetPed requires the complete generation-encoded handle,
            // not the pool slot index. Passing index alone silently misses most
            // live peds and caused every native SWAT rappeller to go untracked.
            const int pedHandle = (index << 8) | (uint8_t)map[index];
            void* ped = g_getPed(pedHandle);
            if (!ped || *(int16_t*)((uint8_t*)ped + kPedModel) != 285)
                continue;
            ++liveSwatModelPeds;

            const int handle = g_getPedRef(ped);
            if (handle < 0 || handle == g_backupDriverHandle ||
                std::find(g_swatKnownPedHandles.begin(), g_swatKnownPedHandles.end(), handle) != g_swatKnownPedHandles.end())
                continue;

            // The native rope task can move a newly-created officer more than
            // 25m from the aircraft between two 120ms updates. The pre-dispatch
            // pool snapshot is the reliable discriminator, so track every new
            // SWAT-model ped while this one helicopter deployment is active.
            // Do not discard a real rappeller merely because it has descended
            // quickly or the helicopter has already started moving away.
            const Vec3 pedPosition = PedPosition(ped);

            // Do not issue weapon or animation tasks while the native rope
            // task is active. In particular, 0A1A (TASK_PLAY_ANIM) installs a
            // new pedestrian task and can replace CTaskComplexUseSwatRope,
            // cancelling the helicopter-attached descent. CHeli::SendDownSwat
            // already blends the original ANIM_STD_ABSEIL association itself.
            // Loadout selection is deliberately deferred until the officer is
            // confirmed on the ground in UpdateBackupVehicle.
            WriteLog("INFO", "Preserving native CTaskComplexUseSwatRope and ANIM_STD_ABSEIL during descent. officer=%d.",
                handle);

            g_swatKnownPedHandles.push_back(handle);
            g_backupRappelHandles.push_back(handle);
            ++g_swatRappellersCreated;
            g_backupRappelReleaseAtMs = now + 1500;
            g_swatTeamActive = true;
            g_backupArrivalHandled = g_swatRappellersCreated >= g_backupRequestedCount;
            g_backupArrivalHandledAtMs = g_backupArrivalHandled ? now : 0;

            WriteLog("INFO", "Tracked original native CHeli::SendDownSwat officer. ped=%d index=%d position=(%.2f, %.2f, %.2f) deployed=%d/%d.",
                handle, g_swatRappellersCreated, pedPosition.x, pedPosition.y, pedPosition.z,
                g_swatRappellersCreated, g_backupRequestedCount);
        }
        if (now - g_lastSwatPoolDiagnosticMs >= 10000)
        {
            g_lastSwatPoolDiagnosticMs = now;
            WriteLog("INFO", "SWAT ped-pool scan: live_model285=%d newly_tracked=%d requested=%d.",
                liveSwatModelPeds, g_swatRappellersCreated, g_backupRequestedCount);
        }
    }

    bool IsInVehicle(void* ped);

    void* GetSuspectByHandle(int handle)
    {
        if (handle < 0 || !g_getPed)
            return nullptr;
        void* ped = g_getPed(handle);
        if (!ped || (int16_t)*(int16_t*)((uint8_t*)ped + kPedModel) < 0)
            return nullptr;
        if (*(float*)((uint8_t*)ped + kPedHealth) <= 0.0f || IsInVehicle(ped))
            return nullptr;
        if (*(int32_t*)((uint8_t*)ped + kPedType) != kCriminalPedType)
            return nullptr;
        return ped;
    }

    void* GetAttackerByHandle(int handle, void* player)
    {
        if (handle < 0 || !player || !g_getPed)
            return nullptr;
        void* ped = g_getPed(handle);
        if (!ped || ped == player ||
            *(int16_t*)((uint8_t*)ped + kPedModel) < 0 ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
            IsInVehicle(ped) ||
            *(int8_t*)((uint8_t*)ped + kPedArea) != *(int8_t*)((uint8_t*)player + kPedArea))
            return nullptr;
        const int type = *(int32_t*)((uint8_t*)ped + kPedType);
        if (type <= 1 || type == kCopPedType || IsOfficerHandle(handle))
            return nullptr;
        return ped;
    }

    int FindNearestCriminal(void* player, float maxDistance)
    {
        if (!player || !g_getPed)
            return -1;

        if (!g_pedPoolSlotAddress)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return -1;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        float bestDistance = maxDistance * maxDistance;
        int bestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;

            const int handle = (i << 8) | (uint8_t)map[i];
            if (IsOfficerHandle(handle))
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player)
                continue;
            if (*(int32_t*)((uint8_t*)ped + kPedType) != kCriminalPedType)
                continue;
            if (*(float*)((uint8_t*)ped + kPedHealth) <= 0.0f || IsInVehicle(ped))
                continue;
            if (*(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;

            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestHandle = handle;
            }
        }
        return bestHandle;
    }

    int FindNearestPoliceVoiceSuspect(void* player, float maxDistance)
    {
        if (!player || !g_getPed || !g_pedPoolSlotAddress)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return -1;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        const float maxDistanceSquared = maxDistance * maxDistance;
        float bestDistance = maxDistanceSquared;
        int bestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;

            const int handle = (i << 8) | (uint8_t)map[i];
            if (IsOfficerHandle(handle))
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                IsInVehicle(ped) ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;

            const int type = *(int32_t*)((uint8_t*)ped + kPedType);
            if (type != kCriminalPedType &&
                (type < kFirstGangPedType || type > kLastGangPedType))
                continue;

            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestHandle = handle;
            }
        }
        return bestHandle;
    }

    int FindNearestAttacker(void* victim, float maxDistance)
    {
        if (!victim || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress) return -1;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool) return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0) return -1;
        const int victimHandle = g_getPedRef(victim);
        if (victimHandle < 0) return -1;
        const Vec3 origin = PedPosition(victim);
        const int8_t area = *(int8_t*)((uint8_t*)victim + kPedArea);
        float bestDistance = maxDistance * maxDistance;
        int bestHandle = -1;
        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0) continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (handle == victimHandle || IsOfficerHandle(handle)) continue;
            void* ped = g_getPed(handle);
            if (!ped || *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                IsInVehicle(ped) || *(int8_t*)((uint8_t*)ped + kPedArea) != area) continue;
            const int pedType = *(int32_t*)((uint8_t*)ped + kPedType);
            if (pedType <= 1 || pedType == kCopPedType) continue;
            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance >= bestDistance) continue;
            const bool damagedVictim = ScriptCommand(0x051A).I(victimHandle).I(handle).Run();
            if (!policeai::ShouldRetaliateToPed(damagedVictim, handle == victimHandle, IsOfficerHandle(handle)))
                continue;
            bestDistance = distance;
            bestHandle = handle;
        }
        return bestHandle;
    }

    bool IsInVehicle(void* ped);

    void* GetVehicleSuspectByHandle(int handle, void* player)
    {
        if (handle < 0 || !player || !g_getPed)
            return nullptr;
        void* ped = g_getPed(handle);
        if (!ped || ped == player ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
            *(int32_t*)((uint8_t*)ped + kPedType) != kCriminalPedType ||
            !IsInVehicle(ped) ||
            *(int8_t*)((uint8_t*)ped + kPedArea) != *(int8_t*)((uint8_t*)player + kPedArea))
            return nullptr;

        void* playerVehicle = IsInVehicle(player)
            ? *reinterpret_cast<void**>((uint8_t*)player + kPedVehicle) : nullptr;
        void* suspectVehicle = *reinterpret_cast<void**>((uint8_t*)ped + kPedVehicle);
        if (playerVehicle && suspectVehicle == playerVehicle)
            return nullptr;
        return ped;
    }

    int FindNearestVehicleCriminal(void* player, float maxDistance)
    {
        if (!player || !g_getPed || !g_pedPoolSlotAddress)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return -1;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        void* playerVehicle = IsInVehicle(player)
            ? *reinterpret_cast<void**>((uint8_t*)player + kPedVehicle) : nullptr;
        float bestDistance = maxDistance * maxDistance;
        int bestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (IsOfficerHandle(handle))
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player ||
                *(int32_t*)((uint8_t*)ped + kPedType) != kCriminalPedType ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                !IsInVehicle(ped) ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;

            void* suspectVehicle = *reinterpret_cast<void**>((uint8_t*)ped + kPedVehicle);
            if (playerVehicle && suspectVehicle == playerVehicle)
                continue;

            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestHandle = handle;
            }
        }
        return bestHandle;
    }

    void GoTo(int officer, const Vec3& target, int movement = 4, int duration = 1800)
    {
        if (officer < 0 || !g_getPed)
            return;

        void* ped = g_getPed(officer);
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!ped || ped == player || IsInVehicle(ped))
            return;

        ScriptCommand(0x05D3)
            .I(officer)
            .F(target.x)
            .F(target.y)
            .F(target.z)
            .I(movement)
            .I(duration)
            .Run();
    }

    void LookAt(int officer, int target)
    {
        if (officer < 0 || target < 0 || !g_getPed)
            return;

        void* ped = g_getPed(officer);
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!ped || ped == player || !g_getPed(target))
            return;

        ScriptCommand(0x05BF).I(officer).I(target).I(2500).Run();
    }

    bool HasExternalVehicleOccupant(int vehicleHandle);
    void DeleteConvoyCruisers();
    void CleanupRetiredConvoyVehicles();
    void DismissAirSupportBackup(void* player, uint64_t now);
    void UpdateAirSupport(void* player, uint64_t now);
    void QueueConvoyOfficer(int handle);

    void DeleteOfficers()
    {
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (g_airSupportPending || g_airSupportVehicleHandle >= 0)
            DismissAirSupportBackup(player, NowMs());
        DeleteConvoyCruisers();
        g_backupRequestQueue.clear();
        g_lastBackupRequestAtMs = 0;
        g_swatTeamActive = false;
        if (g_swatPoliceIgnorePlayerActive)
        {
            ScriptCommand(0x01F7).I(0).I(0).Run();
            g_swatPoliceIgnorePlayerActive = false;
        }
        const bool preserveBackupVehicle =
            g_backupVehicleHandle >= 0 && HasExternalVehicleOccupant(g_backupVehicleHandle);
        for (int handle : g_officers)
        {
            void* ped = g_getPed ? g_getPed(handle) : nullptr;
            void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
            if (ped && ped != player)
                ScriptCommand(0x009B).I(handle).Run();
        }
        g_officers.clear();
        g_backupOfficerHandles.clear();
        for (int handle : g_backupRappelHandles)
        {
            void* ped = g_getPed ? g_getPed(handle) : nullptr;
            void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
            if (ped && ped != player)
                ScriptCommand(0x009B).I(handle).Run();
        }
        g_backupRappelHandles.clear();
        g_backupArrivalExitIssuedHandles.clear();
        g_backupRappelReleaseAtMs = 0;
        g_backupNextExitTaskAtMs = 0;
        g_backupArrivalHandledAtMs = 0;
        g_swatHeliLeaveStartedAtMs = 0;
        g_swatRappellersCreated = 0;
        g_lastSwatPoolDiagnosticMs = 0;
        g_swatHelicopterLeaving = false;
        if (g_backupVehicleHandle >= 0 && g_getVehicle && g_getVehicle(g_backupVehicleHandle))
        {
            if (preserveBackupVehicle)
            {
                if (!g_backupIsHelicopter)
                    ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run();
                WriteLog("INFO", "Preserving occupied backup vehicle during STOP AI. vehicle=%d.", g_backupVehicleHandle);
            }
            else
            {
                ScriptCommand(0x00A6).I(g_backupVehicleHandle).Run();
            }
        }
        g_backupVehicleHandle = -1;
        g_backupDriverHandle = -1;
        g_backupVehicleModel = 0;
        g_backupPedModel = kLAPD1Model;
        g_backupIsHelicopter = false;
        g_backupAgency = BackupAgency::LAPD;
        g_backupRequestedCount = 0;
        g_lastBackupModelRequestMs = 0;
        g_lastBackupOrderMs = 0;
        g_backupSpawnedAtMs = 0;
        g_backupArrivalHandled = false;
        g_backupTransportMode = BackupTransportMode::AwaitingChoice;
        g_backupChoiceDeadlineAtMs = 0;
        g_backupPatrolWanderIssued = false;
        g_backupArrivalExitIssuedHandles.clear();
        g_backupNextExitTaskAtMs = 0;
        g_backupArrivalHandledAtMs = 0;
        g_swatHeliLeaveStartedAtMs = 0;
        g_swatRappellersCreated = 0;
        g_lastSwatPoolDiagnosticMs = 0;
        g_swatHelicopterLeaving = false;
        g_rideAlongExitIssuedHandles.clear();
                    g_rideAlongExitIssuedAtMs.clear();
        g_rideAlongPendingHandles.clear();
        g_rideAlongPendingSeats.clear();
        g_rideAlongPendingSinceMs.clear();
        g_rideAlongBoardedHandles.clear();
        g_rideAlongAttemptedHandles.clear();
        g_rideAlongVehicleHandle = -1;
        g_rideAlongPlayerExited = false;
        g_rideAlongNextExitTaskAtMs = 0;
        g_followFootstepsIssuedHandles.clear();
        g_lastRideAlongOrderMs = 0;
        g_convoyPendingOfficerHandles.clear();
        g_convoyModeActive = false;
        g_convoyForceAll = false;
        g_convoyPoolWarning = false;
        g_convoyLastModelRequestMs = 0;
        g_convoyNextSpawnAtMs = 0;
        g_convoyNextHoldAtMs = 0;
        CleanupRetiredConvoyVehicles();
    }

    int CountNearbyCriminals(void* player, float maxDistance)
    {
        if (!player || !g_getPed || !g_pedPoolSlotAddress)
            return 0;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return 0;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return 0;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        const float maxDistanceSquared = maxDistance * maxDistance;
        int count = 0;
        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (IsOfficerHandle(handle))
                continue;
            void* ped = g_getPed(handle);
            if (!ped || ped == player ||
                *(int32_t*)((uint8_t*)ped + kPedType) != kCriminalPedType ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;
            if (DistanceSquared(origin, PedPosition(ped)) <= maxDistanceSquared)
                ++count;
        }
        return std::min(count, 3);
    }

    bool PlayPlayerPhoneCallAnimation(void* player);
    void RequestBackupVoiceLine(void* player);

    void RequestBackup(void* player, BackupAgency agency = BackupAgency::LAPD)
    {
        if (!player)
            return;
        const uint64_t now = NowMs();
        if (policeai::IsBackupRequestOnCooldown(now, g_lastBackupRequestAtMs))
        {
            const uint64_t elapsed = now >= g_lastBackupRequestAtMs ? now - g_lastBackupRequestAtMs : 0;
            const uint64_t remainingSeconds = (policeai::kBackupRequestCooldownMs - elapsed + 999) / 1000;
            char message[96] = {};
            std::snprintf(message, sizeof(message), "Backup request cooldown: wait %llu seconds.",
                (unsigned long long)remainingSeconds);
            Toast(message);
            return;
        }
        if (g_backupRequestQueue.size() >= 8)
        {
            Toast("Backup dispatch queue is full. Wait for a unit to respond.");
            return;
        }
        int requested = 2;
        if (agency == BackupAgency::LAPD)
        {
            const int nearbyCriminals = CountNearbyCriminals(player, 70.0f);
            if (nearbyCriminals == 2) requested = 3;
            else if (nearbyCriminals >= 3) requested = 4;
        }
        else if (agency == BackupAgency::SWAT)
            requested = 4; // SWAT ground response always requests four officers.
        else if (agency == BackupAgency::FBI)
            requested = 3;
        else
            requested = 8; // Fill the Barracks with as many soldiers as its passenger capacity allows.

        PlayPlayerPhoneCallAnimation(player);
        RequestBackupVoiceLine(player);
        g_backupRequestQueue.push_back({agency, requested});
        g_lastBackupRequestAtMs = now;
        const bool queuedBehindAnotherUnit =
            g_pendingBackup > 0 || g_backupVehicleHandle >= 0 || g_backupRequestQueue.size() > 1;
        if (queuedBehindAnotherUnit)
            Toast("Backup request accepted and queued. Another unit will respond when the current dispatch clears.");
        else if (agency == BackupAgency::SWAT)
            Toast("SWAT truck backup request accepted.");
        else if (agency == BackupAgency::FBI)
            Toast("FBI backup request accepted.");
        else
            Toast("LAPD backup request accepted.");
        WriteLog("INFO", "Backup request accepted. agency=%d requested_officers=%d queued=%d cooldown_ms=%llu.",
            (int)agency, requested, queuedBehindAnotherUnit ? 1 : 0,
            (unsigned long long)policeai::kBackupRequestCooldownMs);
    }

    void RequestAirSupport(void* player)
    {
        if (!player)
            return;
        if (g_airSupportVehicleHandle >= 0 || g_airSupportPending)
        {
            Toast(g_airSupportLeaving
                ? "Maverick is already departing. Wait until it clears the area."
                : "Maverick air support is already active.");
            return;
        }
        const uint64_t now = NowMs();
        if (policeai::IsBackupRequestOnCooldown(now, g_lastBackupRequestAtMs))
        {
            const uint64_t elapsed = now >= g_lastBackupRequestAtMs ? now - g_lastBackupRequestAtMs : 0;
            const uint64_t remainingSeconds = (policeai::kBackupRequestCooldownMs - elapsed + 999) / 1000;
            char message[96] = {};
            std::snprintf(message, sizeof(message), "Backup request cooldown: wait %llu seconds.",
                (unsigned long long)remainingSeconds);
            Toast(message);
            return;
        }
        if (*(int8_t*)((uint8_t*)player + kPedArea) != 0)
        {
            Toast("Maverick air support is available outdoors only.");
            return;
        }
        g_airSupportPending = true;
        g_airSupportLastModelRequestMs = 0;
        g_airSupportLastOrderMs = 0;
        g_airSupportTargetHandle = -1;
        g_airSupportTargetVehicleHandle = -1;
        g_lastBackupRequestAtMs = now;
        PlayPlayerPhoneCallAnimation(player);
        RequestBackupVoiceLine(player);
        Toast("Police Maverick air support requested. The helicopter is approaching.");
        WriteLog("INFO", "Maverick air support request accepted. vehicle_model=%d cooldown_ms=%llu.",
            kPoliceMaverickModel, (unsigned long long)policeai::kBackupRequestCooldownMs);
    }

    bool IsInVehicle(void* ped)
    {
        return ped && ((*reinterpret_cast<uint8_t*>((uint8_t*)ped + kPedFlags1) & 1) != 0)
            && *reinterpret_cast<void**>((uint8_t*)ped + kPedVehicle);
    }

    int GetPedVehicleHandle(int pedHandle)
    {
        if (pedHandle < 0 || !g_getPed || !g_getVehicleRef)
            return -1;

        void* ped = g_getPed(pedHandle);
        if (!IsInVehicle(ped))
            return -1;

        void* vehicle = *reinterpret_cast<void**>((uint8_t*)ped + kPedVehicle);
        return vehicle ? g_getVehicleRef(vehicle) : -1;
    }

    int GetVehicleDriverHandle(int vehicleHandle)
    {
        int driverHandle = -1;
        ScriptCommand(0x046C).I(vehicleHandle).Out(&driverHandle).Run();
        return driverHandle;
    }

    int FindNearestAirSupportTarget(void* player, float maxDistance, int& targetVehicleHandle)
    {
        targetVehicleHandle = -1;
        if (!player || !g_getPed || !g_pedPoolSlotAddress)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return -1;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
        const int playerVehicleHandle =
            playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1;
        float bestDistance = maxDistance * maxDistance;
        int bestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (IsOfficerHandle(handle))
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;

            const int pedType = *(int32_t*)((uint8_t*)ped + kPedType);
            const bool gangPed = pedType >= kFirstGangPedType && pedType <= kLastGangPedType;
            if (!gangPed && pedType != kCriminalPedType)
                continue;

            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance >= bestDistance)
                continue;

            const int candidateVehicleHandle =
                IsInVehicle(ped) ? GetPedVehicleHandle(handle) : -1;
            if (candidateVehicleHandle >= 0 &&
                (candidateVehicleHandle == playerVehicleHandle ||
                 candidateVehicleHandle == g_backupVehicleHandle ||
                 candidateVehicleHandle == g_cruiserHandle))
                continue;
            if (candidateVehicleHandle >= 0)
            {
                const int targetDriverHandle = GetVehicleDriverHandle(candidateVehicleHandle);
                void* targetDriver = targetDriverHandle >= 0 && g_getPed
                    ? g_getPed(targetDriverHandle) : nullptr;
                if (targetDriver &&
                    (*(int32_t*)((uint8_t*)targetDriver + kPedType) <= 3 ||
                     *(int32_t*)((uint8_t*)targetDriver + kPedType) == kCopPedType ||
                     IsOfficerHandle(targetDriverHandle)))
                    continue;
            }
            bool managedConvoyVehicle = false;
            if (candidateVehicleHandle >= 0)
            {
                for (const ConvoyCruiser& cruiser : g_convoyCruisers)
                {
                    if (cruiser.vehicleHandle == candidateVehicleHandle)
                    {
                        managedConvoyVehicle = true;
                        break;
                    }
                }
            }
            if (managedConvoyVehicle)
                continue;

            bestDistance = distance;
            bestHandle = handle;
            targetVehicleHandle = candidateVehicleHandle;
        }
        return bestHandle;
    }

    // Resolve the player's actual vehicle using both GTA's player-vehicle
    // helper and the vehicle pointer stored on the player ped. The action
    // handler and the recurring convoy controller must share this exact
    // resolver or the button can reject a vehicle that the update loop accepts.
    bool ResolvePlayerDrivingVehicle(void* player, int& playerHandle,
        int& vehicleHandle, int& vehicleModel, int& driverHandle, bool& isBike)
    {
        playerHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        vehicleHandle = -1;
        vehicleModel = 0;
        driverHandle = -1;
        isBike = false;
        if (!player || playerHandle < 0)
            return false;

        void* nativeVehicle = g_findPlayerVehicle
            ? g_findPlayerVehicle(-1, false) : nullptr;
        const int nativeHandle = nativeVehicle && g_getVehicleRef
            ? g_getVehicleRef(nativeVehicle) : -1;
        const int pedVehicleHandle = GetPedVehicleHandle(playerHandle);

        // Prefer the handle whose native driver query confirms the player.
        // This also avoids trusting a stale FindPlayerVehicle result after
        // vehicle transitions in SA:COOP.
        const int candidates[2] = {pedVehicleHandle, nativeHandle};
        for (int candidate : candidates)
        {
            if (candidate < 0 || (vehicleHandle >= 0 && candidate == vehicleHandle))
                continue;
            const int candidateDriver = GetVehicleDriverHandle(candidate);
            if (candidateDriver == playerHandle)
            {
                vehicleHandle = candidate;
                driverHandle = candidateDriver;
                break;
            }
        }

        // Motorcycles can report their rider through the bike opcode even if
        // the generic vehicle driver query does not expose a normal car driver.
        if (vehicleHandle < 0 && pedVehicleHandle >= 0 &&
            ScriptCommand(0x047A).I(playerHandle).Run())
        {
            vehicleHandle = pedVehicleHandle;
            driverHandle = GetVehicleDriverHandle(vehicleHandle);
            isBike = true;
        }

        if (vehicleHandle < 0)
            vehicleHandle = pedVehicleHandle >= 0 ? pedVehicleHandle : nativeHandle;
        if (vehicleHandle >= 0 && g_getVehicle && g_getVehicle(vehicleHandle))
            ScriptCommand(0x0441).I(vehicleHandle).Out(&vehicleModel).Run();

        return vehicleHandle >= 0 &&
            (driverHandle == playerHandle || isBike);
    }

    int GetVehiclePassengerCapacity(int vehicleHandle)
    {
        int capacity = 0;
        ScriptCommand(0x01EA).I(vehicleHandle).Out(&capacity).Run();
        return std::clamp(capacity, 0, 8);
    }

    bool IsVehiclePassengerSeatFree(int vehicleHandle, int seat)
    {
        return ScriptCommand(0x0431).I(vehicleHandle).I(seat).Run();
    }

    bool HasExternalVehicleOccupant(int vehicleHandle)
    {
        if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle))
            return false;
        const auto isManagedPed = [](int handle) {            return handle == g_backupDriverHandle ||
                handle == g_cruiserDriverHandle ||                std::find(g_officers.begin(), g_officers.end(), handle) != g_officers.end() ||
                std::find(g_backupOfficerHandles.begin(), g_backupOfficerHandles.end(), handle) != g_backupOfficerHandles.end() ||
                std::find(g_backupRappelHandles.begin(), g_backupRappelHandles.end(), handle) != g_backupRappelHandles.end();
        };

        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const int playerHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        if (playerHandle >= 0 && GetPedVehicleHandle(playerHandle) == vehicleHandle)
            return true;

        const int driverHandle = GetVehicleDriverHandle(vehicleHandle);
        if (driverHandle >= 0 && !isManagedPed(driverHandle) && driverHandle != g_airSupportPilotHandle)
            return true;

        const int passengerCapacity = GetVehiclePassengerCapacity(vehicleHandle);
        for (int seat = 0; seat < passengerCapacity; ++seat)
        {
            int passengerHandle = -1;
            ScriptCommand(0x0432).I(vehicleHandle).I(seat).Out(&passengerHandle).Run();
            if (passengerHandle >= 0 && !isManagedPed(passengerHandle))
                return true;
        }
        return false;
    }

    void IssueBackupArrivalExitTasks(void* car)
    {
        if (!car || g_backupVehicleHandle < 0 || NowMs() < g_backupNextExitTaskAtMs)
            return;

        const bool awaitingChoice = g_backupTransportMode == BackupTransportMode::AwaitingChoice;
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const int playerHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        const bool playerDrivingResponseVehicle = playerHandle >= 0 &&
            GetVehicleDriverHandle(g_backupVehicleHandle) == playerHandle;
        // If the player is already driving the arriving response vehicle,
        // keep its officers seated while the transport choice is pending.
        // Ride With Me can then adopt them as passengers instead of fighting
        // an already-issued TASK_LEAVE_ANY_CAR.
        const bool awaitingChoiceWithoutPlayer = awaitingChoice && !playerDrivingResponseVehicle;
        const bool ridingInResponseVehicle = playerDrivingResponseVehicle &&
            (awaitingChoice ||
             (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
              g_rideAlongVehicleHandle == g_backupVehicleHandle));
        const bool vehicleStopped = ScriptCommand(0x01C1).I(g_backupVehicleHandle).Run();
        if (!policeai::ShouldDisembarkOnArrival(
            vehicleStopped, awaitingChoiceWithoutPlayer, ridingInResponseVehicle))
            return;
        if (awaitingChoice)
        {
            g_backupTransportMode = BackupTransportMode::PatrolCruiser;
            g_backupChoiceDeadlineAtMs = 0;
            WriteLog("INFO", "Backup arrived. Defaulting immediately to officer disembarkation.");
        }
        if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
            g_rideAlongVehicleHandle == g_backupVehicleHandle)
            return;

        for (int handle : g_backupOfficerHandles)
        {
            if (handle < 0 || ScriptCommand(0x0118).I(handle).Run())
                continue;
            const int occupiedVehicleHandle = GetPedVehicleHandle(handle);
            if (occupiedVehicleHandle != g_backupVehicleHandle)
                continue;

            // Once Ride With Me has assigned an officer to the player's vehicle,
            // the backup-arrival exit scheduler must never issue another exit task
            // for that officer, even if the dispatch vehicle is still being tracked.
            if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                (occupiedVehicleHandle == g_rideAlongVehicleHandle ||
                 std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end()))
                continue;

            if (std::find(g_backupArrivalExitIssuedHandles.begin(),
                g_backupArrivalExitIssuedHandles.end(), handle) != g_backupArrivalExitIssuedHandles.end())
                continue;

            // TASK_LEAVE_ANY_CAR (SCM 0633) needs only the ped handle.
            // Avoid passing the backup vehicle handle to TASK_LEAVE_CAR here.
            WriteLog("INFO", "Issuing native TASK_LEAVE_ANY_CAR for backup officer. ped=%d vehicle=%d.",
                handle, g_backupVehicleHandle);
            ScriptCommand(0x0633).I(handle).Run();
            g_backupArrivalExitIssuedHandles.push_back(handle);
            g_backupNextExitTaskAtMs = NowMs() + 1200;
            if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                std::find(g_rideAlongExitIssuedHandles.begin(), g_rideAlongExitIssuedHandles.end(), handle) == g_rideAlongExitIssuedHandles.end())
            {
                g_rideAlongExitIssuedHandles.push_back(handle);
                g_rideAlongExitIssuedAtMs.push_back(NowMs());
            }
            WriteLog("INFO", "Native TASK_LEAVE_ANY_CAR issued for backup officer. ped=%d transport=%d.",
                handle, (int)g_backupTransportMode);
            return;
        }
    }

    void OrderRideAlong(void* player)
    {
        void* vehicle = g_findPlayerVehicle ? g_findPlayerVehicle(-1, false) : nullptr;
        if (!player || !vehicle || !g_getVehicleRef || !g_getPedRef)
        {
            Toast("Ride along requires you to be inside a vehicle.");
            return;
        }

        const int vehicleHandle = g_getVehicleRef(vehicle);
        const int playerHandle = g_getPedRef(player);
        if (vehicleHandle < 0 || playerHandle < 0)
        {
            Toast("Ride along could not identify your vehicle.");
            return;
        }

        // Use GTA's own vehicle queries instead of reading CVehicle seat fields.
        // This avoids ABI-sensitive pointer arithmetic on Android ARM64.
        if (GetVehicleDriverHandle(vehicleHandle) != playerHandle)
        {
            Toast("You must be driving. Police AI will not take the driver's seat.");
            return;
        }

        const int maxPassengers = std::min(GetVehiclePassengerCapacity(vehicleHandle), 8);
        // A car with no passenger seats still supports Ride With Me. Officers
        // who cannot board will be assigned individual escort cruisers below.

        if (g_backupPatrolWanderIssued)
        {
            Toast("The patrol cruiser has already departed. Request fresh backup to change transport.");
            return;
        }

        // Ride With Me and USE CRUISER are mutually exclusive controllers.
        // Release convoy assignments before passenger entry begins so the
        // convoy scheduler cannot issue TASK_LEAVE_ANY_CAR against new riders.
        DeleteConvoyCruisers();
        g_backupTransportMode = BackupTransportMode::RideWithPlayer;
        g_convoyModeActive = false;
        g_convoyForceAll = false;
        g_backupChoiceDeadlineAtMs = 0;
        g_rideAlongPlayerExited = false;
        g_rideAlongNextExitTaskAtMs = 0;
        g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
        g_backupPatrolWanderIssued = false;
        if (g_rideAlongVehicleHandle != vehicleHandle)
        {
            g_rideAlongVehicleHandle = vehicleHandle;
            g_rideAlongPendingHandles.clear();
            g_rideAlongPendingSeats.clear();
            g_rideAlongPendingSinceMs.clear();
            g_rideAlongBoardedHandles.clear();
            g_rideAlongAttemptedHandles.clear();
        }
        g_rideAlongNotDrivingSinceMs = 0;
        // Officers ordered out earlier must be allowed to board again.
        g_rideAlongBoardedHandles.erase(
            std::remove_if(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(),
                [vehicleHandle](int handle) { return GetPedVehicleHandle(handle) != vehicleHandle; }),
            g_rideAlongBoardedHandles.end());
        // A new explicit Ride With Me press may retry only officers that have
        // neither boarded nor got a task currently in progress.
        for (int handle : g_officers)
        {
            if (std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end() &&
                std::find(g_rideAlongPendingHandles.begin(), g_rideAlongPendingHandles.end(), handle) == g_rideAlongPendingHandles.end())
                g_rideAlongAttemptedHandles.erase(std::remove(g_rideAlongAttemptedHandles.begin(), g_rideAlongAttemptedHandles.end(), handle), g_rideAlongAttemptedHandles.end());
        }

        // If the player chose a different vehicle, let the crew leave the
        // response cruiser first. If the player is already driving that same
        // cruiser, IssueBackupArrivalExitTasks deliberately leaves them seated.
        if (g_backupArrivalHandled && g_backupVehicleHandle >= 0 &&
            vehicleHandle != g_backupVehicleHandle)
            IssueBackupArrivalExitTasks(g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr);

        bool reserved[8] = {};
        for (int seat = 0; seat < maxPassengers; ++seat)
            reserved[seat] = !IsVehiclePassengerSeatFree(vehicleHandle, seat);

        int ordered = 0;
        int exitOrdered = 0;
        int alreadySeated = 0;
        int convoyQueued = 0;
        for (int handle : g_officers)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || officer == player || ScriptCommand(0x0118).I(handle).Run())
                continue;

            const int occupiedVehicleHandle = GetPedVehicleHandle(handle);
            if (occupiedVehicleHandle >= 0)
            {
                if (occupiedVehicleHandle == vehicleHandle)
                {
                    // Arrival may already have issued TASK_LEAVE_ANY_CAR before
                    // the player selected Ride With Me. Do not mistake the
                    // still-seated ped for a completed passenger. Let the exit
                    // task finish, then the automatic scheduler can board them.
                    const bool exitAlreadyIssued = std::find(
                        g_backupArrivalExitIssuedHandles.begin(),
                        g_backupArrivalExitIssuedHandles.end(), handle) !=
                        g_backupArrivalExitIssuedHandles.end();
                    if (exitAlreadyIssued)
                    {
                        // Arrival may have started an exit task just before the
                        // player selected Ride With Me. Cancel that task while
                        // the officer is still seated in the player's vehicle.
                        ScriptCommand(0x05E1).I(handle).Run(); // TASK_CLEAR_ALL
                        g_backupArrivalExitIssuedHandles.erase(
                            std::remove(g_backupArrivalExitIssuedHandles.begin(),
                                g_backupArrivalExitIssuedHandles.end(), handle),
                            g_backupArrivalExitIssuedHandles.end());
                        auto rideExit = std::find(g_rideAlongExitIssuedHandles.begin(),
                            g_rideAlongExitIssuedHandles.end(), handle);
                        if (rideExit != g_rideAlongExitIssuedHandles.end())
                        {
                            const size_t index = (size_t)(rideExit - g_rideAlongExitIssuedHandles.begin());
                            g_rideAlongExitIssuedHandles.erase(rideExit);
                            if (index < g_rideAlongExitIssuedAtMs.size())
                                g_rideAlongExitIssuedAtMs.erase(g_rideAlongExitIssuedAtMs.begin() + index);
                        }
                        WriteLog("INFO", "Cancelled premature backup-arrival exit task. Officer retained as Ride With Me passenger. officer=%d vehicle=%d.",
                            handle, vehicleHandle);
                    }
                    if (std::find(g_rideAlongBoardedHandles.begin(),
                        g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end())
                    {
                        g_rideAlongBoardedHandles.push_back(handle);
                        ++alreadySeated;
                    }
                    continue;
                }

                // Ground backup vehicle exits are owned exclusively by
                // IssueBackupArrivalExitTasks(). Do not issue TASK_LEAVE_CAR
                // here because this runs on the 2.5-second ride-along poll and
                // would bypass the staggered TASK_LEAVE_ANY_CAR sequence.
                if (g_backupArrivalHandled && g_backupVehicleHandle >= 0 &&
                    occupiedVehicleHandle == g_backupVehicleHandle)
                {
                    ++exitOrdered;
                    continue;
                }
                continue;
            }

            if (std::find(g_rideAlongPendingHandles.begin(),
                g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end() ||
                std::find(g_rideAlongBoardedHandles.begin(),
                g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end())
                continue;

            bool assignedPassengerSeat = false;
            for (int seat = 0; seat < maxPassengers; ++seat)
            {
                if (reserved[seat] || !IsVehiclePassengerSeatFree(vehicleHandle, seat))
                    continue;

                const uint64_t taskIssuedAtMs = NowMs();
                WriteLog("INFO", "RIDE-ALONG entry task issued. officer=%d vehicle=%d seat=%d issued_at_ms=%llu source=button.",
                    handle, vehicleHandle, seat, (unsigned long long)taskIssuedAtMs);
                ScriptCommand(0x05CA)
                    .I(handle).I(vehicleHandle).I(policeai::kRideAlongTaskTimeoutMs).I(seat).Run();
                reserved[seat] = true;
                g_rideAlongPendingHandles.push_back(handle);
                g_rideAlongPendingSeats.push_back(seat);
                g_rideAlongPendingSinceMs.push_back(taskIssuedAtMs);
                if (std::find(g_rideAlongAttemptedHandles.begin(), g_rideAlongAttemptedHandles.end(), handle) == g_rideAlongAttemptedHandles.end())
                    g_rideAlongAttemptedHandles.push_back(handle);
                ++ordered;
                assignedPassengerSeat = true;
                break;
            }
            if (!assignedPassengerSeat && !IsInVehicle(officer))
            {
                const size_t before = g_convoyPendingOfficerHandles.size();
                QueueConvoyOfficer(handle);
                if (g_convoyPendingOfficerHandles.size() > before)
                    ++convoyQueued;
            }
        }

        if (ordered > 0)
            Toast("Officers are walking to available passenger seats. Your driving stays manual.");
        else if (exitOrdered > 0)
            Toast("Officers are leaving the backup cruiser before boarding your vehicle.");
        else if (alreadySeated > 0)
            Toast("Backup officers are already riding with you.");
        else if (convoyQueued > 0)
            Toast("Your passenger seats are full. The remaining officers are preparing escort cruisers.");
        else if (maxPassengers <= 0 && g_backupVehicleHandle >= 0 && !g_backupArrivalHandled)
            Toast("Your vehicle has no passenger seats. Backup will deploy escort cruisers after arrival.");
        else if (g_backupVehicleHandle >= 0 && !g_backupArrivalHandled)
            Toast("Backup will board your vehicle after reaching your location.");
        else
            Toast("No available passenger seats or no officers ready to enter.");

        WriteLog("INFO", "Ride-along request processed with native seat queries. player_vehicle=%d entry_tasks=%d exit_tasks=%d.",
            vehicleHandle, ordered, exitOrdered);
    }

    void SetMode(OfficerMode mode, int suspect = -1);
    void QueueConvoyOfficer(int handle);

    void UpdateAutomaticRideAlong(void* player, uint64_t now)
    {
        if (g_backupTransportMode != BackupTransportMode::RideWithPlayer ||
            !player || !g_findPlayerVehicle || !g_getVehicleRef || !g_getPedRef)
            return;

        void* vehicle = g_findPlayerVehicle(-1, false);
        const int currentVehicleHandle = vehicle ? g_getVehicleRef(vehicle) : -1;
        const int playerHandle = g_getPedRef(player);
        const bool playerStillDrivingRideAlong =
            vehicle && currentVehicleHandle >= 0 && playerHandle >= 0 &&
            currentVehicleHandle == g_rideAlongVehicleHandle &&
            GetPedVehicleHandle(playerHandle) == currentVehicleHandle &&
            GetVehicleDriverHandle(currentVehicleHandle) == playerHandle;
        if (!playerStillDrivingRideAlong)
        {
            g_lastRideAlongOrderMs = 0;
            // One failed driver query must not eject the crew. Require the
            // player to be out of the driver seat for a full 1.5 seconds.
            if (!g_rideAlongPlayerExited)
            {
                if (!g_rideAlongNotDrivingSinceMs)
                    g_rideAlongNotDrivingSinceMs = now;
                if (!policeai::HasTimedOut(now, g_rideAlongNotDrivingSinceMs, 1500))
                    return;
            }
            if (!g_rideAlongPlayerExited && g_rideAlongVehicleHandle >= 0)
            {
                g_rideAlongPlayerExited = true;
                g_rideAlongNextExitTaskAtMs = now;
                g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
                for (int handle : g_officers)
                    if (GetPedVehicleHandle(handle) == g_rideAlongVehicleHandle &&
                        std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end())
                        g_rideAlongBoardedHandles.push_back(handle);
                for (int handle : g_rideAlongPendingHandles)
                    if (std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end())
                        g_rideAlongBoardedHandles.push_back(handle);
                SetMode(OfficerMode::Follow);
                WriteLog("INFO", "Player left the Ride With Me vehicle. Ordering seated officers to disembark and regroup on foot.");
                Toast("Officers are exiting your vehicle and regrouping with you.");
            }
            if (g_rideAlongPlayerExited)
            {
                // A passenger-entry task may still be running when the player
                // exits. Keep those officers tracked until they either enter
                // the car and can be told to leave, or the native entry task
                // reaches its normal timeout.
                for (size_t i = g_rideAlongPendingHandles.size(); i-- > 0;)
                {
                    const int handle = g_rideAlongPendingHandles[i];
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    const bool enteredVehicle = officer &&
                        GetPedVehicleHandle(handle) == g_rideAlongVehicleHandle;
                    const bool expired = policeai::HasTimedOut(
                        now, g_rideAlongPendingSinceMs[i], policeai::kRideAlongMonitorTimeoutMs);
                    if (enteredVehicle || !officer || expired)
                    {
                        if (!enteredVehicle)
                            g_rideAlongBoardedHandles.erase(
                                std::remove(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle),
                                g_rideAlongBoardedHandles.end());
                        g_rideAlongPendingHandles.erase(g_rideAlongPendingHandles.begin() + i);
                        g_rideAlongPendingSeats.erase(g_rideAlongPendingSeats.begin() + i);
                        g_rideAlongPendingSinceMs.erase(g_rideAlongPendingSinceMs.begin() + i);
                    }
                }
            }
            if (g_rideAlongPlayerExited && now >= g_rideAlongNextExitTaskAtMs)
            {
                for (int handle : g_rideAlongBoardedHandles)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (!officer || ScriptCommand(0x0118).I(handle).Run() ||
                        GetPedVehicleHandle(handle) != g_rideAlongVehicleHandle)
                        continue;
                    auto issued = std::find(g_rideAlongExitIssuedHandles.begin(),
                        g_rideAlongExitIssuedHandles.end(), handle);
                    if (issued != g_rideAlongExitIssuedHandles.end())
                    {
                        const size_t index = (size_t)(issued - g_rideAlongExitIssuedHandles.begin());
                        if (index < g_rideAlongExitIssuedAtMs.size() &&
                            !policeai::HasTimedOut(now, g_rideAlongExitIssuedAtMs[index], 2600))
                            continue;
                        g_rideAlongExitIssuedHandles.erase(issued);
                        if (index < g_rideAlongExitIssuedAtMs.size())
                            g_rideAlongExitIssuedAtMs.erase(g_rideAlongExitIssuedAtMs.begin() + index);
                    }
                    ScriptCommand(0x0633).I(handle).Run();
                    g_rideAlongExitIssuedHandles.push_back(handle);
                    g_rideAlongExitIssuedAtMs.push_back(now);
                    g_rideAlongNextExitTaskAtMs = now + 1200;
                    WriteLog("INFO", "Ride-along officer exit task issued or retried after player exited. officer=%d vehicle=%d.",
                        handle, g_rideAlongVehicleHandle);
                    return;
                }
            }
            if (g_rideAlongPlayerExited)
            {
                // Do not finish disembarkation while any passenger-entry task
                // is still pending. A late entrant must remain tracked and be
                // ordered back out instead of being stranded in the vehicle.
                bool allOut = g_rideAlongPendingHandles.empty();
                for (int handle : g_rideAlongBoardedHandles)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (officer && !ScriptCommand(0x0118).I(handle).Run() &&
                        GetPedVehicleHandle(handle) == g_rideAlongVehicleHandle)
                    { allOut = false; break; }
                }
                if (allOut)
                {
                    g_backupTransportMode = BackupTransportMode::PatrolCruiser;
                    g_rideAlongVehicleHandle = -1;
                    g_rideAlongPlayerExited = false;
                    g_rideAlongNextExitTaskAtMs = 0;
                    g_rideAlongPendingHandles.clear();
                    g_rideAlongPendingSeats.clear();
                    g_rideAlongPendingSinceMs.clear();
                    g_rideAlongBoardedHandles.clear();
                    g_rideAlongAttemptedHandles.clear();
                    g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
                    SetMode(OfficerMode::Follow);
                    WriteLog("INFO", "Ride-along disembarkation complete. Officers returned to independent on-foot group behavior.");
                }
            }
            return;
        }

        g_rideAlongNotDrivingSinceMs = 0;
        if (g_rideAlongPlayerExited)
        {
            // The player is driving the same vehicle again: cancel the exit.
            g_rideAlongPlayerExited = false;
            g_rideAlongExitIssuedHandles.clear();
            g_rideAlongExitIssuedAtMs.clear();
            g_rideAlongBoardedHandles.erase(
                std::remove_if(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(),
                    [currentVehicleHandle](int handle) { return GetPedVehicleHandle(handle) != currentVehicleHandle; }),
                g_rideAlongBoardedHandles.end());
        }

        const int vehicleHandle = currentVehicleHandle;
        if (vehicleHandle != g_rideAlongVehicleHandle)
        {
            g_rideAlongVehicleHandle = vehicleHandle;
            g_lastRideAlongOrderMs = 0;
            g_rideAlongPendingHandles.clear();
            g_rideAlongPendingSeats.clear();
            g_rideAlongPendingSinceMs.clear();
            g_rideAlongBoardedHandles.clear();
            g_rideAlongAttemptedHandles.clear();
        }
        if (now - g_lastRideAlongOrderMs < 2500)
            return;
        g_lastRideAlongOrderMs = now;

        const int maxPassengers = std::min(GetVehiclePassengerCapacity(vehicleHandle), 8);

        // A completed passenger assignment remains complete for this ride-along
        // session even if GTA or SA:COOP later changes that ped's task state.
        // Do not automatically re-board officers who have already entered once.
        static uint32_t rideAlongStateDiagnostics = 0;

        for (size_t i = g_rideAlongPendingHandles.size(); i-- > 0;)
        {
            const int handle = g_rideAlongPendingHandles[i];
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            const int occupiedVehicleHandle = officer ? GetPedVehicleHandle(handle) : -1;
            const bool seated = occupiedVehicleHandle == vehicleHandle;
            const uint64_t pendingSinceMs = g_rideAlongPendingSinceMs[i];
            // now can be captured before a button callback queues a task in the
            // same game tick. Unsigned subtraction would wrap and expire it
            // immediately. Require chronological ordering before measuring age.
            const bool expired = policeai::HasTimedOut(now, pendingSinceMs, policeai::kRideAlongMonitorTimeoutMs);
            if (seated && std::find(g_rideAlongBoardedHandles.begin(),
                g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end())
                g_rideAlongBoardedHandles.push_back(handle);
            if (seated || !officer || expired)
            {
                if (expired && officer && !seated && rideAlongStateDiagnostics < 32)
                {
                    ++rideAlongStateDiagnostics;
                    WriteLog("WARN", "RIDE-ALONG passenger entry timed out. officer=%d target_vehicle=%d seat=%d current_vehicle=%d elapsed_ms=%llu. Automatic retry disabled to prevent enter/exit loops.",
                        handle, vehicleHandle, i < g_rideAlongPendingSeats.size() ? g_rideAlongPendingSeats[i] : -1,
                        occupiedVehicleHandle, (unsigned long long)(now - pendingSinceMs));
                }
                g_rideAlongPendingHandles.erase(g_rideAlongPendingHandles.begin() + i);
                g_rideAlongPendingSeats.erase(g_rideAlongPendingSeats.begin() + i);
                g_rideAlongPendingSinceMs.erase(g_rideAlongPendingSinceMs.begin() + i);
                if (expired && officer && std::find(g_rideAlongAttemptedHandles.begin(), g_rideAlongAttemptedHandles.end(), handle) == g_rideAlongAttemptedHandles.end())
                    g_rideAlongAttemptedHandles.push_back(handle);
            }
        }

        bool reserved[8] = {};
        for (int seat = 0; seat < maxPassengers; ++seat)
            reserved[seat] = !IsVehiclePassengerSeatFree(vehicleHandle, seat);
        for (int seat : g_rideAlongPendingSeats)
            if (seat >= 0 && seat < maxPassengers)
                reserved[seat] = true;

        int ordered = 0;
        int exitOrdered = 0;
        int convoyQueued = 0;
        for (int handle : g_officers)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || officer == player ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;

            const int occupiedVehicleHandle = GetPedVehicleHandle(handle);
            if (occupiedVehicleHandle >= 0)
            {
                if (occupiedVehicleHandle == vehicleHandle)
                {
                    auto exitIt = std::find(g_rideAlongExitIssuedHandles.begin(),
                        g_rideAlongExitIssuedHandles.end(), handle);
                    if (exitIt != g_rideAlongExitIssuedHandles.end())
                    {
                        const size_t index = (size_t)(exitIt - g_rideAlongExitIssuedHandles.begin());
                        g_rideAlongExitIssuedHandles.erase(exitIt);
                        if (index < g_rideAlongExitIssuedAtMs.size())
                            g_rideAlongExitIssuedAtMs.erase(g_rideAlongExitIssuedAtMs.begin() + index);
                    }
                    if (std::find(g_rideAlongBoardedHandles.begin(),
                        g_rideAlongBoardedHandles.end(), handle) == g_rideAlongBoardedHandles.end())
                        g_rideAlongBoardedHandles.push_back(handle);
                    continue;
                }

                // Never pull officers out of a moving backup response vehicle.
                // Once it has arrived, its staggered exit controller transfers
                // the crew to the player's selected vehicle.
                if (g_backupVehicleHandle >= 0 &&
                    occupiedVehicleHandle == g_backupVehicleHandle)
                {
                    if (g_backupArrivalHandled)
                        IssueBackupArrivalExitTasks(g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr);
                    continue;
                }

                // Previous escort cruisers or unrelated vehicles are released
                // with a timed retry before passenger boarding can begin.
                auto exitIt = std::find(g_rideAlongExitIssuedHandles.begin(),
                    g_rideAlongExitIssuedHandles.end(), handle);
                bool retryExit = exitIt == g_rideAlongExitIssuedHandles.end();
                size_t exitIndex = 0;
                if (!retryExit)
                {
                    exitIndex = (size_t)(exitIt - g_rideAlongExitIssuedHandles.begin());
                    retryExit = exitIndex >= g_rideAlongExitIssuedAtMs.size() ||
                        policeai::HasTimedOut(now, g_rideAlongExitIssuedAtMs[exitIndex], 2600);
                }
                if (retryExit)
                {
                    ScriptCommand(0x0633).I(handle).Run();
                    if (exitIt == g_rideAlongExitIssuedHandles.end())
                    {
                        g_rideAlongExitIssuedHandles.push_back(handle);
                        g_rideAlongExitIssuedAtMs.push_back(now);
                    }
                    else if (exitIndex < g_rideAlongExitIssuedAtMs.size())
                    {
                        g_rideAlongExitIssuedAtMs[exitIndex] = now;
                    }
                    WriteLog("INFO", "Ride With Me is waiting for officer to leave previous vehicle before boarding. officer=%d previous_vehicle=%d target_vehicle=%d.",
                        handle, occupiedVehicleHandle, vehicleHandle);
                }
                continue;
            }

            auto exitIt = std::find(g_rideAlongExitIssuedHandles.begin(),
                g_rideAlongExitIssuedHandles.end(), handle);
            if (exitIt != g_rideAlongExitIssuedHandles.end())
            {
                const size_t index = (size_t)(exitIt - g_rideAlongExitIssuedHandles.begin());
                g_rideAlongExitIssuedHandles.erase(exitIt);
                if (index < g_rideAlongExitIssuedAtMs.size())
                    g_rideAlongExitIssuedAtMs.erase(g_rideAlongExitIssuedAtMs.begin() + index);
            }

            if (std::find(g_rideAlongBoardedHandles.begin(),
                g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end() ||
                std::find(g_rideAlongPendingHandles.begin(),
                g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end())
                continue;

            // A previous native entry task that timed out must not strand the
            // officer when the player's remaining seats are already occupied.
            if (std::find(g_rideAlongAttemptedHandles.begin(),
                g_rideAlongAttemptedHandles.end(), handle) != g_rideAlongAttemptedHandles.end())
            {
                const size_t before = g_convoyPendingOfficerHandles.size();
                QueueConvoyOfficer(handle);
                if (g_convoyPendingOfficerHandles.size() > before)
                    ++convoyQueued;
                continue;
            }

            bool assignedPassengerSeat = false;
            for (int seat = 0; seat < maxPassengers; ++seat)
            {
                if (reserved[seat] || !IsVehiclePassengerSeatFree(vehicleHandle, seat))
                    continue;

                // Give the native entry task a finite timeout. The monitor waits two
                // extra seconds before allowing a manual retry, ensuring the
                // previous task has expired. ScriptCommand::Run returns the
                // SCM condition flag, not a reliable task-creation result.
                // Reserve the seat once the command is issued.
                const uint64_t taskIssuedAtMs = NowMs();
                WriteLog("INFO", "RIDE-ALONG entry task issued. officer=%d vehicle=%d seat=%d issued_at_ms=%llu source=scheduler.",
                    handle, vehicleHandle, seat, (unsigned long long)taskIssuedAtMs);
                ScriptCommand(0x05CA)
                    .I(handle).I(vehicleHandle).I(policeai::kRideAlongTaskTimeoutMs).I(seat).Run();
                reserved[seat] = true;
                g_rideAlongPendingHandles.push_back(handle);
                g_rideAlongPendingSeats.push_back(seat);
                g_rideAlongPendingSinceMs.push_back(taskIssuedAtMs);
                g_rideAlongAttemptedHandles.push_back(handle);
                ++ordered;
                if (rideAlongStateDiagnostics < 32)
                {
                    ++rideAlongStateDiagnostics;
                    WriteLog("INFO", "RIDE-ALONG passenger entry issued. officer=%d vehicle=%d seat=%d.",
                        handle, vehicleHandle, seat);
                }
                assignedPassengerSeat = true;
                break;
            }
            if (!assignedPassengerSeat && !IsInVehicle(officer))
            {
                const size_t before = g_convoyPendingOfficerHandles.size();
                QueueConvoyOfficer(handle);
                if (g_convoyPendingOfficerHandles.size() > before)
                    ++convoyQueued;
            }
        }

        if (ordered > 0 || exitOrdered > 0 || convoyQueued > 0)
            WriteLog("INFO", "Automatic ride-along native task update. vehicle=%d entry_tasks=%d exit_tasks=%d convoy_queued=%d.",
                vehicleHandle, ordered, exitOrdered, convoyQueued);
    }

    void OrderOfficersExitVehicles(void* player)
    {
        int ordered = 0;
        for (int handle : g_officers)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || officer == player || !IsInVehicle(officer))
                continue;

            void* vehicle = *reinterpret_cast<void**>((uint8_t*)officer + kPedVehicle);
            const int vehicleHandle = vehicle && g_getVehicleRef ? g_getVehicleRef(vehicle) : -1;
            if (vehicleHandle >= 0)
            {
                if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                    (vehicleHandle == g_rideAlongVehicleHandle ||
                     std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end()))
                    continue;
                ScriptCommand(0x05CD).I(handle).I(vehicleHandle).Run();
                ++ordered;
            }
        }

        Toast(ordered > 0 ? "Officers are leaving their vehicles." : "No officers are currently in vehicles.");
    }


    bool FindClosestBackupRoadNode(const Vec3& origin, Vec3& node, float& nodeHeading,
        float maxHeightDifference = 5.5f)
    {
        float nodeX = 0.0f;
        float nodeY = 0.0f;
        float nodeZ = 0.0f;
        float heading = 0.0f;
        if (!ScriptCommand(0x03D3)
            .F(origin.x)
            .F(origin.y)
            .F(origin.z)
            .Out(reinterpret_cast<int32_t*>(&nodeX))
            .Out(reinterpret_cast<int32_t*>(&nodeY))
            .Out(reinterpret_cast<int32_t*>(&nodeZ))
            .Out(reinterpret_cast<int32_t*>(&heading))
            .Run())
            return false;

        const Vec3 candidate{nodeX, nodeY, nodeZ};
        if (std::fabs(candidate.z - origin.z) > maxHeightDifference ||
            DistanceSquared(origin, candidate) > 3600.0f)
            return false;

        node = candidate;
        nodeHeading = heading;
        return true;
    }

    bool FindBackupHelicopterSpawn(const Vec3& origin, float playerHeading, Vec3& spawn, float& spawnHeading)
    {
        // Aircraft do not use road nodes. Pick an off-screen aerial spawn point
        // behind the player and let the native police-heli pursuit task fly in.
        const float offsets[] = {-1.25f, -0.95f, -0.65f, -0.30f, 0.0f, 0.30f, 0.65f, 0.95f, 1.25f};
        for (float offset : offsets)
        {
            const float angle = playerHeading + 3.14159265f + offset;
            const float candidateX = origin.x + std::cos(angle) * 250.0f;
            const float candidateY = origin.y + std::sin(angle) * 250.0f;
            const Vec3 screenProbe{candidateX, candidateY, origin.z + 8.0f};
            if (ScriptCommand(0x00C2)
                .F(screenProbe.x).F(screenProbe.y).F(screenProbe.z).F(5.0f).Run())
                continue;

            // Match native CHeli::GenerateHeli's initial +50m spawn height.
            spawn = {candidateX, candidateY, origin.z + 50.0f};
            spawnHeading = playerHeading;
            return true;
        }
        return false;
    }

    void ClearAirSupportTracking()
    {
        g_airSupportVehicleHandle = -1;
        g_airSupportPilotHandle = -1;
        g_airSupportTargetHandle = -1;
        g_airSupportTargetVehicleHandle = -1;
        g_airSupportLastModelRequestMs = 0;
        g_airSupportLastOrderMs = 0;
        g_airSupportLastDepartureOrderMs = 0;
        g_airSupportPilotInitAtMs = 0;
        g_airSupportLastPositionLogMs = 0;
        g_airSupportPending = false;
        g_airSupportLeaving = false;
        g_airSupportFlightInitialized = false;
        g_airSupportFollowingPlayer = false;
        g_airSupportLeaveTarget = {};
        g_airSupportLeaveOrigin = {};
    }

    void IssueAirSupportApproach(void* player, uint64_t now)
    {
        if (!player || g_airSupportVehicleHandle < 0 || !g_getPedRef)
            return;

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0)
        {
            WriteLog("WARN", "Maverick follow-player task skipped because the local player handle is invalid.");
            return;
        }

        // Use GTA's native HELI_FOLLOW_ENTITY task instead of repeatedly
        // assigning a fixed coordinate. It continuously tracks a moving player
        // and supports the player's current vehicle as well as on-foot travel.
        const int playerVehicleHandle = GetPedVehicleHandle(playerHandle);
        const bool follow = ScriptCommand(0x0726)
            .I(g_airSupportVehicleHandle)
            .I(playerHandle)
            .I(playerVehicleHandle)
            .F(70.0f).Run();
        const bool maxSpeed = ScriptCommand(0x00AD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();
        const bool pathSpeed = ScriptCommand(0x06FD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();

        g_airSupportFollowingPlayer = follow;
        if (follow)
        {
            g_airSupportTargetHandle = playerHandle;
            g_airSupportTargetVehicleHandle = playerVehicleHandle;
        }
        g_airSupportLastOrderMs = now;
        WriteLog(follow ? "INFO" : "WARN", "Maverick native HELI_FOLLOW_ENTITY order. vehicle=%d player=%d player_vehicle=%d radius=70 follow_condition=%d max_speed_condition=%d path_speed_condition=%d.",
            g_airSupportVehicleHandle, playerHandle, playerVehicleHandle,
            follow ? 1 : 0, maxSpeed ? 1 : 0, pathSpeed ? 1 : 0);
    }

    void DismissAirSupportBackup(void* player, uint64_t now)
    {
        if (g_airSupportPending && g_airSupportVehicleHandle < 0)
        {
            g_airSupportPending = false;
            g_airSupportLastModelRequestMs = 0;
            Toast("Maverick air support request cancelled.");
            WriteLog("INFO", "Pending Maverick air support request cancelled before vehicle creation.");
            return;
        }
        if (g_airSupportVehicleHandle < 0)
        {
            Toast("No Maverick helicopter backup is active.");
            return;
        }
        if (g_airSupportLeaving)
        {
            Toast("Maverick helicopter is already flying away.");
            return;
        }
        if (!player || !g_getVehicle || !g_getVehicle(g_airSupportVehicleHandle))
        {
            WriteLog("WARN", "Maverick dismissal requested but player or helicopter is unavailable. Releasing tracking.");
            ClearAirSupportTracking();
            return;
        }
        if (GetVehicleDriverHandle(g_airSupportVehicleHandle) != g_airSupportPilotHandle ||
            HasExternalVehicleOccupant(g_airSupportVehicleHandle))
        {
            WriteLog("WARN", "Maverick dismissal declined because the helicopter is externally controlled or occupied. vehicle=%d.",
                g_airSupportVehicleHandle);
            ClearAirSupportTracking();
            Toast("Helicopter is occupied or manually controlled. Police AI will leave it alone.");
            return;
        }
        void* pilot = g_getPed ? g_getPed(g_airSupportPilotHandle) : nullptr;
        if (!pilot || *(float*)((uint8_t*)pilot + kPedHealth) <= 0.0f)
        {
            WriteLog("WARN", "Maverick dismissal cannot be issued because its managed pilot is unavailable. vehicle=%d pilot=%d.",
                g_airSupportVehicleHandle, g_airSupportPilotHandle);
            ClearAirSupportTracking();
            Toast("Maverick pilot is unavailable. Helicopter control was released.");
            return;
        }

        Vec3 playerPosition = PedPosition(player);
        Vec3 helicopterPosition{};
        if (!ScriptCommand(0x00AA).I(g_airSupportVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.x))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.y))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.z)).Run())
        {
            Toast("Maverick departure could not read its current position.");
            return;
        }

        const bool playerOutdoors = *(int8_t*)((uint8_t*)player + kPedArea) == 0;
        if (!playerOutdoors)
            playerPosition = helicopterPosition;

        // Calculate the departure vector from the helicopter's actual position
        // away from the player. The old player-heading waypoint could sit almost
        // directly under the helicopter when it spawned behind the player.
        float awayX = helicopterPosition.x - playerPosition.x;
        float awayY = helicopterPosition.y - playerPosition.y;
        float awayLength = std::sqrt(awayX * awayX + awayY * awayY);
        if (awayLength < 1.0f)
        {
            const float awayAngle = *(float*)((uint8_t*)player + 0x6C4) + 3.14159265f;
            awayX = std::cos(awayAngle);
            awayY = std::sin(awayAngle);
            awayLength = 1.0f;
        }
        awayX /= awayLength;
        awayY /= awayLength;

        g_airSupportLeaveOrigin = playerPosition;
        g_airSupportLeaveTarget = {
            helicopterPosition.x + awayX * 450.0f,
            helicopterPosition.y + awayY * 450.0f,
            playerPosition.z
        };
        const bool heliGoto = ScriptCommand(0x04A2)
            .I(g_airSupportVehicleHandle)
            .F(g_airSupportLeaveTarget.x)
            .F(g_airSupportLeaveTarget.y)
            .F(g_airSupportLeaveTarget.z)
            .F(80.0f).F(110.0f).Run();
        const bool maxSpeed = ScriptCommand(0x00AD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();
        const bool pathSpeed = ScriptCommand(0x06FD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();
        g_airSupportTargetHandle = -1;
        g_airSupportTargetVehicleHandle = -1;
        g_airSupportFollowingPlayer = false;
        g_airSupportLeaving = true;
        g_airSupportLastPositionLogMs = 0;
        g_airSupportLastDepartureOrderMs = now;
        WriteLog("INFO", "Maverick dismissal assigned a horizontal departure waypoint from its live position. vehicle=%d start=(%.1f,%.1f,%.1f) player=(%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f) heli_goto_condition=%d max_speed_condition=%d path_speed_condition=%d altitude=80..110.",
            g_airSupportVehicleHandle, helicopterPosition.x, helicopterPosition.y,
            helicopterPosition.z, playerPosition.x, playerPosition.y, playerPosition.z,
            g_airSupportLeaveTarget.x, g_airSupportLeaveTarget.y,
            g_airSupportLeaveTarget.z, heliGoto ? 1 : 0, maxSpeed ? 1 : 0,
            pathSpeed ? 1 : 0);
        Toast("Maverick air support dismissed. Helicopter is flying away.");
    }

    void UpdateAirSupport(void* player, uint64_t now)
    {
        if (g_airSupportPending && g_airSupportVehicleHandle < 0)
        {
            if (!player || *(int8_t*)((uint8_t*)player + kPedArea) != 0)
            {
                g_airSupportPending = false;
                Toast("Maverick air support cancelled. You must be outdoors.");
                WriteLog("WARN", "Maverick air support cancelled because the player is unavailable or indoors.");
                return;
            }
            if (!VehiclePoolHasRoom() || !PedPoolHasRoom())
            {
                if (!g_airSupportLastModelRequestMs || now - g_airSupportLastModelRequestMs >= 5000)
                {
                    g_airSupportLastModelRequestMs = now;
                    WriteLog("WARN", "Maverick air support waiting for free vehicle and pedestrian pool slots.");
                }
                return;
            }
            const bool vehicleLoaded = ScriptCommand(0x0248).I(kPoliceMaverickModel).Run();
            const bool pilotLoaded = ScriptCommand(0x0248).I(kLAPD1Model).Run();
            if (!vehicleLoaded || !pilotLoaded)
            {
                if (!g_airSupportLastModelRequestMs || now - g_airSupportLastModelRequestMs >= 1000)
                {
                    ScriptCommand(0x0247).I(kPoliceMaverickModel).Run();
                    ScriptCommand(0x0247).I(kLAPD1Model).Run();
                    g_airSupportLastModelRequestMs = now;
                }
                return;
            }

            Vec3 spawn{};
            float spawnHeading = 0.0f;
            const Vec3 origin = PedPosition(player);
            const float playerHeading = *(float*)((uint8_t*)player + 0x6C4);
            if (!FindBackupHelicopterSpawn(origin, playerHeading, spawn, spawnHeading))
            {
                g_airSupportPending = false;
                Toast("No safe off-screen air spawn was found. Move to an open area and call again.");
                WriteLog("WARN", "Maverick air support cancelled because no safe off-screen spawn point was found.");
                return;
            }

            int vehicleHandle = -1;
            // CREATE_CAR (00A5) is a creation opcode, not a conditional query.
            // ScriptCommand::Run returns the script condition flag, which is not
            // a reliable success value for this opcode. The ground-backup
            // creation path correctly validates the output handle and pool
            // lookup instead. Keep the condition result for diagnostics only.
            const bool createCondition = ScriptCommand(0x00A5).I(kPoliceMaverickModel)
                .F(spawn.x).F(spawn.y).F(spawn.z).Out(&vehicleHandle).Run();
            void* createdVehicle = vehicleHandle >= 0 && g_getVehicle
                ? g_getVehicle(vehicleHandle) : nullptr;
            if (vehicleHandle < 0 || !createdVehicle)
            {
                g_airSupportPending = false;
                Toast("Police Maverick creation failed. Check policeai.log.");
                WriteLog("ERROR", "Maverick CREATE_CAR validation failed. condition_result=%d vehicle_handle=%d vehicle_pool_lookup=%d model=%d spawn=(%.2f,%.2f,%.2f) vehicle_pool_room=%d.",
                    createCondition ? 1 : 0, vehicleHandle, createdVehicle ? 1 : 0,
                    kPoliceMaverickModel, spawn.x, spawn.y, spawn.z,
                    VehiclePoolHasRoom() ? 1 : 0);
                return;
            }
            WriteLog("INFO", "Maverick CREATE_CAR validated from output handle and vehicle pool. condition_result=%d vehicle=%d model=%d.",
                createCondition ? 1 : 0, vehicleHandle, kPoliceMaverickModel);

            ScriptCommand(0x0175).I(vehicleHandle).F(spawnHeading * 57.2957795f).Run();
            ScriptCommand(0x0825).I(vehicleHandle).Run();
            ScriptCommand(0x00AD).I(vehicleHandle).F(70.0f).Run();

            int pilotHandle = -1;
            // CREATE_CHAR_INSIDE_CAR (0129) creates the ped and places it in
            // the driver's seat. Like CREATE_CAR (00A5), its Run() condition
            // result is not a reliable creation-success indicator. The
            // ground-backup path validates the returned handle and pool
            // lookup instead of treating Run() as a boolean success value.
            const bool createPilotCondition = ScriptCommand(0x0129)
                .I(vehicleHandle).I(kBackupOfficerPedType)
                .I(kLAPD1Model).Out(&pilotHandle).Run();
            void* pilot = pilotHandle >= 0 && g_getPed
                ? g_getPed(pilotHandle) : nullptr;
            void* helicopter = g_getVehicle ? g_getVehicle(vehicleHandle) : nullptr;
            void* pilotVehicle = pilot
                ? *reinterpret_cast<void**>((uint8_t*)pilot + kPedVehicle) : nullptr;
            // GTA SA Android 2.11.311 CVehicle driver pointer is at 0x5A0.
            // Verify the actual native seat relationship rather than relying
            // only on the script condition flag or a second script query.
            void* nativeDriver = helicopter
                ? *reinterpret_cast<void**>((uint8_t*)helicopter + 0x5A0) : nullptr;
            const int queriedDriverHandle = GetVehicleDriverHandle(vehicleHandle);
            const bool pilotSeated = pilot && helicopter &&
                pilotVehicle == helicopter && nativeDriver == pilot;
            if (!pilotSeated)
            {
                WriteLog("ERROR", "Maverick CREATE_CHAR_INSIDE_CAR validation failed. condition_result=%d vehicle=%d vehicle_ptr=%p pilot=%d pilot_ptr=%p pilot_vehicle=%p native_driver=%p queried_driver=%d model=%d.",
                    createPilotCondition ? 1 : 0, vehicleHandle, helicopter,
                    pilotHandle, pilot, pilotVehicle, nativeDriver,
                    queriedDriverHandle, kLAPD1Model);
                if (pilotHandle >= 0 && pilot)
                    ScriptCommand(0x009B).I(pilotHandle).Run();
                if (helicopter)
                    ScriptCommand(0x00A6).I(vehicleHandle).Run();
                g_airSupportPending = false;
                Toast("Maverick pilot creation failed. Check policeai.log.");
                return;
            }
            WriteLog("INFO", "Maverick pilot seated and validated using native ped/vehicle pointers. condition_result=%d vehicle=%d pilot=%d queried_driver=%d.",
                createPilotCondition ? 1 : 0, vehicleHandle, pilotHandle,
                queriedDriverHandle);

            // Match the stock CLEO/native vehicle autopilot setup. Without
            // SET_CAR_TO_NORMAL_DRIVER (00A9), the newly created pilot can
            // remain seated without receiving the normal helicopter flight AI.
            // Allow GTA one full scheduler interval to finish creating and
            // seating the driver before assigning its native flight task.
            g_airSupportPilotInitAtMs = now + 300;
            g_airSupportFlightInitialized = false;
            g_airSupportLastPositionLogMs = 0;

            g_airSupportVehicleHandle = vehicleHandle;
            g_airSupportPilotHandle = pilotHandle;
            g_airSupportPending = false;
            g_airSupportLeaving = false;
            g_airSupportTargetHandle = -1;
            g_airSupportTargetVehicleHandle = -1;
            g_airSupportLastOrderMs = 0;
            g_airSupportLastDepartureOrderMs = 0;
            WriteLog("INFO", "Police Maverick air support spawned off-screen. vehicle=%d model=%d pilot=%d spawn=(%.1f,%.1f,%.1f).",
                vehicleHandle, kPoliceMaverickModel, pilotHandle, spawn.x, spawn.y, spawn.z);
            Toast("Police Maverick air support is inbound.");
        }

        if (g_airSupportVehicleHandle < 0)
            return;

        void* helicopter = g_getVehicle ? g_getVehicle(g_airSupportVehicleHandle) : nullptr;
        if (!helicopter)
        {
            WriteLog("WARN", "Maverick air support vehicle disappeared before its controller completed.");
            ClearAirSupportTracking();
            return;
        }

        const int currentDriver = GetVehicleDriverHandle(g_airSupportVehicleHandle);
        if (currentDriver != g_airSupportPilotHandle)
        {
            WriteLog("WARN", "Maverick pilot seat changed. Releasing air support control without deleting the externally controlled helicopter. expected_pilot=%d actual_driver=%d.",
                g_airSupportPilotHandle, currentDriver);
            ClearAirSupportTracking();
            return;
        }
        if (HasExternalVehicleOccupant(g_airSupportVehicleHandle))
        {
            WriteLog("WARN", "Maverick air support has an external passenger. Releasing control and preserving the occupied helicopter. vehicle=%d.",
                g_airSupportVehicleHandle);
            ClearAirSupportTracking();
            Toast("Someone entered the support helicopter. Police AI released it.");
            return;
        }
        void* pilot = g_getPed ? g_getPed(g_airSupportPilotHandle) : nullptr;
        if (!pilot || *(float*)((uint8_t*)pilot + kPedHealth) <= 0.0f)
        {
            WriteLog("WARN", "Maverick pilot is unavailable. Releasing flight control and preserving the helicopter world state.");
            ClearAirSupportTracking();
            return;
        }

        Vec3 helicopterPosition{};
        if (!ScriptCommand(0x00AA).I(g_airSupportVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.x))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.y))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.z)).Run())
            return;

        if (g_airSupportLeaving)
        {
            const bool playerOutdoors = player &&
                *(int8_t*)((uint8_t*)player + kPedArea) == 0;
            // Departure completion must be based on horizontal travel.
            // A full 3D distance lets a helicopter appear to have left simply
            // by climbing vertically while remaining directly over the player.
            const float originDx = helicopterPosition.x - g_airSupportLeaveOrigin.x;
            const float originDy = helicopterPosition.y - g_airSupportLeaveOrigin.y;
            const float distanceFromDepartureOriginSq =
                originDx * originDx + originDy * originDy;
            const Vec3 currentPlayerPosition = player
                ? PedPosition(player) : g_airSupportLeaveOrigin;
            const float playerDx = helicopterPosition.x - currentPlayerPosition.x;
            const float playerDy = helicopterPosition.y - currentPlayerPosition.y;
            const float distanceFromPlayerSq = playerOutdoors
                ? playerDx * playerDx + playerDy * playerDy : 0.0f;
            const bool clearedDepartureOrigin = distanceFromDepartureOriginSq >= 25600.0f;
            const bool clearedCurrentPlayer = !playerOutdoors || distanceFromPlayerSq >= 25600.0f;
            if (!g_airSupportLastPositionLogMs ||
                now < g_airSupportLastPositionLogMs ||
                now - g_airSupportLastPositionLogMs >= 5000)
            {
                g_airSupportLastPositionLogMs = now;
                const float targetDx = helicopterPosition.x - g_airSupportLeaveTarget.x;
                const float targetDy = helicopterPosition.y - g_airSupportLeaveTarget.y;
                const float targetDistance = std::sqrt(targetDx * targetDx + targetDy * targetDy);
                WriteLog("INFO", "Maverick departure monitor (horizontal distances). vehicle=%d position=(%.1f,%.1f,%.1f) player_xy_distance=%.1f origin_xy_distance=%.1f target_xy_distance=%.1f target=(%.1f,%.1f,%.1f).",
                    g_airSupportVehicleHandle, helicopterPosition.x,
                    helicopterPosition.y, helicopterPosition.z,
                    std::sqrt(distanceFromPlayerSq),
                    std::sqrt(distanceFromDepartureOriginSq), targetDistance,
                    g_airSupportLeaveTarget.x, g_airSupportLeaveTarget.y,
                    g_airSupportLeaveTarget.z);
            }
            if (clearedDepartureOrigin && clearedCurrentPlayer)
            {
                const bool preserveOccupied = HasExternalVehicleOccupant(g_airSupportVehicleHandle);
                WriteLog("INFO", "Dismissed Maverick cleared its departure origin and player distance. vehicle=%d origin_distance_sq=%.1f player_distance_sq=%.1f occupied=%d. %s",
                    g_airSupportVehicleHandle, distanceFromDepartureOriginSq,
                    distanceFromPlayerSq, preserveOccupied ? 1 : 0,
                    preserveOccupied ? "Preserving externally occupied helicopter." : "Removing empty helicopter.");
                if (!preserveOccupied)
                {
                    if (g_airSupportPilotHandle >= 0 && g_getPed && g_getPed(g_airSupportPilotHandle))
                        ScriptCommand(0x009B).I(g_airSupportPilotHandle).Run();
                    ScriptCommand(0x00A6).I(g_airSupportVehicleHandle).Run();
                }
                ClearAirSupportTracking();
                Toast("Maverick helicopter has left the area.");
                return;
            }
            if (now >= g_airSupportLastDepartureOrderMs &&
                now - g_airSupportLastDepartureOrderMs >= 12000)
            {
                ScriptCommand(0x04A2)
                    .I(g_airSupportVehicleHandle)
                    .F(g_airSupportLeaveTarget.x)
                    .F(g_airSupportLeaveTarget.y)
                    .F(g_airSupportLeaveTarget.z)
                    .F(80.0f).F(110.0f).Run();
                ScriptCommand(0x00AD).I(g_airSupportVehicleHandle).F(300.0f).Run();
                ScriptCommand(0x06FD).I(g_airSupportVehicleHandle).F(300.0f).Run();
                g_airSupportLastDepartureOrderMs = now;
                WriteLog("WARN", "Maverick has not cleared the area horizontally. Reissuing its departure waypoint. player_xy_distance_sq=%.1f origin_xy_distance_sq=%.1f.",
                    distanceFromPlayerSq, distanceFromDepartureOriginSq);
            }
            return;
        }

        if (!player || *(int8_t*)((uint8_t*)player + kPedArea) != 0)
            return;

        // CREATE_CHAR_INSIDE_CAR and SET_CAR_TO_NORMAL_DRIVER must not be
        // executed in the same tick. Initialize the pilot after creation,
        // then set both speed controls before the first flight waypoint.
        if (!g_airSupportFlightInitialized)
        {
            if (now < g_airSupportPilotInitAtMs)
                return;
            const bool normalDriver = ScriptCommand(0x00A9)
                .I(g_airSupportVehicleHandle).Run();
            const bool maxSpeed = ScriptCommand(0x00AD)
                .I(g_airSupportVehicleHandle).F(300.0f).Run();
            const bool pathSpeed = ScriptCommand(0x06FD)
                .I(g_airSupportVehicleHandle).F(300.0f).Run();
            g_airSupportFlightInitialized = true;
            g_airSupportFollowingPlayer = false;
            g_airSupportLastOrderMs = 0;
            WriteLog("INFO", "Maverick flight driver initialized after seating delay. vehicle=%d normal_driver_condition=%d max_speed_condition=%d path_speed_condition=%d.",
                g_airSupportVehicleHandle, normalDriver ? 1 : 0,
                maxSpeed ? 1 : 0, pathSpeed ? 1 : 0);
        }

        if (!g_airSupportLastPositionLogMs ||
            now < g_airSupportLastPositionLogMs ||
            now - g_airSupportLastPositionLogMs >= 5000)
        {
            g_airSupportLastPositionLogMs = now;
            const float playerDistance = player
                ? std::sqrt(DistanceSquared(helicopterPosition, PedPosition(player))) : -1.0f;
            WriteLog("INFO", "Maverick flight monitor. vehicle=%d position=(%.1f,%.1f,%.1f) player_distance=%.1f pilot=%d initialized=%d leaving=%d.",
                g_airSupportVehicleHandle, helicopterPosition.x,
                helicopterPosition.y, helicopterPosition.z, playerDistance,
                g_airSupportPilotHandle, g_airSupportFlightInitialized ? 1 : 0,
                g_airSupportLeaving ? 1 : 0);
        }

        int suspectVehicleHandle = -1;
        const int suspectHandle = FindNearestAirSupportTarget(player, 220.0f, suspectVehicleHandle);
        const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
        const int playerVehicleHandle = playerHandle >= 0
            ? GetPedVehicleHandle(playerHandle) : -1;
        if (suspectHandle >= 0 &&
            (g_airSupportFollowingPlayer ||
             suspectHandle != g_airSupportTargetHandle ||
             suspectVehicleHandle != g_airSupportTargetVehicleHandle) &&
            (!g_airSupportLastOrderMs || now < g_airSupportLastOrderMs ||
             now - g_airSupportLastOrderMs >= 2500))
        {
            if (ScriptCommand(0x0727)
                .I(g_airSupportVehicleHandle)
                .I(suspectHandle)
                .I(suspectVehicleHandle)
                .F(20.0f).Run())
            {
                ScriptCommand(0x00AD).I(g_airSupportVehicleHandle).F(300.0f).Run();
                ScriptCommand(0x06FD).I(g_airSupportVehicleHandle).F(300.0f).Run();
                g_airSupportTargetHandle = suspectHandle;
                g_airSupportTargetVehicleHandle = suspectVehicleHandle;
                g_airSupportFollowingPlayer = false;
                g_airSupportLastOrderMs = now;
                WriteLog("INFO", "Maverick air support engaged hostile gang/criminal pedestrian with native police-helicopter gun behavior. vehicle=%d target_ped=%d target_vehicle=%d follow_radius=20 cruise_speed=300.",
                    g_airSupportVehicleHandle, suspectHandle, suspectVehicleHandle);
            }
            else
            {
                g_airSupportLastOrderMs = now;
                WriteLog("WARN", "Native police-helicopter target command failed. Retrying after a short delay. vehicle=%d target_ped=%d.",
                    g_airSupportVehicleHandle, suspectHandle);
            }
        }
        else if (suspectHandle < 0 &&
            (!g_airSupportFollowingPlayer ||
             g_airSupportTargetHandle != playerHandle ||
             g_airSupportTargetVehicleHandle != playerVehicleHandle) &&
            (!g_airSupportLastOrderMs || now < g_airSupportLastOrderMs ||
             now - g_airSupportLastOrderMs >= 2500))
        {
            IssueAirSupportApproach(player, now);
        }
    }

    bool FindBackupRoadSpawn(const Vec3& origin, float playerHeading, Vec3& spawn, float& spawnHeading)
    {
        // Place ground response units beyond nearby visibility on an actual car
        // path node. Reject nodes on another floor or too close to the player.
        const float offsets[] = {-1.0f, -0.65f, -0.30f, 0.0f, 0.30f, 0.65f, 1.0f};
        for (float offset : offsets)
        {
            const float angle = playerHeading + 3.14159265f + offset;
            const float candidateX = origin.x + std::cos(angle) * 180.0f;
            const float candidateY = origin.y + std::sin(angle) * 180.0f;
            Vec3 candidate{};
            float heading = 0.0f;
            if (!FindClosestBackupRoadNode({candidateX, candidateY, origin.z}, candidate, heading))
                continue;

            const float distance = DistanceSquared(origin, candidate);
            if (distance < 14400.0f || distance > 48400.0f)
                continue;

            // Do not create the backup vehicle in the player's visible view.
            if (ScriptCommand(0x00C2)
                .F(candidate.x).F(candidate.y).F(candidate.z).F(3.0f).Run())
                continue;

            spawn = candidate;
            spawnHeading = heading;
            return true;
        }
        return false;
    }

    bool IsConvoyRider(int handle)
    {
        return std::find_if(g_convoyRiders.begin(), g_convoyRiders.end(),
            [handle](const ConvoyRider& rider) { return rider.officerHandle == handle; }) != g_convoyRiders.end();
    }

    bool IsConvoyOfficer(int handle)
    {
        return IsConvoyRider(handle) || std::find(g_convoyPendingOfficerHandles.begin(),
                         g_convoyPendingOfficerHandles.end(), handle) != g_convoyPendingOfficerHandles.end() ||
            std::find_if(g_convoyCruisers.begin(), g_convoyCruisers.end(),
                [handle](const ConvoyCruiser& unit) { return unit.officerHandle == handle; }) != g_convoyCruisers.end();
    }

    // Assigned and pending officers are controlled by the convoy scheduler,
    // not by the ordinary on-foot follow loop.
    bool IsAssignedConvoyOfficer(int handle)
    {
        return IsConvoyRider(handle) || std::find_if(g_convoyCruisers.begin(), g_convoyCruisers.end(),
            [handle](const ConvoyCruiser& unit) { return unit.officerHandle == handle; }) != g_convoyCruisers.end();
    }

    void QueueConvoyOfficer(int handle)
    {
        if (handle < 0 || IsConvoyRider(handle) ||
            std::find(g_convoyPendingOfficerHandles.begin(), g_convoyPendingOfficerHandles.end(), handle) != g_convoyPendingOfficerHandles.end())
            return;
        for (const ConvoyCruiser& unit : g_convoyCruisers)
            if (unit.officerHandle == handle)
                return;
        if (std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end())
            return;
        void* officer = g_getPed ? g_getPed(handle) : nullptr;
        if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
            return;
        g_convoyPendingOfficerHandles.push_back(handle);
        g_convoyModeActive = true;
        WriteLog("INFO", "Queued backup officer for an escort cruiser. officer=%d pending=%zu.",
            handle, g_convoyPendingOfficerHandles.size());
    }

    bool IsManagedConvoyVehicle(int vehicleHandle)
    {
        for (const ConvoyCruiser& unit : g_convoyCruisers)
            if (unit.vehicleHandle == vehicleHandle)
                return true;
        return false;
    }

    bool IsEmptyConvoyVehicle(int vehicleHandle, int& foundModel)
    {
        if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle) ||
            vehicleHandle == g_backupVehicleHandle || vehicleHandle == g_airSupportVehicleHandle ||
            IsManagedConvoyVehicle(vehicleHandle) ||
            std::find(g_convoyBlockedVehicleHandles.begin(), g_convoyBlockedVehicleHandles.end(),
                vehicleHandle) != g_convoyBlockedVehicleHandles.end())
            return false;

        int model = 0;
        ScriptCommand(0x0441).I(vehicleHandle).Out(&model).Run();
        if (model == kPoliceMaverickModel)
            return false;

        // Never take a vehicle away from an ambient driver or passenger.
        if (GetVehicleDriverHandle(vehicleHandle) >= 0)
            return false;
        const int passengerCapacity = GetVehiclePassengerCapacity(vehicleHandle);
        for (int seat = 0; seat < passengerCapacity; ++seat)
        {
            int passengerHandle = -1;
            ScriptCommand(0x0432).I(vehicleHandle).I(seat).Out(&passengerHandle).Run();
            if (passengerHandle >= 0)
                return false;
        }
        foundModel = model;
        return true;
    }

    bool IsPriorityConvoyVehicleModel(int model)
    {
        return model == kLAPDCruiserModel || model == kSWATEnforcerModel ||
            model == kFBIRancherModel || model == kMilitaryPatriotModel;
    }

    bool FindNearbyAvailablePoliceVehicle(const Vec3& origin, int preferredModel,
        int& vehicleHandle, int& vehicleModel, float maxDistance = 60.0f)
    {
        vehicleHandle = -1;
        vehicleModel = 0;
        if (!g_vehiclePoolSlotAddress || !g_getVehicle)
            return false;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
            return false;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return false;

        const float maxDistanceSquared = maxDistance * maxDistance;
        // Tier 0: the officer's agency vehicle.
        // Tier 1: any other supported police/military vehicle.
        // Tier 2: an unoccupied ordinary traffic vehicle, only if no priority
        // vehicle exists nearby. Occupied NPC vehicles are never commandeered.
        for (int pass = 0; pass < 3; ++pass)
        {
            float bestScore = maxDistanceSquared;
            int bestHandle = -1;
            int bestModel = 0;
            for (int index = 0; index < size; ++index)
            {
                if (map[index] < 0)
                    continue;
                const int candidateHandle = (index << 8) | (uint8_t)map[index];
                int candidateModel = 0;
                if (!IsEmptyConvoyVehicle(candidateHandle, candidateModel))
                    continue;

                const bool priorityModel = IsPriorityConvoyVehicleModel(candidateModel);
                if ((pass == 0 && candidateModel != preferredModel) ||
                    (pass == 1 && (!priorityModel || candidateModel == preferredModel)) ||
                    (pass == 2 && priorityModel))
                    continue;

                Vec3 position{};
                ScriptCommand(0x00AA)
                    .I(candidateHandle)
                    .Out(reinterpret_cast<int32_t*>(&position.x))
                    .Out(reinterpret_cast<int32_t*>(&position.y))
                    .Out(reinterpret_cast<int32_t*>(&position.z))
                    .Run();
                const float distanceSquared = DistanceSquared(origin, position);
                if (distanceSquared < bestScore)
                {
                    bestScore = distanceSquared;
                    bestHandle = candidateHandle;
                    bestModel = candidateModel;
                }
            }
            if (bestHandle >= 0)
            {
                vehicleHandle = bestHandle;
                vehicleModel = bestModel;
                return true;
            }
        }
        return false;
    }

    void RetireOwnedConvoyVehicle(int vehicleHandle)
    {
        if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle))
            return;
        if (std::find(g_convoyRetiredVehicleHandles.begin(),
            g_convoyRetiredVehicleHandles.end(), vehicleHandle) ==
            g_convoyRetiredVehicleHandles.end())
            g_convoyRetiredVehicleHandles.push_back(vehicleHandle);
    }

    void CleanupRetiredConvoyVehicles()
    {
        for (size_t i = 0; i < g_convoyRetiredVehicleHandles.size();)
        {
            const int vehicleHandle = g_convoyRetiredVehicleHandles[i];
            if (!g_getVehicle || !g_getVehicle(vehicleHandle))
            {
                g_convoyRetiredVehicleHandles.erase(g_convoyRetiredVehicleHandles.begin() + i);
                continue;
            }

            bool occupied = GetVehicleDriverHandle(vehicleHandle) >= 0;
            const int passengerCapacity = GetVehiclePassengerCapacity(vehicleHandle);
            for (int seat = 0; !occupied && seat < passengerCapacity; ++seat)
            {
                int passengerHandle = -1;
                ScriptCommand(0x0432).I(vehicleHandle).I(seat).Out(&passengerHandle).Run();
                if (passengerHandle >= 0)
                    occupied = true;
            }
            if (occupied)
            {
                ++i;
                continue;
            }

            ScriptCommand(0x00A6).I(vehicleHandle).Run();
            WriteLog("INFO", "Removed retired Police AI escort vehicle after its occupants exited. vehicle=%d.",
                vehicleHandle);
            g_convoyRetiredVehicleHandles.erase(g_convoyRetiredVehicleHandles.begin() + i);
        }
    }

    void DeleteConvoyCruisers()
    {
        for (const ConvoyCruiser& unit : g_convoyCruisers)
        {
            if (unit.ownedVehicle)
            {
                RetireOwnedConvoyVehicle(unit.vehicleHandle);
                WriteLog("INFO", "Retiring Police AI-created escort vehicle until it is empty. officer=%d vehicle=%d.",
                    unit.officerHandle, unit.vehicleHandle);
            }
            else
            {
                WriteLog("INFO", "Releasing borrowed police vehicle assignment without deleting the world vehicle. officer=%d vehicle=%d.",
                    unit.officerHandle, unit.vehicleHandle);
            }
        }
        g_convoyCruisers.clear();
        g_convoyRiders.clear();
        g_convoyPendingOfficerHandles.clear();
        g_convoyExitStates.clear();
        g_convoyDismountStates.clear();
        g_convoyBlockedVehicleHandles.clear();
        g_convoyPlayerDriving = false;
        g_playerTrail.clear();
        g_playerLastSampleMs = 0;
        g_playerSpeed = 0.0f;
        g_convoyModeActive = false;
        g_convoyForceAll = false;
        g_convoyPoolWarning = false;
        g_convoyLastModelRequestMs = 0;
        g_convoyNextSpawnAtMs = 0;
        g_convoyNextHoldAtMs = 0;
        g_convoyNextFormationSlot = 0;
    }

    void UpdateBackupConvoy(void* player, uint64_t now)
    {
        CleanupRetiredConvoyVehicles();
        if (!player)
            return;

        // Officers only seek or board escort vehicles while the player is
        // actually driving. On foot, they remain in normal Follow mode.
        if (g_convoyForceAll && player)
        {
            int queuePlayerHandle = -1;
            int queueVehicleHandle = -1;
            int queueVehicleModel = 0;
            int queueVehicleDriver = -1;
            bool queueIsBike = false;
            const bool playerDrivingForQueue = ResolvePlayerDrivingVehicle(player,
                queuePlayerHandle, queueVehicleHandle, queueVehicleModel,
                queueVehicleDriver, queueIsBike);
            if (playerDrivingForQueue)
            {
                for (int handle : g_officers)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                        GetPedVehicleHandle(handle) < 0)
                        QueueConvoyOfficer(handle);
                }
            }
        }

        if (!g_convoyModeActive && g_convoyPendingOfficerHandles.empty() && g_convoyCruisers.empty())
            return;

        // The action handler uses this same resolver before activating convoy
        // mode. Keep both paths identical to prevent accepted-button/frozen-team
        // mismatches after vehicle transitions.
        int playerHandle = -1;
        int playerVehicleHandle = -1;
        int playerVehicleModel = 0;
        int playerVehicleDriver = -1;
        bool playerIsOnBike = false;
        const bool playerDriving = ResolvePlayerDrivingVehicle(player,
            playerHandle, playerVehicleHandle, playerVehicleModel,
            playerVehicleDriver, playerIsOnBike);
        g_convoyPlayerDriving = playerDriving;
        // Officers who have not found an escort car must keep moving toward
        // the player. Standing them still here caused them to be left behind,
        // then the original response van drove to the player and dropped them
        // off at the dispatch arrival point.
        if (g_convoyModeActive && playerDriving && now >= g_convoyNextHoldAtMs)
        {
            for (int handle : g_convoyPendingOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                    GetPedVehicleHandle(handle) < 0)
                {
                    ScriptCommand(0x05D9).I(handle).I(playerHandle).I(2500).F(1.5f).Run();
                    WriteLog("INFO", "USE CRUISER pending officer continues on-foot pursuit until an escort car is available. officer=%d player=%d.",
                        handle, playerHandle);
                }
            }
            g_convoyNextHoldAtMs = now + 2600;
        }

        const bool hasPlayerVehicle = playerVehicleHandle >= 0 &&
            g_getVehicle && g_getVehicle(playerVehicleHandle);
        static uint64_t lastPlayerVehicleDiagnosticMs = 0;
        if (!lastPlayerVehicleDiagnosticMs ||
            policeai::HasTimedOut(now, lastPlayerVehicleDiagnosticMs, 5000))
        {
            lastPlayerVehicleDiagnosticMs = now;
            WriteLog(playerDriving ? "INFO" : "WARN",
                "USE CRUISER vehicle-anchor diagnostic. player=%d ped_vehicle=%d selected_vehicle=%d vehicle_valid=%d model=%d driver=%d is_bike=%d driving=%d pending=%zu assigned=%zu pool_symbol=%d.",
                playerHandle, playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1,
                playerVehicleHandle, hasPlayerVehicle ? 1 : 0, playerVehicleModel,
                playerVehicleDriver, playerIsOnBike ? 1 : 0, playerDriving ? 1 : 0,
                g_convoyPendingOfficerHandles.size(), g_convoyCruisers.size(),
                g_vehiclePoolSlotAddress ? 1 : 0);
        }

        // Keep assigned escort drivers in their own vehicles when the player
        // gets out. Repeated forced dismounts caused the same officers to
        // abandon a working car and then board another one on the next drive.
        if (playerHandle >= 0 && GetPedVehicleHandle(playerHandle) < 0)
            g_convoyPlayerOutSinceMs = now;
        else
            g_convoyPlayerOutSinceMs = 0;

        // Escort officers must leave their current vehicle before a new escort
        // car can be created. Retry the native leave task if it is interrupted.
        for (int handle : g_convoyPendingOfficerHandles)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            const int occupiedVehicle = officer ? GetPedVehicleHandle(handle) : -1;
            auto state = std::find_if(g_convoyExitStates.begin(), g_convoyExitStates.end(),
                [handle](const ConvoyExitState& entry) { return entry.officerHandle == handle; });
            if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f || occupiedVehicle < 0)
            {
                if (state != g_convoyExitStates.end())
                    g_convoyExitStates.erase(state);
                continue;
            }
            if (state == g_convoyExitStates.end() ||
                policeai::HasTimedOut(now, state->lastIssuedAtMs, 2600))
            {
                ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
                if (state == g_convoyExitStates.end())
                    g_convoyExitStates.push_back({handle, now});
                else
                    state->lastIssuedAtMs = now;
                WriteLog("INFO", "Escort assignment waiting for officer to exit current vehicle. officer=%d vehicle=%d.",
                    handle, occupiedVehicle);
            }
        }

        // Keep passenger assignments up to date.
        for (size_t i = g_convoyRiders.size(); i-- > 0;)
        {
            ConvoyRider& rider = g_convoyRiders[i];
            const int handle = rider.officerHandle;
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
            {
                g_convoyRiders.erase(g_convoyRiders.begin() + i);
                continue;
            }
            const bool carHasDriver = std::any_of(g_convoyCruisers.begin(), g_convoyCruisers.end(),
                [&rider](const ConvoyCruiser& unit) { return unit.vehicleHandle == rider.vehicleHandle; });
            const bool seated = GetPedVehicleHandle(handle) == rider.vehicleHandle;
            if (seated)
                rider.boarded = true;
            const bool failed = !seated &&
                (rider.boarded || policeai::HasTimedOut(now, rider.startedAtMs, 20000));
            if (!carHasDriver || failed)
            {
                if (!seated)
                    ScriptCommand(0x05E1).I(handle).Run(); // clear the old entry task
                g_convoyRiders.erase(g_convoyRiders.begin() + i);
                QueueConvoyOfficer(handle); // find another seat or car
            }
        }

        if (!playerDriving)
        {
            // USE CRUISER is a driving-only transport mode. When the player
            // exits, escort drivers and passengers leave their borrowed cars
            // and return to the ordinary on-foot Follow controller.
            auto orderDismount = [&](int officerHandle)
            {
                void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
                if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                {
                    g_convoyDismountStates.erase(std::remove_if(g_convoyDismountStates.begin(),
                        g_convoyDismountStates.end(),
                        [officerHandle](const ConvoyExitState& state) {
                            return state.officerHandle == officerHandle;
                        }), g_convoyDismountStates.end());
                    return true;
                }
                if (GetPedVehicleHandle(officerHandle) < 0)
                {
                    g_convoyDismountStates.erase(std::remove_if(g_convoyDismountStates.begin(),
                        g_convoyDismountStates.end(),
                        [officerHandle](const ConvoyExitState& state) {
                            return state.officerHandle == officerHandle;
                        }), g_convoyDismountStates.end());
                    return true;
                }

                auto state = std::find_if(g_convoyDismountStates.begin(),
                    g_convoyDismountStates.end(),
                    [officerHandle](const ConvoyExitState& entry) {
                        return entry.officerHandle == officerHandle;
                    });
                if (state == g_convoyDismountStates.end() ||
                    policeai::HasTimedOut(now, state->lastIssuedAtMs, 2600))
                {
                    ScriptCommand(0x0633).I(officerHandle).Run(); // TASK_LEAVE_ANY_CAR
                    if (state == g_convoyDismountStates.end())
                        g_convoyDismountStates.push_back({officerHandle, now});
                    else
                        state->lastIssuedAtMs = now;
                    WriteLog("INFO", "USE CRUISER dismount issued. officer=%d vehicle=%d. Returning to on-foot Follow mode.",
                        officerHandle, GetPedVehicleHandle(officerHandle));
                }
                return false;
            };

            for (size_t i = g_convoyRiders.size(); i-- > 0;)
            {
                const int officerHandle = g_convoyRiders[i].officerHandle;
                if (orderDismount(officerHandle))
                    g_convoyRiders.erase(g_convoyRiders.begin() + i);
            }
            for (size_t i = g_convoyCruisers.size(); i-- > 0;)
            {
                const ConvoyCruiser& unit = g_convoyCruisers[i];
                if (orderDismount(unit.officerHandle))
                {
                    if (unit.ownedVehicle)
                        RetireOwnedConvoyVehicle(unit.vehicleHandle);
                    WriteLog("INFO", "USE CRUISER officer released to on-foot Follow mode. officer=%d vehicle=%d.",
                        unit.officerHandle, unit.vehicleHandle);
                    g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                }
            }
            return;
        }

        // If the player gets back into a vehicle before an exit task completes,
        // cancel any still-pending dismount task so the escort can resume.
        for (const ConvoyExitState& state : g_convoyDismountStates)
        {
            if (GetPedVehicleHandle(state.officerHandle) >= 0)
                ScriptCommand(0x05E1).I(state.officerHandle).Run();
        }
        g_convoyDismountStates.clear();

        Vec3 playerPosition{};
        ScriptCommand(0x00AA)
            .I(playerVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&playerPosition.x))
            .Out(reinterpret_cast<int32_t*>(&playerPosition.y))
            .Out(reinterpret_cast<int32_t*>(&playerPosition.z))
            .Run();
        float headingDegrees = 0.0f;
        ScriptCommand(0x0174).I(playerVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&headingDegrees)).Run();
        const float heading = headingDegrees * 0.0174532925f;
        // GTA SA heading zero points along +Y. Match CVector's native
        // heading basis so rear, left, and right formation slots are correct.
        const float forwardX = -std::sin(heading);
        const float forwardY = std::cos(heading);

        // Track the player's speed and path. Escorts aim at points on that
        // path, which is known to be drivable.
        if (!g_playerLastSampleMs || now - g_playerLastSampleMs >= 250)
        {
            const float moved = std::sqrt(DistanceSquared(playerPosition, g_playerLastSample));
            const uint64_t elapsed = now - g_playerLastSampleMs;
            if (g_playerLastSampleMs && elapsed < 2000 && moved < 40.0f)
                g_playerSpeed = g_playerSpeed * 0.5f + (moved * 1000.0f / elapsed) * 0.5f;
            else
            {
                g_playerSpeed = 0.0f;
                g_playerTrail.clear(); // teleport or long pause
            }
            g_playerLastSample = playerPosition;
            g_playerLastSampleMs = now;
        }
        if (g_playerTrail.empty() || DistanceSquared(g_playerTrail.back(), playerPosition) >= 9.0f)
        {
            g_playerTrail.push_back(playerPosition);
            if (g_playerTrail.size() > 100)
                g_playerTrail.erase(g_playerTrail.begin());
        }

        for (size_t i = 0; i < g_convoyCruisers.size();)
        {
            ConvoyCruiser& unit = g_convoyCruisers[i];
            void* driver = g_getPed ? g_getPed(unit.officerHandle) : nullptr;
            void* car = g_getVehicle ? g_getVehicle(unit.vehicleHandle) : nullptr;
            if (!driver || !car || *(float*)((uint8_t*)driver + kPedHealth) <= 0.0f)
            {
                WriteLog("WARN", "Removing invalid borrowed police vehicle assignment. driver=%d vehicle=%d.",
                    unit.officerHandle, unit.vehicleHandle);
                g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                continue;
            }

            if (unit.boarding)
            {
                const int currentDriver = GetVehicleDriverHandle(unit.vehicleHandle);
                if (currentDriver >= 0 && currentDriver != unit.officerHandle)
                {
                    WriteLog("WARN", "Available police vehicle was taken before officer boarded. officer=%d vehicle=%d driver=%d. Releasing assignment.",
                        unit.officerHandle, unit.vehicleHandle, currentDriver);
                    const int releasedOfficer = unit.officerHandle;
                    g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                    QueueConvoyOfficer(releasedOfficer);
                    continue;
                }
                if (GetPedVehicleHandle(unit.officerHandle) == unit.vehicleHandle &&
                    currentDriver == unit.officerHandle)
                {
                    unit.boarding = false;
                    unit.lastOrderMs = 0;
                    WriteLog("INFO", "Backup officer entered an available world vehicle. officer=%d vehicle=%d model=%d.",
                        unit.officerHandle, unit.vehicleHandle, unit.vehicleModel);
                }
                else
                {
                    if (policeai::HasTimedOut(now, unit.boardingStartedAtMs, 33000))
                    {
                        WriteLog("WARN", "Officer could not enter the cruiser. Trying another. officer=%d vehicle=%d.",
                            unit.officerHandle, unit.vehicleHandle);
                        const int releasedOfficer = unit.officerHandle;
                        g_convoyBlockedVehicleHandles.push_back(unit.vehicleHandle);
                        if (unit.ownedVehicle)
                            RetireOwnedConvoyVehicle(unit.vehicleHandle);
                        g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                        ScriptCommand(0x05E1).I(releasedOfficer).Run(); // clear the stuck task
                        QueueConvoyOfficer(releasedOfficer);
                        continue;
                    }
                    if (!unit.lastOrderMs || now - unit.lastOrderMs >= 16000)
                    {
                        ScriptCommand(0x020A).I(unit.vehicleHandle).I(1).Run(); // unlock
                        ScriptCommand(0x05CB).I(unit.officerHandle).I(unit.vehicleHandle).I(15000).Run();
                        unit.lastOrderMs = now;
                        WriteLog("INFO", "Issued or retried TASK_ENTER_CAR_AS_DRIVER for available police vehicle. officer=%d vehicle=%d model=%d.",
                            unit.officerHandle, unit.vehicleHandle, unit.vehicleModel);
                    }
                    ++i;
                    continue;
                }
            }
            else if (GetPedVehicleHandle(unit.officerHandle) != unit.vehicleHandle ||
                GetVehicleDriverHandle(unit.vehicleHandle) != unit.officerHandle)
            {
                WriteLog("WARN", "Escort officer is no longer driving assigned cruiser. driver=%d vehicle=%d.",
                    unit.officerHandle, unit.vehicleHandle);
                g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                continue;
            }

            // Rank cars by how close they already are, so none has to overtake.
            auto carDistance = [&playerPosition](int vehicleHandle)
            {
                Vec3 position{};
                ScriptCommand(0x00AA).I(vehicleHandle)
                    .Out(reinterpret_cast<int32_t*>(&position.x))
                    .Out(reinterpret_cast<int32_t*>(&position.y))
                    .Out(reinterpret_cast<int32_t*>(&position.z))
                    .Run();
                return DistanceSquared(position, playerPosition);
            };
            const float ownDistance = carDistance(unit.vehicleHandle);
            size_t rank = 0;
            for (size_t o = 0; o < g_convoyCruisers.size(); ++o)
            {
                if (o == i || g_convoyCruisers[o].boarding)
                    continue;
                const float otherDistance = carDistance(g_convoyCruisers[o].vehicleHandle);
                if (otherDistance < ownDistance || (otherDistance == ownDistance && o < i))
                    ++rank;
            }

            // Stopped players always get a single-file line.
            const bool singleFile = g_convoySingleFile || g_playerSpeed < 2.0f;
            const int slot = (int)(rank % 3);
            const float backDistance = singleFile
                ? 7.5f + (float)rank * 7.0f
                : 7.5f + (float)(rank / 3) * 14.0f + (slot == 2 ? 7.0f : 0.0f);
            const float lateralDistance = singleFile || slot == 2 ? 0.0f
                : slot == 0 ? -3.5f : 3.5f;

            // Walk back along the player's path to this slot's distance.
            Vec3 anchor = playerPosition;
            float dirX = forwardX, dirY = forwardY, walked = 0.0f;
            for (size_t t = g_playerTrail.size(); t-- > 0 && walked < backDistance;)
            {
                const float dx = anchor.x - g_playerTrail[t].x;
                const float dy = anchor.y - g_playerTrail[t].y;
                const float step = std::sqrt(dx * dx + dy * dy);
                if (step < 0.5f)
                    continue;
                dirX = dx / step;
                dirY = dy / step;
                walked += step;
                anchor = g_playerTrail[t];
            }
            if (walked < backDistance)
            {
                anchor.x -= dirX * (backDistance - walked);
                anchor.y -= dirY * (backDistance - walked);
            }
            const Vec3 target{anchor.x + dirY * lateralDistance,
                anchor.y - dirX * lateralDistance, anchor.z};

            Vec3 carPosition{};
            ScriptCommand(0x00AA).I(unit.vehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&carPosition.x))
                .Out(reinterpret_cast<int32_t*>(&carPosition.y))
                .Out(reinterpret_cast<int32_t*>(&carPosition.z))
                .Run();
            float carDegrees = 0.0f;
            ScriptCommand(0x0174).I(unit.vehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&carDegrees)).Run();
            const float carX = -std::sin(carDegrees * 0.0174532925f);
            const float carY = std::cos(carDegrees * 0.0174532925f);

            // Is the player or another escort directly in front of this car?
            auto inFront = [&](const Vec3& other)
            {
                const float dx = other.x - carPosition.x;
                const float dy = other.y - carPosition.y;
                const float ahead = dx * carX + dy * carY;
                const float side = std::fabs(dx * carY - dy * carX);
                return ahead > 0.0f && ahead < 6.5f && side < 2.2f;
            };
            bool carAhead = inFront(playerPosition);
            for (const ConvoyCruiser& other : g_convoyCruisers)
            {
                if (carAhead || other.officerHandle == unit.officerHandle || other.boarding)
                    continue;
                Vec3 otherPosition{};
                ScriptCommand(0x00AA).I(other.vehicleHandle)
                    .Out(reinterpret_cast<int32_t*>(&otherPosition.x))
                    .Out(reinterpret_cast<int32_t*>(&otherPosition.y))
                    .Out(reinterpret_cast<int32_t*>(&otherPosition.z))
                    .Run();
                carAhead = inFront(otherPosition);
            }

            const bool waitingForRiders = std::any_of(g_convoyRiders.begin(), g_convoyRiders.end(),
                [&unit, now](const ConvoyRider& rider) {
                    return rider.vehicleHandle == unit.vehicleHandle && !rider.boarded &&
                        !policeai::HasTimedOut(now, rider.startedAtMs, 12000);
                });
            const float speed = waitingForRiders ? 0.0f : policeai::EscortCruiseSpeed(g_playerSpeed,
                std::sqrt(DistanceSquared(carPosition, target)),
                std::sqrt(DistanceSquared(carPosition, playerPosition)),
                backDistance, carAhead);

            const bool targetMoved = !unit.taskIssued ||
                DistanceSquared(target, unit.lastTarget) >= 36.0f;
            const bool orderDue = !unit.lastOrderMs || now - unit.lastOrderMs >= 2500;
            const bool orderExpired = !unit.lastOrderMs || now - unit.lastOrderMs >= 8000;
            if (!waitingForRiders && ((targetMoved && orderDue) || orderExpired))
            {
                ScriptCommand(0x05D1)
                    .I(unit.officerHandle)
                    .I(unit.vehicleHandle)
                    .F(target.x)
                    .F(target.y)
                    .F(target.z)
                    .F(speed)
                    .I(0)
                    .I(unit.vehicleModel)
                    .I(kBackupConvoyDrivingStyle)
                    .Run();
                unit.lastTarget = target;
                unit.lastOrderMs = now;
                unit.taskIssued = true;
            }
            ScriptCommand(0x00AD).I(unit.vehicleHandle).F(speed).Run(); // SET_CAR_CRUISE_SPEED
            ++i;
        }

        if (g_convoyPendingOfficerHandles.empty() || now < g_convoyNextSpawnAtMs)
            return;

        int pendingIndex = -1;
        int officerHandle = -1;
        for (size_t i = 0; i < g_convoyPendingOfficerHandles.size(); ++i)
        {
            const int candidateHandle = g_convoyPendingOfficerHandles[i];
            void* candidate = g_getPed ? g_getPed(candidateHandle) : nullptr;
            if (!candidate || *(float*)((uint8_t*)candidate + kPedHealth) <= 0.0f)
            {
                g_convoyPendingOfficerHandles.erase(g_convoyPendingOfficerHandles.begin() + i);
                --i;
                continue;
            }
            if (GetPedVehicleHandle(candidateHandle) == playerVehicleHandle)
            {
                g_convoyPendingOfficerHandles.erase(g_convoyPendingOfficerHandles.begin() + i);
                --i;
                continue;
            }
            if (GetPedVehicleHandle(candidateHandle) >= 0)
                continue;
            pendingIndex = (int)i;
            officerHandle = candidateHandle;
            break;
        }
        if (pendingIndex < 0)
            return;

        void* pendingOfficer = g_getPed ? g_getPed(officerHandle) : nullptr;

        // Fill passenger seats in escort cars that already have a driver.
        for (const ConvoyCruiser& unit : g_convoyCruisers)
        {
            if (!pendingOfficer || !g_getVehicle || !g_getVehicle(unit.vehicleHandle))
                continue;
            Vec3 carPosition{};
            ScriptCommand(0x00AA).I(unit.vehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&carPosition.x))
                .Out(reinterpret_cast<int32_t*>(&carPosition.y))
                .Out(reinterpret_cast<int32_t*>(&carPosition.z))
                .Run();
            if (DistanceSquared(PedPosition(pendingOfficer), carPosition) > 1600.0f)
                continue;
            const int capacity = GetVehiclePassengerCapacity(unit.vehicleHandle);
            for (int seat = 0; seat < capacity; ++seat)
            {
                const bool reserved = std::any_of(g_convoyRiders.begin(), g_convoyRiders.end(),
                    [&unit, seat](const ConvoyRider& rider) {
                        return rider.vehicleHandle == unit.vehicleHandle && rider.seat == seat;
                    });
                if (reserved || !IsVehiclePassengerSeatFree(unit.vehicleHandle, seat))
                    continue;
                ScriptCommand(0x020A).I(unit.vehicleHandle).I(1).Run();
                ScriptCommand(0x05CA).I(officerHandle).I(unit.vehicleHandle).I(15000).I(seat).Run();
                g_convoyRiders.push_back({officerHandle, unit.vehicleHandle, seat, now, false});
                g_convoyPendingOfficerHandles.erase(g_convoyPendingOfficerHandles.begin() + pendingIndex);
                g_convoyNextSpawnAtMs = now + 600;
                WriteLog("INFO", "Officer joining escort car as passenger. officer=%d vehicle=%d seat=%d.",
                    officerHandle, unit.vehicleHandle, seat);
                return;
            }
        }

        const int pendingPedModel = pendingOfficer ?
            *(int16_t*)((uint8_t*)pendingOfficer + kPedModel) : kLAPD1Model;
        const int preferredVehicleModel = pendingPedModel == 285 ? kSWATEnforcerModel :
            pendingPedModel == 286 ? kFBIRancherModel : kLAPDCruiserModel;

        int availableVehicleHandle = -1;
        int availableVehicleModel = 0;
        const int formationSlot = g_convoyNextFormationSlot;
        const bool createdEscortVehicle = false;
        if (!FindNearbyAvailablePoliceVehicle(playerPosition, preferredVehicleModel,
                availableVehicleHandle, availableVehicleModel))
        {
            // Only existing empty police vehicles are used; none are created.
            g_convoyNextSpawnAtMs = now + 2000;
            if (!g_convoyPoolWarning)
            {
                g_convoyPoolWarning = true;
                Toast("Police AI: no unoccupied civilian vehicle nearby. Officers are waiting.");
                WriteLog("INFO", "No unoccupied civilian vehicle within range. officer=%d pending=%zu.",
                    officerHandle, g_convoyPendingOfficerHandles.size());
            }
            return;
        }

        // Reserve the vehicle before issuing the entry task so another queued
        // officer cannot be assigned the same parked or newly-created car.
        g_convoyCruisers.push_back({
            officerHandle, availableVehicleHandle, availableVehicleModel,
            formationSlot, now, {}, false, true, createdEscortVehicle
        });
        ScriptCommand(0x0519).I(availableVehicleHandle).I(0).Run();
        g_convoyCruisers.back().boardingStartedAtMs = now;
        ScriptCommand(0x020A).I(availableVehicleHandle).I(1).Run(); // borrowed cruisers may be locked
        ScriptCommand(0x05CB).I(officerHandle).I(availableVehicleHandle).I(15000).Run();
        g_convoyPendingOfficerHandles.erase(g_convoyPendingOfficerHandles.begin() + pendingIndex);
        ++g_convoyNextFormationSlot;
        g_convoyPoolWarning = false;
        g_convoyNextSpawnAtMs = now + 1800;
        WriteLog("INFO", "Assigned backup officer to available world vehicle. officer=%d ped_model=%d vehicle_model=%d vehicle=%d formation_slot=%d created=%d remaining_pending=%zu.",
            officerHandle, pendingPedModel, availableVehicleModel, availableVehicleHandle,
            formationSlot, createdEscortVehicle ? 1 : 0, g_convoyPendingOfficerHandles.size());
        Toast("Found an unoccupied civilian vehicle. Officer is taking the wheel.");
    }

    void UpdateBackupSpawning(void* player, uint64_t now)
    {
        if (!player)
            return;
        if (g_pendingBackup <= 0 && g_backupVehicleHandle < 0 &&
            !g_backupRequestQueue.empty() && *(int8_t*)((uint8_t*)player + kPedArea) == 0)
        {
            const BackupRequest request = g_backupRequestQueue.front();
            g_backupRequestQueue.pop_front();
            g_pendingBackup = request.requestedCount;
            // SWAT now uses the same ground-response path as other agencies.
            // Four model-285 officers ride in an Enforcer (model 427).
            g_backupRequestedCount = request.agency == BackupAgency::SWAT ? 4 : request.requestedCount;
            g_backupAgency = request.agency;
            g_backupIsHelicopter = false;
            g_swatDeploymentPending = false;
            g_backupPedModel = request.agency == BackupAgency::SWAT ? 285 :
                request.agency == BackupAgency::FBI ? 286 :
                request.agency == BackupAgency::Military ? kMilitarySoldierModel : kLAPD1Model;
            g_backupVehicleModel = request.agency == BackupAgency::SWAT ? 427 :
                request.agency == BackupAgency::FBI ? 490 :
                request.agency == BackupAgency::Military ? kMilitaryPatriotModel : 596;
            g_lastBackupModelRequestMs = 0;
            g_lastBackupOrderMs = 0;
            g_backupSpawnedAtMs = 0;
            g_backupArrivalHandled = false;
            g_backupArrivalHandledAtMs = 0;
            g_backupArrivalNodeValid = false;
            g_backupDriveTaskIssued = false;
            g_backupTransportMode = BackupTransportMode::AwaitingChoice;
            g_backupChoiceDeadlineAtMs = 0;
            g_backupPatrolWanderIssued = false;
            g_backupArrivalExitIssuedHandles.clear();
            g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
            g_rideAlongPendingHandles.clear();
            g_rideAlongPendingSeats.clear();
            g_rideAlongPendingSinceMs.clear();
            g_rideAlongBoardedHandles.clear();
            g_rideAlongAttemptedHandles.clear();
            g_rideAlongVehicleHandle = -1;
            g_rideAlongPlayerExited = false;
            g_rideAlongNextExitTaskAtMs = 0;
            g_followFootstepsIssuedHandles.clear();
            g_lastRideAlongOrderMs = 0;
            g_swatRappellersCreated = 0;
            g_backupRappelReleaseAtMs = 0;
            g_swatKnownPedHandles.clear();
            g_swatHelicopterLeaving = false;
            g_swatHeliLeaveStartedAtMs = 0;
            g_backupRappelHandles.clear();
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            g_mode = OfficerMode::Follow;
            g_lastOrderMs = 0;
            WriteLog("INFO", "Starting next queued backup dispatch. agency=%d remaining_queue=%zu.",
                (int)g_backupAgency, g_backupRequestQueue.size());
        }
        if (g_pendingBackup <= 0 || g_backupVehicleHandle >= 0)
            return;
        if (*(int8_t*)((uint8_t*)player + kPedArea) != 0)
        {
            Toast("Police vehicle backup is available outdoors only.");
            g_pendingBackup = 0;
            return;
        }
        if (!VehiclePoolHasRoom() || !PedPoolHasRoom())
        {
            if (!g_poolWarning)
            {
                Toast("Police AI: not enough world space for a backup vehicle and its officers.");
                g_poolWarning = true;
            }
            return;
        }

        const int carModel = g_backupVehicleModel;
        if (!ScriptCommand(0x0248).I(carModel).Run())
        {
            if (now - g_lastBackupModelRequestMs >= 1000)
            {
                ScriptCommand(0x0247).I(carModel).Run();
                g_lastBackupModelRequestMs = now;
            }
            return;
        }
        if (!ScriptCommand(0x0248).I(g_backupPedModel).Run())
        {
            if (now - g_lastBackupModelRequestMs >= 1000)
            {
                ScriptCommand(0x0247).I(g_backupPedModel).Run();
                g_lastBackupModelRequestMs = now;
            }
            return;
        }
        const int requiredWeaponModel = g_backupAgency == BackupAgency::SWAT ? kMicroSmgWeaponModel :
            g_backupAgency == BackupAgency::Military ? kM4WeaponModel : 0;
        if (requiredWeaponModel > 0 && !ScriptCommand(0x0248).I(requiredWeaponModel).Run())
        {
            if (now - g_lastBackupModelRequestMs >= 1000)
            {
                ScriptCommand(0x0247).I(requiredWeaponModel).Run();
                g_lastBackupModelRequestMs = now;
            }
            return;
        }

        const Vec3 origin = PedPosition(player);
        const float playerHeading = *(float*)((uint8_t*)player + 0x6C4);
        Vec3 spawn{};
        float spawnHeading = 0.0f;
        const bool spawnFound = g_backupIsHelicopter
            ? FindBackupHelicopterSpawn(origin, playerHeading, spawn, spawnHeading)
            : FindBackupRoadSpawn(origin, playerHeading, spawn, spawnHeading);
        if (!spawnFound)
        {
            Toast(g_backupIsHelicopter
                ? "No safe off-screen air spawn was found. Move to an open area and request SWAT again."
                : "No off-screen road path was found. Move to an open road and call backup again.");
            const bool failedHelicopterSpawn = g_backupIsHelicopter;
            g_pendingBackup = 0;
            g_swatDeploymentPending = false;
            g_backupIsHelicopter = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            WriteLog("WARN", "Backup dispatch cancelled because no valid off-screen %s spawn was found.",
                failedHelicopterSpawn ? "helicopter" : "road-node");
            return;
        }

        int carHandle = -1;
        const float spawnHeight = 0.0f;
        ScriptCommand(0x00A5)
            .I(carModel)
            .F(spawn.x)
            .F(spawn.y)
            .F(spawn.z + spawnHeight)
            .Out(&carHandle)
            .Run();
        void* car = carHandle >= 0 && g_getVehicle ? g_getVehicle(carHandle) : nullptr;
        if (!car)
        {
            Toast("Native police backup vehicle could not be created.");
            g_pendingBackup = 0;
            return;
        }

        // Script-created cars can inherit a locked-door state. Unlock before
        // officers begin their normal door-opening and enter-car tasks.
        ScriptCommand(0x020A).I(carHandle).I(1).Run(); // fully unlocked for player and NPC access
        ScriptCommand(0x0175).I(carHandle).F(spawnHeading).Run();
        if (g_backupAgency == BackupAgency::FBI)
            ScriptCommand(0x0229).I(carHandle).I(0).I(0).Run(); // black FBI Rancher
        if (!g_backupIsHelicopter)
            ScriptCommand(0x0428).I(carHandle).I(1).Run(); // keep ground-car AI off level transitions and stair paths
        else
            ScriptCommand(0x0825).I(carHandle).Run(); // native instant helicopter rotor start
        ScriptCommand(0x0397).I(carHandle).I(1).Run(); // siren on during emergency response

        // Reserve the pedestrian-pool safety margin for every occupant before
        // creating any managed peds. The stock Barracks has only two seats in
        // GTA SA, despite its large cargo body.
        const int vehicleOccupantCapacity = g_backupIsHelicopter ? 1 :
            std::min(g_pendingBackup, GetVehiclePassengerCapacity(carHandle) + 1);
        if (PedPoolFreeSlots() <= vehicleOccupantCapacity + kPedPoolKeepFree)
        {
            ScriptCommand(0x00A6).I(carHandle).Run();
            g_pendingBackup = 0;
            Toast("Backup cancelled. Not enough free pedestrian slots.");
            WriteLog("WARN", "Backup dispatch cancelled before ped creation to preserve the pedestrian-pool reserve. free_slots=%d required_occupants=%d reserve=%d.",
                PedPoolFreeSlots(), vehicleOccupantCapacity, kPedPoolKeepFree);
            return;
        }

        g_backupOfficerHandles.clear();
        g_backupPassengerSeats.clear();
        int driverHandle = -1;
        ScriptCommand(0x0129)
            .I(carHandle)
            .I(kBackupOfficerPedType)
            .I(g_backupPedModel)
            .Out(&driverHandle)
            .Run(); // CREATE_CHAR_INSIDE_CAR

        void* driver = driverHandle >= 0 && g_getPed ? g_getPed(driverHandle) : nullptr;
        if (!driver)
        {
            ScriptCommand(0x00A6).I(carHandle).Run();
            Toast("Native police backup driver could not be created.");
            g_pendingBackup = 0;
            return;
        }

        // The native create-inside-car opcode places the driver in the seat.
        // The SWAT pilot must remain an unarmed transport pilot. Giving the
        // model-285 driver the SWAT minigun loadout makes the helicopter engage
        // the player during its police-heli chase mission.
        if (!g_backupIsHelicopter)
            GrantBackupAgencyLoadout(driverHandle, g_backupAgency);
        ApplyBackupCombatProfile(driverHandle, g_backupAgency);
        g_officers.push_back(driverHandle);
        g_backupOfficerHandles.push_back(driverHandle);
        int created = 1;
        const int passengerLimit = 3; // Patriot has one driver and three passenger seats.
        const int passengerCount = g_backupIsHelicopter ? 0 :
            std::min(g_pendingBackup - 1,
                std::min(GetVehiclePassengerCapacity(carHandle), passengerLimit));
        for (int seat = 0; seat < passengerCount; ++seat)
        {
            int passengerHandle = -1;
            ScriptCommand(0x01C8)
                .I(carHandle)
                .I(kBackupOfficerPedType)
                .I(g_backupPedModel)
                .I(seat)
                .Out(&passengerHandle)
                .Run(); // CREATE_CHAR_AS_PASSENGER

            void* passenger = passengerHandle >= 0 && g_getPed ? g_getPed(passengerHandle) : nullptr;
            if (!passenger)
                continue;
            GrantBackupAgencyLoadout(passengerHandle, g_backupAgency);
            ApplyBackupCombatProfile(passengerHandle, g_backupAgency);
            // Native passenger creation already places this officer in the assigned seat.
            g_officers.push_back(passengerHandle);
            g_backupOfficerHandles.push_back(passengerHandle);
            g_backupPassengerSeats.push_back(seat);
            ++created;
        }

        g_backupVehicleHandle = carHandle;
        g_backupDriverHandle = driverHandle;
        if (g_backupAgency == BackupAgency::SWAT && created != 4)
        {
            WriteLog("ERROR", "SWAT Enforcer could not seat all four officers. created=%d capacity=%d. Cancelling incomplete dispatch.",
                created, GetVehiclePassengerCapacity(carHandle));
            for (int handle : g_backupOfficerHandles)
            {
                ScriptCommand(0x009B).I(handle).Run();
                g_officers.erase(std::remove(g_officers.begin(), g_officers.end(), handle), g_officers.end());
            }
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            ScriptCommand(0x00A6).I(carHandle).Run();
            g_pendingBackup = 0;
            g_backupRequestedCount = 0;
            g_backupVehicleHandle = -1;
            g_backupDriverHandle = -1;
            g_backupVehicleModel = 0;
            g_backupPedModel = kLAPD1Model;
            g_backupAgency = BackupAgency::LAPD;
            Toast("SWAT truck could not seat all four officers. Dispatch cancelled.");
            return;
        }
        g_swatTeamActive = g_backupAgency == BackupAgency::SWAT;
        g_backupArrivalNodeValid = FindClosestBackupRoadNode(origin, g_backupArrivalNode, spawnHeading, 18.0f);
        g_backupDriveTaskIssued = false;
        g_backupLastDriveTarget = {};
        g_backupRequestedCount = created;
        g_pendingBackup = 0;
        g_lastBackupOrderMs = 0;
        g_backupSpawnedAtMs = now;
        g_lastBackupEntryRetryMs = 0;
        g_backupArrivalHandled = false;
        g_lastBackupOrderMs = now;
        g_poolWarning = false;
        g_lastOrderMs = 0;
        if (g_backupAgency == BackupAgency::SWAT)
            Toast("SWAT Enforcer truck dispatched with four officers.");
        else if (g_backupAgency == BackupAgency::Military)
        {
            const int truckCapacity = GetVehiclePassengerCapacity(carHandle) + 1;
            char message[128] = {};
            std::snprintf(message, sizeof(message),
                "Military Patriot dispatched with %d/%d M4 soldiers.",
                created, truckCapacity);
            Toast(message);
        }
        else if (g_backupAgency == BackupAgency::FBI)
            Toast("FBI agents dispatched in a black FBI Rancher.");
        else
            Toast(created == 2
                ? "Two LAPD1 officers are responding in a patrol car."
                : created == 3
                    ? "Three LAPD1 officers are responding in a police vehicle."
                    : "Four LAPD1 officers are responding in a police vehicle.");
        WriteLog("INFO", "Native backup vehicle %d created with %d officers. agency=%d ped_model=%d vehicle_model=%d.",
            carHandle, created, (int)g_backupAgency, g_backupPedModel, g_backupVehicleModel);
    }

    void BeginSwatHelicopterDeparture(void* player, uint64_t now)
    {
        if (!player || !g_backupIsHelicopter || g_backupVehicleHandle < 0 || g_swatHelicopterLeaving)
            return;

        // Police-heli behavior deliberately fires its searchlight gun at the
        // player at 3+ wanted stars. Restore normal police behavior as soon as
        // this helicopter leaves its police mission for the departure waypoint.
        if (g_swatPoliceIgnorePlayerActive)
        {
            ScriptCommand(0x01F7).I(0).I(0).Run();
            g_swatPoliceIgnorePlayerActive = false;
        }

        void* pilot = g_backupDriverHandle >= 0 && g_getPed ? g_getPed(g_backupDriverHandle) : nullptr;
        if (!pilot || *(float*)((uint8_t*)pilot + kPedHealth) <= 0.0f)
        {
            const bool preserveOccupiedHelicopter =
                HasExternalVehicleOccupant(g_backupVehicleHandle);
            WriteLog("WARN", "SWAT rappellers are clear, but the pilot is unavailable. occupied=%d. %s",
                preserveOccupiedHelicopter ? 1 : 0,
                preserveOccupiedHelicopter ? "Preserving the helicopter without issuing an exit task." : "Removing the empty helicopter.");
            if (!preserveOccupiedHelicopter)
                ScriptCommand(0x00A6).I(g_backupVehicleHandle).Run();
            g_backupVehicleHandle = -1;
            g_backupDriverHandle = -1;
            g_backupVehicleModel = 0;
            g_backupPedModel = kLAPD1Model;
            g_backupIsHelicopter = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            g_backupSpawnedAtMs = 0;
            g_backupArrivalHandled = false;
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            g_backupRappelHandles.clear();
            g_swatDeploymentPending = false;
            return;
        }

        ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run();
        const Vec3 playerPosition = PedPosition(player);
        const float awayAngle = *(float*)((uint8_t*)player + 0x6C4) + 3.14159265f;
        g_swatHelicopterLeaveTarget = {
            playerPosition.x + std::cos(awayAngle) * 260.0f,
            playerPosition.y + std::sin(awayAngle) * 260.0f,            playerPosition.z + 55.0f
        };
        void* helicopter = g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr;
        if (helicopter)
        {
            // Original SCM HELI_GOTO_COORDS (1186 / 0x04A2) performs the same
            // CAutomobile::TellHeliToGoToCoors operation without a direct C++ ABI call.
            ScriptCommand(0x04A2)
                .I(g_backupVehicleHandle)
                .F(g_swatHelicopterLeaveTarget.x)
                .F(g_swatHelicopterLeaveTarget.y)
                .F(g_swatHelicopterLeaveTarget.z)
                .F(45.0f)
                .F(65.0f)
                .Run();
        }
        else
        {
            const bool preserveOccupiedHelicopter =
                HasExternalVehicleOccupant(g_backupVehicleHandle);
            WriteLog("ERROR", "Native SWAT helicopter flight function is unavailable. occupied=%d. %s",
                preserveOccupiedHelicopter ? 1 : 0,
                preserveOccupiedHelicopter ? "Preserving the externally occupied helicopter." : "Removing the empty helicopter to prevent it spinning near the player.");
            if (!preserveOccupiedHelicopter && g_backupVehicleHandle >= 0)
                ScriptCommand(0x00A6).I(g_backupVehicleHandle).Run();
            g_backupVehicleHandle = -1;
            g_backupDriverHandle = -1;
            g_backupVehicleModel = 0;
            g_backupPedModel = kLAPD1Model;
            g_backupIsHelicopter = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            g_backupSpawnedAtMs = 0;
            g_backupArrivalHandled = false;
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            g_backupRappelHandles.clear();
            g_swatDeploymentPending = false;
            g_swatHelicopterLeaving = false;
            g_swatHeliLeaveStartedAtMs = 0;
            Toast("SWAT helicopter flight control is unavailable. The empty helicopter was removed after deployment.");
            return;
        }
        g_swatHelicopterLeaving = true;
        g_swatHeliLeaveStartedAtMs = now;
        WriteLog("INFO", "SWAT Police Maverick ordered to depart toward a distant waypoint after rappel deployment.");
    }

    void UpdateBackupVehicle(void* player, uint64_t now)
    {
        if (g_backupVehicleHandle < 0 || !player)
            return;

        void* car = g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr;
        if (!car)
        {
            WriteLog("WARN", "Native backup vehicle became unavailable.");
            g_backupVehicleHandle = -1;
            if (g_backupIsHelicopter)
                g_swatDeploymentPending = false;
            g_backupDriverHandle = -1;
            g_backupVehicleModel = 0;
            g_backupPedModel = kLAPD1Model;
            g_backupIsHelicopter = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            g_backupSpawnedAtMs = 0;
            g_backupArrivalHandled = false;
            g_backupArrivalHandledAtMs = 0;
            g_backupArrivalNodeValid = false;
            g_backupDriveTaskIssued = false;
            g_backupPatrolWanderIssued = false;
            for (int handle : g_backupRappelHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f)
                    g_officers.push_back(handle);
            }
            g_backupRappelHandles.clear();
            g_backupArrivalExitIssuedHandles.clear();
            g_backupRappelReleaseAtMs = 0;
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            return;
        }

        if (g_swatHelicopterLeaving)
        {
            Vec3 heliPos{};
            ScriptCommand(0x00AA).I(g_backupVehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&heliPos.x))
                .Out(reinterpret_cast<int32_t*>(&heliPos.y))
                .Out(reinterpret_cast<int32_t*>(&heliPos.z)).Run();
            const float distanceSq = DistanceSquared(heliPos, PedPosition(player));
            if (distanceSq >= 25600.0f)
            {
                const bool preserveOccupiedHelicopter =
                    HasExternalVehicleOccupant(g_backupVehicleHandle);
                WriteLog("INFO", "SWAT Police Maverick departed deployment area. distance_sq=%.2f occupied=%d. %s",
                    distanceSq, preserveOccupiedHelicopter ? 1 : 0,
                    preserveOccupiedHelicopter ? "Preserving occupied helicopter." : "Removing empty helicopter.");
                if (!preserveOccupiedHelicopter)
                    ScriptCommand(0x00A6).I(g_backupVehicleHandle).Run();
                g_backupVehicleHandle = -1;
                g_backupDriverHandle = -1;
                g_backupVehicleModel = 0;
                g_backupPedModel = kLAPD1Model;
                g_backupIsHelicopter = false;
                g_backupAgency = BackupAgency::LAPD;
                g_backupRequestedCount = 0;
                g_backupSpawnedAtMs = 0;
                g_backupArrivalHandled = false;
                g_backupArrivalNodeValid = false;
                g_backupDriveTaskIssued = false;
                g_backupOfficerHandles.clear();
                g_backupRappelHandles.clear();
                g_backupPassengerSeats.clear();
                g_backupArrivalExitIssuedHandles.clear();
                g_swatHelicopterLeaving = false;
                g_swatHeliLeaveStartedAtMs = 0;
                g_swatDeploymentPending = false;
                Toast("SWAT helicopter has left the area. You can request more backup.");
            }
            else if (now - g_swatHeliLeaveStartedAtMs > 12000 && g_backupDriverHandle >= 0)
            {
                // Reissue the original SCM HELI_GOTO_COORDS command. This avoids
                // depending on a direct CAutomobile member-function ABI call.
                ScriptCommand(0x04A2)
                    .I(g_backupVehicleHandle)
                    .F(g_swatHelicopterLeaveTarget.x)
                    .F(g_swatHelicopterLeaveTarget.y)
                    .F(g_swatHelicopterLeaveTarget.z)
                    .F(45.0f)
                    .F(65.0f)
                    .Run();
                g_swatHeliLeaveStartedAtMs = now;
                WriteLog("WARN", "SWAT helicopter has not cleared the area yet. Reissuing its departure waypoint. distance_sq=%.2f.", distanceSq);
            }
            return;
        }

        if (g_swatRappellersCreated > 0 && g_backupRappelReleaseAtMs > 0 && now >= g_backupRappelReleaseAtMs)
        {
            // A deployment is not complete merely because every currently
            // tracked ped is grounded. The native helicopter starts with FOUR
            // SWAT occupants, so completion requires four distinct live peds
            // and four confirmed ground contacts.
            bool allLanded = g_backupRequestedCount == 4 &&
                g_swatRappellersCreated >= g_backupRequestedCount;
            int released = 0;
            int liveTracked = 0;
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            for (int handle : g_backupRappelHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                {
                    allLanded = false;
                    continue;
                }
                ++liveTracked;

                float heightAboveGround = 0.0f;
                const bool heightRead = ScriptCommand(0x0819).I(handle)
                    .Out(reinterpret_cast<int32_t*>(&heightAboveGround)).Run();
                // 2.5m was too permissive. It allowed the controller to replace
                // the rope task while the officer was still visibly descending.
                // Wait until near ground AND until the native abseil clip ends.
                const bool stillAbseiling = ScriptCommand(0x0611).I(handle).S("abseil").Run();
                if (!heightRead || heightAboveGround > 0.35f || stillAbseiling)
                {
                    allLanded = false;
                    continue;
                }

                if (!IsInVehicle(officer))
                {
                    const int oldPedType = *(int32_t*)((uint8_t*)officer + kPedType);
                    if (oldPedType != kBackupOfficerPedType)
                    {
                        *(int32_t*)((uint8_t*)officer + kPedType) = kBackupOfficerPedType;
                        WriteLog("INFO", "Converted fully landed SWAT officer from native COP ped type %d to managed mission type %d. officer=%d height=%.2f.",
                            oldPedType, kBackupOfficerPedType, handle, heightAboveGround);
                    }
                }

                if (std::find(g_officers.begin(), g_officers.end(), handle) == g_officers.end())
                    g_officers.push_back(handle);
                ++released;

                const bool followAlreadyIssued =
                    std::find(g_followFootstepsIssuedHandles.begin(),
                              g_followFootstepsIssuedHandles.end(), handle) !=
                    g_followFootstepsIssuedHandles.end();
                if (!IsInVehicle(officer) && playerHandle >= 0 && !followAlreadyIssued)
                {
                    ScriptCommand(0x0687).I(handle).Run();
                    GrantBackupAgencyLoadout(handle, BackupAgency::SWAT);
                    ApplyBackupCombatProfile(handle, BackupAgency::SWAT);
                    ScriptCommand(0x01B9).I(handle).I(kMicroSmgWeaponType).Run();
                    ScriptCommand(0x05D9).I(handle).I(playerHandle).I(2500).F(1.5f).Run();
                    g_followFootstepsIssuedHandles.push_back(handle);
                    WriteLog("INFO", "Released fully landed SWAT officer %d to follow the player. Micro SMG selected.", handle);
                }
            }

            const bool fourOfficersLanded =
                g_backupRequestedCount == 4 &&
                g_swatRappellersCreated >= 4 &&
                liveTracked >= 4 &&
                released >= 4;
            if (fourOfficersLanded && allLanded)
            {
                g_backupRappelReleaseAtMs = 0;
                g_swatDeploymentPending = false;
                g_mode = OfficerMode::Follow;
                g_suspectHandle = -1;
                g_followFootstepsIssuedHandles.clear();
                g_protectTaskIssuedHandles.clear();
                g_lastOrderMs = 0;

                BeginSwatHelicopterDeparture(player, now);
                WriteLog("INFO", "SWAT deployment complete. All four native rappellers are alive, grounded, and released. Grounded=%d tracked=%d requested=4. Maverick departure started.",
                    released, g_swatRappellersCreated);
                Toast("All four SWAT officers deployed. Police Maverick is leaving the area.");
            }
            else
            {
                // Never call a one-, two-, or three-officer partial team
                // complete and never send the helicopter away while the native
                // CHeli::SendDownSwat routine still has occupants aboard.
                if (now - g_lastSwatPoolDiagnosticMs >= 5000)
                {
                    g_lastSwatPoolDiagnosticMs = now;
                    WriteLog("INFO", "SWAT deployment still in progress. tracked=%d live_tracked=%d grounded=%d requested=4. Keeping Maverick on station.",
                        g_swatRappellersCreated, liveTracked, released);
                }
                g_backupRappelReleaseAtMs = now + 500;
            }
        }

        // USE CRUISER takes ownership of ground-backup transport. Do not let
        // the original dispatch van continue toward the player's moving
        // position and perform its normal arrival drop-off. Release its crew
        // immediately so each officer can follow on foot until assigned an
        // individual police/military escort vehicle.
        if (g_convoyModeActive && g_convoyForceAll && !g_backupIsHelicopter &&
            g_backupVehicleHandle >= 0)
        {
            g_backupArrivalHandled = true;
            g_backupArrivalHandledAtMs = now;
            g_backupArrivalNodeValid = false;
            g_backupDriveTaskIssued = false;
            g_backupPatrolWanderIssued = false;
            ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run();

            bool crewStillInside = false;
            for (int handle : g_backupOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
                    GetPedVehicleHandle(handle) != g_backupVehicleHandle)
                {
                    g_convoyDismountStates.erase(std::remove_if(g_convoyDismountStates.begin(),
                        g_convoyDismountStates.end(),
                        [handle](const ConvoyExitState& state) {
                            return state.officerHandle == handle;
                        }), g_convoyDismountStates.end());
                    continue;
                }

                crewStillInside = true;
                auto state = std::find_if(g_convoyDismountStates.begin(),
                    g_convoyDismountStates.end(),
                    [handle](const ConvoyExitState& entry) {
                        return entry.officerHandle == handle;
                    });
                if (state == g_convoyDismountStates.end() ||
                    policeai::HasTimedOut(now, state->lastIssuedAtMs, 2500))
                {
                    ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
                    if (state == g_convoyDismountStates.end())
                        g_convoyDismountStates.push_back({handle, now});
                    else
                        state->lastIssuedAtMs = now;
                    WriteLog("INFO", "USE CRUISER released response-vehicle occupant for individual escort assignment. officer=%d vehicle=%d.",
                        handle, g_backupVehicleHandle);
                }
            }

            if (!crewStillInside)
            {
                WriteLog("INFO", "USE CRUISER released original dispatch vehicle. Individual escort assignments now control ground backup.");
                g_backupVehicleHandle = -1;
                g_backupDriverHandle = -1;
                g_backupVehicleModel = 0;
                g_backupPedModel = kLAPD1Model;
                g_backupRequestedCount = 0;
                g_backupSpawnedAtMs = 0;
                g_backupArrivalHandled = false;
                g_backupArrivalNodeValid = false;
                g_backupDriveTaskIssued = false;
                g_backupOfficerHandles.clear();
                g_backupPassengerSeats.clear();
                g_backupArrivalExitIssuedHandles.clear();
                g_backupNextExitTaskAtMs = 0;
                g_backupArrivalHandledAtMs = 0;
                g_backupAgency = BackupAgency::LAPD;
                g_backupTransportMode = BackupTransportMode::PatrolCruiser;
            }
            return;
        }

        if (g_backupArrivalHandled)
        {
            if (!g_backupIsHelicopter)
            {
                // Keep the response vehicle and crew registered until the player
                // has chosen. For Ride With Me in the response vehicle, officers
                // remain seated and must not be treated as people who should exit.
                const bool awaitingTransportChoice =
                    g_backupTransportMode == BackupTransportMode::AwaitingChoice;
                const bool ridingInResponseVehicle =
                    g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                    g_rideAlongVehicleHandle == g_backupVehicleHandle;
                bool everyoneOut = !awaitingTransportChoice && !ridingInResponseVehicle;
                IssueBackupArrivalExitTasks(car);
                for (int handle : g_backupOfficerHandles)
                {
                    if (handle < 0 || ScriptCommand(0x0118).I(handle).Run())
                        continue;
                    if (GetPedVehicleHandle(handle) == g_backupVehicleHandle)
                        everyoneOut = false;
                }

                if (everyoneOut)
                {
                    const bool rideAlongStillActive =
                        g_backupTransportMode == BackupTransportMode::RideWithPlayer;
                    WriteLog("INFO", "All living ground backup officers exited. Dispatch vehicle tracking released. ride_along_active=%d.",
                        rideAlongStillActive ? 1 : 0);
                    g_backupVehicleHandle = -1; // leave the response cruiser parked in the world
                    g_backupDriverHandle = -1;
                    g_backupVehicleModel = 0;
                    g_backupPedModel = kLAPD1Model;
                    g_backupRequestedCount = 0;
                    g_backupSpawnedAtMs = 0;
                    g_backupArrivalHandled = false;
                    g_backupArrivalNodeValid = false;
                    g_backupDriveTaskIssued = false;
                    g_backupOfficerHandles.clear();
                    g_backupPassengerSeats.clear();
                    g_backupArrivalExitIssuedHandles.clear();
                    g_backupNextExitTaskAtMs = 0;
                    g_backupArrivalHandledAtMs = 0;
                    // Keep RideWithPlayer active after the crew leaves the
                    // response cruiser. UpdateAutomaticRideAlong still needs
                    // this mode to issue passenger-entry tasks in the player's
                    // different vehicle. PatrolCruiser has completed its choice.
                    if (!rideAlongStillActive)
                        g_backupTransportMode = BackupTransportMode::AwaitingChoice;
                    g_backupAgency = BackupAgency::LAPD;
                }
            }
            return;
        }

        const int currentDriverHandle = GetVehicleDriverHandle(g_backupVehicleHandle);
        if (currentDriverHandle >= 0 && currentDriverHandle != g_backupDriverHandle)
        {
            // A player or another pedestrian has taken the response vehicle's
            // driver seat. Stop issuing route/driver tasks so the mod never
            // fights manual or SA:COOP vehicle control.
            g_backupArrivalHandled = true;
            g_backupArrivalHandledAtMs = now;
            g_backupNextExitTaskAtMs = now;
            g_backupChoiceDeadlineAtMs = 0;
            g_backupArrivalNodeValid = false;
            g_backupDriveTaskIssued = false;
            g_backupLastDriveTarget = {};
            g_backupPatrolWanderIssued = false;
            if (g_backupIsHelicopter)
            {
                g_swatDeploymentPending = false;
                g_backupRappelReleaseAtMs = 0;
            }
            else
            {
                IssueBackupArrivalExitTasks(car);
            }
            WriteLog("INFO", "Backup vehicle driver changed from managed officer %d to external ped %d. Releasing route control.",
                g_backupDriverHandle, currentDriverHandle);
            Toast("Backup vehicle is now manually driven. Police AI will not take over its controls.");
            return;
        }

        void* driver = g_backupDriverHandle >= 0 && g_getPed ? g_getPed(g_backupDriverHandle) : nullptr;
        if (!driver || *(float*)((uint8_t*)driver + kPedHealth) <= 0.0f)
        {
            if (g_backupIsHelicopter)
            {
                // Never issue TASK_LEAVE_CAR to a SWAT helicopter occupant.
                // That task makes the officer jump from the aircraft.
                g_backupArrivalHandled = true;
                g_swatDeploymentPending = false;
                WriteLog("WARN", "SWAT helicopter pilot became unavailable. Deployment aborted without ejecting any helicopter occupants.");
                Toast("SWAT helicopter crew unavailable. No one was ordered to jump from the aircraft.");
                if (g_backupRappelHandles.empty())
                {
                    const bool preserveOccupiedHelicopter =
                        HasExternalVehicleOccupant(g_backupVehicleHandle);
                    if (preserveOccupiedHelicopter)
                        WriteLog("WARN", "Preserving occupied SWAT helicopter after pilot loss. vehicle=%d.", g_backupVehicleHandle);
                    else
                        ScriptCommand(0x00A6).I(g_backupVehicleHandle).Run();
                    g_backupVehicleHandle = -1;
                    g_backupDriverHandle = -1;
                    g_backupVehicleModel = 0;
                    g_backupPedModel = kLAPD1Model;
                    g_backupIsHelicopter = false;
                    g_backupAgency = BackupAgency::LAPD;
                    g_backupRequestedCount = 0;
                    g_backupSpawnedAtMs = 0;
                    g_backupArrivalHandled = false;
                    g_backupOfficerHandles.clear();
                    g_backupPassengerSeats.clear();
                }
                return;
            }
            ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run();
            g_backupArrivalHandled = true;
            g_backupArrivalHandledAtMs = now;
            g_backupNextExitTaskAtMs = now;
            g_backupChoiceDeadlineAtMs = 0;
            IssueBackupArrivalExitTasks(car);
            SetMode(OfficerMode::Follow);
            g_lastOrderMs = 0;
            WriteLog("WARN", "Backup driver unavailable. Remaining officers were ordered to leave the vehicle.");
            return;
        }

        // Officers are created directly in their native vehicle seats. Keep
        // the response pending if GTA has not yet registered a seat occupant.
        const bool driverSeated =
            GetVehicleDriverHandle(g_backupVehicleHandle) == g_backupDriverHandle;
        if (now - g_lastBackupEntryRetryMs >= 12000)
        {
            if (!driverSeated && !g_backupIsHelicopter)
            {
                ScriptCommand(0x05CB)
                    .I(g_backupDriverHandle).I(g_backupVehicleHandle).I(10000).Run();
                WriteLog("INFO", "Retrying native cruiser driver entry. driver=%d vehicle=%d.",
                    g_backupDriverHandle, g_backupVehicleHandle);
            }
            else if (!driverSeated && g_backupIsHelicopter)
            {
                WriteLog("WARN", "SWAT pilot is not registered in the helicopter driver seat. No driver re-entry or ejection task will be issued.");
                if (now - g_backupSpawnedAtMs > 12000)
                {
                    g_backupArrivalHandled = true;
                    g_swatDeploymentPending = false;
                    Toast("SWAT helicopter pilot could not be registered. No officers were ordered to jump.");
                    return;
                }
            }

            for (size_t i = 1; i < g_backupOfficerHandles.size(); ++i)
            {
                const int handle = g_backupOfficerHandles[i];
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer)
                    continue;

                const int currentVehicleHandle = GetPedVehicleHandle(handle);
                const bool rideAlongTracked =
                    std::find(g_rideAlongPendingHandles.begin(), g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end() ||
                    std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end() ||
                    std::find(g_rideAlongAttemptedHandles.begin(), g_rideAlongAttemptedHandles.end(), handle) != g_rideAlongAttemptedHandles.end();
                if (!policeai::ShouldRetryBackupVehicleEntry(
                    currentVehicleHandle, g_backupVehicleHandle,
                    g_backupTransportMode == BackupTransportMode::RideWithPlayer,
                    g_rideAlongVehicleHandle, rideAlongTracked))
                    continue;

                if (i - 1 < g_backupPassengerSeats.size())
                {
                    ScriptCommand(0x05CA)
                        .I(handle).I(g_backupVehicleHandle)
                        .I(12000).I(g_backupPassengerSeats[i - 1]).Run();
                    WriteLog("WARN", "Passenger seat was not registered after native in-car creation. Retrying seat entry. officer=%d seat=%d.",
                        handle, g_backupPassengerSeats[i - 1]);
                }
            }
            g_lastBackupEntryRetryMs = now;
        }

        if (!driverSeated)
            return;

        bool allInside = true;
        for (int handle : g_backupOfficerHandles)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || GetPedVehicleHandle(handle) != g_backupVehicleHandle)
            {
                allInside = false;
                break;
            }
        }
        if (!allInside)
            return;

        if (g_backupIsHelicopter)
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            if (playerHandle < 0)
                return;
            if (!g_backupDriveTaskIssued)
            {
                // CTaskSimpleAbseil plays the original "abseil" animation from
                // the PED IFP block. Request it and wait until it is resident
                // before enabling the native helicopter rappel routine.
                if (!ScriptCommand(0x04EE).S("PED").Run())
                {
                    ScriptCommand(0x04ED).S("PED").Run();
                    return;
                }

                // CHeli::SendDownSwat calls CPopulation::AddPed without checking
                // for a null result. Keep a full reserve for its four native
                // SWAT occupants before enabling the police-helicopter mission.
                const int freePedSlots = PedPoolFreeSlots();
                if (freePedSlots <= kPedPoolKeepFree)
                {
                    g_backupArrivalHandled = true;
                    g_swatDeploymentPending = false;
                    WriteLog("ERROR", "Native SWAT helicopter deployment cancelled before chase because the pedestrian pool reserve is too low. free_slots=%d required_reserve=%d.",
                        freePedSlots, kPedPoolKeepFree + 1);
                    Toast("SWAT deployment cancelled because the pedestrian pool is too full.");
                    BeginSwatHelicopterDeparture(player, now);
                    return;
                }

                // Original POLICE_HELI_CHASE_ENTITY (0x0727) consumes four
                // parameters: helicopter, target ped, target vehicle, and follow radius.
                // Use -1 for target vehicle because the chase target is the player ped.
                // Suppress the native police helicopter's searchlight gun
                // while it performs the SWAT insertion. The helicopter switches
                // to HELI_GOTO_COORDS on departure and normal police behavior is
                // restored there.
                ScriptCommand(0x01F7).I(0).I(1).Run();
                g_swatPoliceIgnorePlayerActive = true;
                ScriptCommand(0x0727)
                    .I(g_backupVehicleHandle)
                    .I(playerHandle)
                    .I(-1)
                    .F(20.0f)
                    .Run();
                // Match CHeli::GenerateHeli: native police Maverick cruise speed
                // is 70 and minimum terrain clearance is 12 metres.
                ScriptCommand(0x00AD)
                    .I(g_backupVehicleHandle)
                    .F(70.0f)
                    .Run(); // SET_CAR_CRUISE_SPEED
                WriteLog("INFO", "Native police-heli pursuit initialized. vehicle=%d target_ped=%d target_vehicle=-1 follow_radius=20 cruise_speed=70.",
                    g_backupVehicleHandle, playerHandle);
                g_backupDriveTaskIssued = true;
                WriteLog("INFO", "Police Maverick assigned native POLICE_HELI_CHASE_ENTITY pursuit task for SWAT deployment.");
            }
            Vec3 helicopterPosition{};
            ScriptCommand(0x00AA)
                .I(g_backupVehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&helicopterPosition.x))
                .Out(reinterpret_cast<int32_t*>(&helicopterPosition.y))
                .Out(reinterpret_cast<int32_t*>(&helicopterPosition.z))
                .Run();

            // Do not create rappellers with SCM opcode 0503. That opcode creates
            // a generic rope task, not CHeli's helicopter-attached SWAT sequence.
            // With MISSION_HELI_POLICE_BEHAVIOUR active, GTA's own
            // CHeli::ProcessControl calls SendDownSwat automatically. The
            // original native function enforces its own strict conditions:
            // within 50m, total 3D speed <= 0.1m/s, rope-point ground within
            // 2.5m of target height, and no water below the rope.
            TrackNativeSwatRappellers(helicopterPosition, now);

            if (g_swatRappellersCreated >= g_backupRequestedCount && g_backupRequestedCount > 0)
            {
                g_backupArrivalHandled = true;
                if (!g_backupArrivalHandledAtMs)
                    g_backupArrivalHandledAtMs = now;
            }
            else if (now - g_backupSpawnedAtMs > 90000)
            {
                g_backupArrivalHandled = true;
                g_swatDeploymentPending = false;
                if (g_swatRappellersCreated == 0)
                {
                    BeginSwatHelicopterDeparture(player, now);
                    Toast("SWAT helicopter could not complete its native deployment and is leaving.");
                }
                else if (!g_backupRappelReleaseAtMs)
                {
                    g_backupRappelReleaseAtMs = now + 18000;
                }
                WriteLog("WARN", "Native SWAT deployment reached its 90-second limit. tracked_officers=%d requested=%d.",
                    g_swatRappellersCreated, g_backupRequestedCount);
            }
            return;
        }

        if (*(int8_t*)((uint8_t*)player + kPedArea) != 0)
            return;

        Vec3 arrivalNode{};
        float arrivalHeading = 0.0f;
        if (FindClosestBackupRoadNode(PedPosition(player), arrivalNode, arrivalHeading, 18.0f))
        {
            g_backupArrivalNode = arrivalNode;
            g_backupArrivalNodeValid = true;
        }
        if (!g_backupArrivalNodeValid)
            return;

        // Read the actual vehicle coordinates through GTA's native opcode.
        // A pedestrian memory offset is not a safe way to read CVehicle position.
        Vec3 vehiclePosition{};
        ScriptCommand(0x00AA)
            .I(g_backupVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z))
            .Run();
        if (DistanceSquared(vehiclePosition, g_backupArrivalNode) <= 144.0f)
        {
            g_backupArrivalHandled = true;
            g_backupArrivalHandledAtMs = now;
            g_backupNextExitTaskAtMs = now;
            g_backupChoiceDeadlineAtMs = 0;
            ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run(); // siren off after arrival
            g_backupPatrolWanderIssued = false;
            g_lastOrderMs = 0;
            if (g_mode == OfficerMode::Off)
                SetMode(OfficerMode::Follow);
            IssueBackupArrivalExitTasks(car);
            if (g_backupTransportMode == BackupTransportMode::PatrolCruiser)
            {
                Toast("Backup arrived. Officers are exiting and staying with their patrol cruiser.");
            }
            else if (g_backupTransportMode == BackupTransportMode::RideWithPlayer)
            {
                Toast("Backup arrived. Officers are preparing to board your vehicle.");
            }
            else
            {
                Toast("Backup arrived. Officers are exiting. Choose RIDE WITH ME or USE PATROL CAR.");
            }
            const char* transportName =
                g_backupTransportMode == BackupTransportMode::AwaitingChoice ? "awaiting_choice" :
                g_backupTransportMode == BackupTransportMode::RideWithPlayer ? "ride_with_player" : "patrol_cruiser";
            WriteLog("INFO", "Backup cruiser reached arrival node. transport_mode=%s.", transportName);
            return;
        }

        // Dispatch only after every officer has completed native seat entry.
        const Vec3 target = g_backupArrivalNode;
        if (!g_backupDriveTaskIssued ||
            DistanceSquared(target, g_backupLastDriveTarget) > 625.0f)
        {
            ScriptCommand(0x05D1)
                .I(g_backupDriverHandle)
                .I(g_backupVehicleHandle)
                .F(target.x)
                .F(target.y)
                .F(target.z)
                .F(kBackupResponseCruiseSpeed)
                .I(0)
                .I(g_backupVehicleModel)
                .I(kBackupResponseDrivingStyle)
                .Run(); // TASK_CAR_DRIVE_TO_COORD, model argument is required
            g_backupLastDriveTarget = target;
            g_backupDriveTaskIssued = true;
            g_lastBackupOrderMs = now;
        }
        // Rush while far away, ease off before stopping.
        ScriptCommand(0x00AD).I(g_backupVehicleHandle)
            .F(DistanceSquared(vehiclePosition, target) < 1225.0f ? 14.0f : kBackupResponseCruiseSpeed)
            .Run();
    }

    void SetMode(OfficerMode mode, int suspect)
    {
        g_followFootstepsIssuedHandles.clear();
        g_protectTaskIssuedHandles.clear();
        g_mode = mode;
        g_suspectHandle = suspect;
        g_lastOrderMs = 0;
        g_actionHoldUntilMs = 0;
        g_guardAnimated.clear();
    }

    void UpdateAutomaticPlayerDefense(void* player)
    {
        if (!player || g_officers.empty()) return;
        for (int officerHandle : g_officers)
        {
            if (g_convoyModeActive && IsAssignedConvoyOfficer(officerHandle))
                continue;
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || officer == player || ScriptCommand(0x0118).I(officerHandle).Run() || IsInVehicle(officer))
                continue;
            const int attackerHandle = FindNearestAttacker(officer, 55.0f);
            if (attackerHandle < 0) continue;
            ScriptCommand(0x054E).I(officerHandle).Run();
            SetMode(OfficerMode::Protect, attackerHandle);
            WriteLog("INFO", "Officer self-defense activated. victim_officer=%d attacker=%d. Nearby managed officers are assisting.", officerHandle, attackerHandle);
            Toast("Police AI: officers assisting a teammate under attack.");
            return;
        }
        // Automatic threat response only interrupts idle team behavior. Damage-
        // confirmed attacks take priority over passive criminal awareness.
        if (!policeai::ShouldAutoDefend(
            g_mode == OfficerMode::Follow,
            g_mode == OfficerMode::Guard,
            g_mode == OfficerMode::Hold))
            return;

        const int attackerHandle = FindNearestAttacker(player, 55.0f);
        if (attackerHandle >= 0)
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            if (playerHandle >= 0)
                ScriptCommand(0x054E).I(playerHandle).Run();
            SetMode(OfficerMode::Protect, attackerHandle);
            WriteLog("INFO", "Officers entering defensive response. Confirmed attacker=%d. Target selected by player damage attribution.", attackerHandle);
            Toast("Police AI: officers responding to an attacker who damaged you.");
            return;
        }

        // Every backup agency is an active protection detail. In Follow, Guard,
        // or Hold, acquire nearby criminal peds within 65 metres. Explicit Patrol,
        // Investigate, Pursuit, and Arrest orders remain respected.
        const int criminalHandle = FindNearestCriminal(player, 65.0f);
        if (criminalHandle >= 0)
        {
            const size_t teamSize = g_officers.size();
            SetMode(OfficerMode::Protect, criminalHandle);
            WriteLog("INFO", "Backup team acquired nearby criminal %d for automatic protection. officers=%zu.",
                criminalHandle, teamSize);
            Toast("Police AI: backup team detected a nearby criminal.");
        }
    }

    bool EnsureAnimationLoaded(const char* block)
    {
        if (ScriptCommand(0x04EE).S(block).Run())
            return true;
        ScriptCommand(0x04ED).S(block).Run();
        return false;
    }

    bool PlayPlayerPhoneCallAnimation(void* player)
    {
        if (!player || IsInVehicle(player) || !g_getPedRef)
            return false;

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0 || !EnsureAnimationLoaded("PED"))
            return false;

        // Original GTA SA phone conversation animation. Keep this brief and
        // on-foot only so the backup request never changes vehicle controls.
        ScriptCommand(0x0605)
            .I(playerHandle)
            .S("phone_talk")
            .S("PED")
            .F(4.0f)
            .I(0)
            .I(0)
            .I(0)
            .I(0)
            .I(2200)
            .Run();

        WriteLog("INFO", "Issued original PED/phone_talk animation task for the backup request.");
        return true;
    }

    void RequestBackupVoiceLine(void* player)
    {
        if (player && g_pedSayScript)
        {
            // AE_SCRIPT_SLOT_SOLO_AA (36000) maps to SCRIPT Bank_171, sound 0:
            // the original "Officer in need of backup" line.
            g_pedSayScript(player, 36000, true, true, false);
            WriteLog("INFO", "Issued native CPed::SayScript for AE_SCRIPT_SLOT_SOLO_AA (Bank_171, sound 0).");
            return;
        }

        if (!g_pedSayScript)
            WriteLog("WARN", "Native CPed::SayScript symbol unavailable. Falling back to mission-audio slot playback.");

        if (g_backupVoicePhase != 0)
            return;

        g_backupVoicePhase = 1;
        g_backupVoiceSlot = -1;
        g_backupVoiceRequestedAtMs = NowMs();
        g_backupVoiceLoadAtMs = 0;
        g_backupVoicePlayAtMs = 0;
        WriteLog("INFO", "Queued original GTA SA 'Officer in need of backup' mission audio (ID 36000).");
    }

    void UpdateBackupVoiceLine(uint64_t now)
    {
        if (g_backupVoicePhase == 0)
            return;

        // Mission-audio slots 1 through 4 are used by the original game's scripts.
        // Never clear or replace a slot that already contains another script's audio.
        if (g_backupVoiceSlot < 0)
        {
            if (now - g_backupVoiceRequestedAtMs > 12000)
            {
                WriteLog("WARN", "Backup voice line skipped because all native mission-audio slots remained occupied.");
                g_backupVoicePhase = 0;
                return;
            }

            for (int slot = 1; slot <= 4; ++slot)
            {
                if (ScriptCommand(0x03D0).I(slot).Run())
                    continue;

                g_backupVoiceSlot = slot;
                // LOAD_MISSION_AUDIO takes slot first, then the global audio ID.
                ScriptCommand(0x03CF).I(slot).I(36000).Run();
                g_backupVoiceLoadAtMs = now;
                WriteLog("INFO", "Requested native backup voice audio ID 36000 in available mission-audio slot %d.", slot);
                return;
            }
            return;
        }

        if (g_backupVoicePhase == 1)
        {
            if (ScriptCommand(0x03D0).I(g_backupVoiceSlot).Run())
            {
                ScriptCommand(0x03D1).I(g_backupVoiceSlot).Run();
                g_backupVoicePhase = 2;
                g_backupVoicePlayAtMs = now;
                WriteLog("INFO", "Playing original GTA SA 'Officer in need of backup' voice line.");
                return;
            }

            if (now - g_backupVoiceLoadAtMs > 8000)
            {
                // We only unload the slot reserved by this request.
                ScriptCommand(0x040D).I(g_backupVoiceSlot).Run();
                WriteLog("WARN", "Native backup voice audio did not finish loading. Released reserved slot %d.", g_backupVoiceSlot);
                g_backupVoiceSlot = -1;
                g_backupVoicePhase = 0;
            }
            return;
        }

        if (g_backupVoicePhase == 2 &&
            (ScriptCommand(0x03D2).I(g_backupVoiceSlot).Run() ||
             now - g_backupVoicePlayAtMs > 10000))
        {
            ScriptCommand(0x040D).I(g_backupVoiceSlot).Run();
            WriteLog("INFO", "Finished and released native backup voice audio slot %d.", g_backupVoiceSlot);
            g_backupVoiceSlot = -1;
            g_backupVoicePhase = 0;
        }
    }

    bool PlayAnimation(int handle, const char* animation, const char* block, bool loop, int duration)
    {
        void* ped = g_getPed ? g_getPed(handle) : nullptr;
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!ped || ped == player || IsInVehicle(ped) || !EnsureAnimationLoaded(block))
            return false;

        ScriptCommand(0x0605)
            .I(handle)
            .S(animation)
            .S(block)
            .F(4.0f)
            .I(loop ? 1 : 0)
            .I(0)
            .I(0)
            .I(0)
            .I(duration)
            .Run();
        return true;
    }

    int PlayAnimationForOfficers(const char* animation, const char* block, bool loop, int duration)
    {
        int played = 0;
        for (int handle : g_officers)
        {
            if (PlayAnimation(handle, animation, block, loop, duration))
            {
                ++played;
                if (g_mode == OfficerMode::Guard)
                    g_guardAnimated.push_back(handle);            }
        }
        return played;
    }
    void RequestPoliceAnimations()
    {
        ScriptCommand(0x04ED).S("COP_AMBIENT").Run();
        ScriptCommand(0x04ED).S("POLICE").Run();
        ScriptCommand(0x04ED).S("PED").Run();
        // The native colt_cop association group is backed by the COLT45 IFP
        // block. Request it before allowing the COP weapon-skill override.        ScriptCommand(0x04ED).S("COLT45").Run();
        g_colt45AnimationLoaded = false;
        g_lastColt45AnimationCheckMs = 0;
        WriteLog("INFO", "Requested COLT45 animation block for native LAPD1 COP weapon animations.");
    }

    void ApplyMode(void* player, uint64_t now)
    {
        if (!player || g_officers.empty() || now < g_actionHoldUntilMs)
            return;

        // Do not replace a vehicle-exit task while an officer is still seated
        // in the arriving response cruiser. Once each living officer is on foot,
        // normal follow or patrol behavior can safely take over.
        if (g_backupArrivalHandled && g_backupVehicleHandle >= 0 && !g_backupIsHelicopter)
        {
            for (int handle : g_backupOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                    GetPedVehicleHandle(handle) == g_backupVehicleHandle)
                    return;
            }
        }

        // Combat is limited to explicit player commands or the separate
        // damage-confirmed defensive response. Never hunt by criminal ped type.
        // Match refresh cadence to native task duration. Replacing scripted
        // tasks every sub-second created unnecessary CPedScriptedTaskRecord
        // churn in SA:COOP missions.
        const uint64_t interval =
            g_mode == OfficerMode::Pursuit ? 7500 :
            g_mode == OfficerMode::Protect ? 3500 :
            g_mode == OfficerMode::Arrest ? 3000 :
            g_mode == OfficerMode::Hold ? 3500 :
            g_mode == OfficerMode::Guard ? 3000 :
            g_mode == OfficerMode::Investigate ? 3000 :
            g_mode == OfficerMode::Follow ? 2600 : 3000;
        if (g_lastOrderMs != 0 && now - g_lastOrderMs < interval)
            return;

        const bool firstOrder = g_lastOrderMs == 0;
        const Vec3 playerPosition = PedPosition(player);
        const float heading = *(float*)((uint8_t*)player + 0x6C4);

        if (g_mode == OfficerMode::Follow)
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            if (playerHandle >= 0)
            {
                for (int handle : g_officers)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (!officer || officer == player || IsInVehicle(officer) ||
                        (g_convoyModeActive &&
                         (IsAssignedConvoyOfficer(handle) ||
                          (g_convoyPlayerDriving && std::find(g_convoyPendingOfficerHandles.begin(),
                              g_convoyPendingOfficerHandles.end(), handle) != g_convoyPendingOfficerHandles.end()))) ||
                        g_backupTransportMode == BackupTransportMode::RideWithPlayer ||
                        std::find(g_rideAlongPendingHandles.begin(), g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end())
                        continue;
                    const bool followTaskAlreadyIssued =
                        std::find(g_followFootstepsIssuedHandles.begin(),
                                  g_followFootstepsIssuedHandles.end(), handle) !=
                        g_followFootstepsIssuedHandles.end();
                    // Reassert the SWAT loadout on the ground because native
                    // cop AI may have changed the selected slot before the
                    // mission-type conversion. This is not issued during rappel.
                    if (g_swatTeamActive)
                    {
                        GrantBackupAgencyLoadout(handle, BackupAgency::SWAT);
                        ScriptCommand(0x01B9).I(handle).I(kMicroSmgWeaponType).Run();
                    }
                    // TASK_FOLLOW_FOOTSTEPS follows a trail, not the player as
                    // a live moving target. Use GTA's native GOTO_CHAR_ON_FOOT
                    // task so officers actively close distance to the player.
                    // Refresh the finite goto task frequently enough to follow
                    // a moving player. Keep the arrival radius tight so officers
                    // do not stop several metres behind, and avoid restarting a
                    // task when already close enough to the player.
                    if (DistanceSquared(PedPosition(officer), playerPosition) > 3.24f)
                        ScriptCommand(0x05D9).I(handle).I(playerHandle).I(2500).F(1.5f).Run();
                    if (!followTaskAlreadyIssued)
                    {
                        g_followFootstepsIssuedHandles.push_back(handle);
                        WriteLog("INFO", "Assigned native TASK_GOTO_CHAR_ON_FOOT to backup officer %d.", handle);
                    }
                }
            }
        }
        else if (g_mode == OfficerMode::Patrol)
        {
            for (int handle : g_officers)
            {
                if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                    continue;
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && !IsInVehicle(officer))
                    ScriptCommand(0x05DE).I(handle).Run(); // TASK_WANDER_STANDARD
            }
        }
        else if (g_mode == OfficerMode::Hold)
        {
            for (int handle : g_officers)
            {
                if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                    continue;
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && !IsInVehicle(officer))
                    ScriptCommand(0x05B9).I(handle).I(3000).Run(); // TASK_STAND_STILL
            }
        }
        else if (g_mode == OfficerMode::Guard)
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            const float count = (float)std::max<size_t>(1, g_officers.size());
            for (size_t i = 0; i < g_officers.size(); ++i)
            {
                const float angle = ((float)i / count) * 6.2831853f;
                Vec3 target{
                    playerPosition.x + std::cos(angle) * 4.5f,
                    playerPosition.y + std::sin(angle) * 4.5f,
                    playerPosition.z
                };
                if (g_convoyModeActive && IsAssignedConvoyOfficer(g_officers[i]))
                    continue;
                void* officer = g_getPed ? g_getPed(g_officers[i]) : nullptr;
                if (!officer || IsInVehicle(officer))
                    continue;
                if (DistanceSquared(PedPosition(officer), target) > 2.25f)
                {
                    GoTo(g_officers[i], target, 4, 2200);
                    g_guardAnimated.erase(std::remove(g_guardAnimated.begin(), g_guardAnimated.end(), g_officers[i]), g_guardAnimated.end());
                }
                else if (std::find(g_guardAnimated.begin(), g_guardAnimated.end(), g_officers[i]) == g_guardAnimated.end())
                {
                    if (PlayAnimation(g_officers[i], "Coplook_loop", "COP_AMBIENT", true, -1))
                        g_guardAnimated.push_back(g_officers[i]);
                }
                if (playerHandle >= 0 &&
                    std::find(g_guardAnimated.begin(), g_guardAnimated.end(), g_officers[i]) == g_guardAnimated.end())
                    LookAt(g_officers[i], playerHandle);
            }
        }
        else if (g_mode == OfficerMode::Investigate)
        {
            void* suspect = GetSuspectByHandle(g_suspectHandle);
            if (!suspect)
            {
                SetMode(OfficerMode::Hold);
                Toast("Police AI: no active suspect remains nearby.");
                return;
            }

            const Vec3 suspectPosition = PedPosition(suspect);
            for (size_t i = 0; i < g_officers.size(); ++i)
            {
                const float side = (i % 2 == 0) ? -2.5f : 2.5f;
                Vec3 target{suspectPosition.x + side, suspectPosition.y - 2.0f, suspectPosition.z};
                if (g_convoyModeActive && IsAssignedConvoyOfficer(g_officers[i]))
                    continue;
                GoTo(g_officers[i], target, 4, 2200);
                LookAt(g_officers[i], g_suspectHandle);
            }
        }
        else if (g_mode == OfficerMode::Protect)
        {
            void* attacker = GetAttackerByHandle(g_suspectHandle, player);
            bool attackerNearTeam = attacker && DistanceSquared(PedPosition(player), PedPosition(attacker)) <= 8100.0f;
            if (attacker && !attackerNearTeam)
                for (int handle : g_officers)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                        continue;
                    if (officer && !ScriptCommand(0x0118).I(handle).Run() &&
                        DistanceSquared(PedPosition(officer), PedPosition(attacker)) <= 3600.0f)
                    { attackerNearTeam = true; break; }
                }
            if (!attacker || !attackerNearTeam)
            {
                SetMode(OfficerMode::Follow);
                return;
            }

            for (int handle : g_officers)
            {
                if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                    continue;
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer || ScriptCommand(0x0118).I(handle).Run() || IsInVehicle(officer) ||
                    std::find(g_protectTaskIssuedHandles.begin(), g_protectTaskIssuedHandles.end(), handle) != g_protectTaskIssuedHandles.end())
                    continue;
                if (g_swatTeamActive)
                {
                    // Native SWAT rappellers receive their Micro SMG only once
                    // they are grounded. Reassert the selected weapon immediately
                    // before the combat task so the task uses weapon 28 rather
                    // than an old/default weapon selection.
                    GrantBackupAgencyLoadout(handle, BackupAgency::SWAT);
                    ApplyBackupCombatProfile(handle, BackupAgency::SWAT);
                    ScriptCommand(0x01B9).I(handle).I(kMicroSmgWeaponType).Run();
                }
                ScriptCommand(0x05E2).I(handle).I(g_suspectHandle).Run(); // native TASK_KILL_CHAR_ON_FOOT
                g_protectTaskIssuedHandles.push_back(handle);
            }
        }
        else if (g_mode == OfficerMode::Pursuit)
        {
            if (!GetSuspectByHandle(g_suspectHandle))
            {
                SetMode(OfficerMode::Follow);
                Toast("Police AI: pursuit target is no longer available.");
                return;
            }

            for (int handle : g_officers)
            {
                if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                    continue;
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && !IsInVehicle(officer))
                    ScriptCommand(0x05D9).I(handle).I(g_suspectHandle).I(8000).F(2.0f).Run(); // TASK_GOTO_CHAR_ON_FOOT
            }
        }
        else if (g_mode == OfficerMode::Arrest)
        {
            void* suspect = GetSuspectByHandle(g_suspectHandle);
            if (!suspect)
            {
                SetMode(OfficerMode::Follow);
                Toast("Police AI: suspect is no longer available.");
                return;
            }

            const Vec3 suspectPosition = PedPosition(suspect);
            if (firstOrder)
                ScriptCommand(0x05C4).I(g_suspectHandle).I(15000).Run(); // TASK_HANDS_UP
            for (size_t i = 0; i < g_officers.size(); ++i)
            {
                const float side = (i % 2 == 0) ? -1.8f : 1.8f;
                Vec3 target{suspectPosition.x + side, suspectPosition.y - 1.5f, suspectPosition.z};
                if (g_convoyModeActive && IsAssignedConvoyOfficer(g_officers[i]))
                    continue;
                GoTo(g_officers[i], target, 4, 2200);
                LookAt(g_officers[i], g_suspectHandle);
            }
        }

        g_lastOrderMs = now;
    }

    bool IsLAPD1Player(void* player)
    {
        return player && *(int16_t*)((uint8_t*)player + kPedModel) == kLAPD1Model;
    }

    void RestoreLAPD1GangChallengeRelationships()
    {
        if (g_lapd1GangRelationships.empty() || !g_clearPedTypeAsAcquaintance ||
            !g_setPedTypeAsAcquaintance)
            return;

        constexpr int kPlayer1PedTypeFlag = 1;
        for (const LAPD1GangRelationshipState& state : g_lapd1GangRelationships)
        {
            // Clear only this gang ped type's relationship toward PLAYER1.
            for (int relationship = 0; relationship <= 4; ++relationship)
                g_clearPedTypeAsAcquaintance(relationship, state.pedType, kPlayer1PedTypeFlag);

            // Restore the exact original native category, including IGNORE.
            if (state.originalNativeRelationship >= 0 && state.originalNativeRelationship <= 4)
                g_setPedTypeAsAcquaintance(state.originalNativeRelationship, state.pedType, kPlayer1PedTypeFlag);
        }

        WriteLog("INFO", "Restored original gang-to-PLAYER1 relationships for %zu gang ped types.",
            g_lapd1GangRelationships.size());
        g_lapd1GangRelationships.clear();
    }

    bool ApplyLAPD1GangChallengeRelationships()
    {
        if (!g_getPedTypeAcquaintances || !g_setPedTypeAsAcquaintance ||
            !g_clearPedTypeAsAcquaintance)
            return false;

        constexpr uint32_t kPlayer1PedTypeFlag = 1u;
        std::vector<LAPD1GangRelationshipState> pending;
        pending.reserve(kLastGangPedType - kFirstGangPedType + 1);

        for (int pedType = kFirstGangPedType; pedType <= kLastGangPedType; ++pedType)
        {
            int originalRelationship = -1;
            for (int relationship = 0; relationship <= 4; ++relationship)
            {
                if (g_getPedTypeAcquaintances(relationship, pedType) & kPlayer1PedTypeFlag)
                {
                    originalRelationship = relationship;
                    break;
                }
            }

            LAPD1GangRelationshipState state{};
            state.pedType = pedType;
            state.originalNativeRelationship = originalRelationship;
            pending.push_back(state);
        }

        for (const LAPD1GangRelationshipState& state : pending)
        {
            // CPedType's native setter makes the relationship exclusive and
            // clears the same PLAYER1 bit from the other acquaintance classes.
            g_setPedTypeAsAcquaintance(0, state.pedType, kPlayer1PedTypeFlag); // ACQUAINTANCE_RESPECT
        }

        g_lapd1GangRelationships.swap(pending);
        WriteLog("INFO", "LAPD1 uniform activated native gang-challenge suppression for gang ped types %d-%d. Player ped type remains PLAYER1.",
            kFirstGangPedType, kLastGangPedType);
        return true;
    }

    void UpdateLAPD1GangChallengeSuppression(void* player)
    {
        const bool active = player && IsLAPD1Player(player);
        if (!active)
        {
            RestoreLAPD1GangChallengeRelationships();
            g_lapd1GangRelationshipWarningLogged = false;
            return;
        }

        if (g_lapd1GangRelationshipWarningLogged || !g_lapd1GangRelationships.empty())
            return;

        // The native relationship matrix is serialized by CPedType::Save.
        // Only enable the temporary override when the save hook is installed,
        // so saving while in LAPD1 cannot permanently write the override.
        if (!g_pedTypeSaveHookInstalled)
        {
            WriteLog("WARN", "LAPD1 gang-challenge suppression is unavailable because the native CPedType::Save safety hook could not be installed.");
            g_lapd1GangRelationshipWarningLogged = true;
            return;
        }

        if (!ApplyLAPD1GangChallengeRelationships())
        {
            WriteLog("WARN", "LAPD1 gang-challenge suppression is unavailable because native ped-type relationship functions are unresolved.");
            g_lapd1GangRelationshipWarningLogged = true;
        }
    }

    void HookPedTypeSave()
    {
        const bool reapplyGangRelationships = !g_lapd1GangRelationships.empty();
        if (reapplyGangRelationships)
            RestoreLAPD1GangChallengeRelationships();

        if (g_originalPedTypeSave)
            g_originalPedTypeSave();

        // Save the game's untouched relationship table, then restore the
        // LAPD1 runtime override after serialization completes.
        if (reapplyGangRelationships)
            ApplyLAPD1GangChallengeRelationships();
    }

    void UpdateLAPD1Recognition(void* player, uint64_t now)
    {
        const bool active = player && IsLAPD1Player(player);
        if (!active)
        {
            if (!g_lapd1RecognitionPeds.empty())
            {
                for (const LAPD1RecognitionPedState& state : g_lapd1RecognitionPeds)
                {
                    if (!g_getPed || !g_getPed(state.handle))
                        continue;
                    // Restore only the local-player relationship slot. Other
                    // relationships on the pedestrian are left untouched.
                    for (int relationship = 1; relationship <= 4; ++relationship)
                        ScriptCommand(0x077B).I(state.handle).I(relationship).I(0).Run();
                    for (int relationship = 1; relationship <= 4; ++relationship)
                    {
                        if (state.originalRelationshipMask & (1u << relationship))
                            ScriptCommand(0x077A).I(state.handle).I(relationship).I(0).Run();
                    }
                }
                WriteLog("INFO", "LAPD1 recognition restored original player relationships for %zu nearby pedestrians.",
                    g_lapd1RecognitionPeds.size());
                g_lapd1RecognitionPeds.clear();
            }
            g_lapd1RecognitionLastUpdateMs = 0;
            return;
        }

        if (!g_pedPoolSlotAddress || !g_getPed || !g_getPedTypeAcquaintances)
        {
            if (!g_lapd1RecognitionWarningLogged)
            {
                WriteLog("WARN", "LAPD1 recognition is unavailable because the pedestrian pool or native relationship lookup is unresolved.");
                g_lapd1RecognitionWarningLogged = true;
            }
            return;
        }
        if (g_lapd1RecognitionLastUpdateMs && now - g_lapd1RecognitionLastUpdateMs < 1000)
            return;
        g_lapd1RecognitionLastUpdateMs = now;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
            return;

        const Vec3 playerPosition = PedPosition(player);
        const int playerArea = *(int8_t*)((uint8_t*)player + kPedArea);
        constexpr float kRecognitionRadiusSquared = 80.0f * 80.0f;
        std::vector<int> seenHandles;
        seenHandles.reserve(48);
        int newlyRecognized = 0;

        for (int32_t index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int handle = (index << 8) | (uint8_t)map[index];
            void* ped = g_getPed(handle);
            if (!ped || ped == player || *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != playerArea)
                continue;

            const int pedType = *(int32_t*)((uint8_t*)ped + kPedType);
            // Do not touch players, cops, or mission-specific actors. The
            // feature is limited to ambient pedestrians around the LAPD1 player.
            if (pedType <= 3 || pedType == kCopPedType || pedType < 4 || pedType > 23 ||
                IsOfficerHandle(handle))
                continue;
            if (DistanceSquared(playerPosition, PedPosition(ped)) > kRecognitionRadiusSquared)
                continue;

            seenHandles.push_back(handle);
            auto existing = std::find_if(g_lapd1RecognitionPeds.begin(), g_lapd1RecognitionPeds.end(),
                [handle](const LAPD1RecognitionPedState& state) { return state.handle == handle; });
            if (existing != g_lapd1RecognitionPeds.end())
                continue;

            // CPed copies its default acquaintance table when it is created.
            // Save the four script-visible relationship categories for this
            // ped's type, then adjust only its relationship toward PLAYER1.
            uint8_t originalMask = 0;
            const int relationshipIds[] = {0, 1, 3, 4};
            const int scriptRelationships[] = {1, 2, 3, 4};
            for (int i = 0; i < 4; ++i)
            {
                const uint32_t flags = g_getPedTypeAcquaintances(relationshipIds[i], pedType);
                if (flags & 1u)
                    originalMask |= (uint8_t)(1u << scriptRelationships[i]);
            }

            LAPD1RecognitionPedState state{};
            state.handle = handle;
            state.pedType = pedType;
            state.originalRelationshipMask = originalMask;
            g_lapd1RecognitionPeds.push_back(state);

            // GTA SCM 077B clears one actor-to-ped-type relationship and
            // 077A sets it. These native commands avoid changing CPlayerPed's
            // actual PEDTYPE_PLAYER value or touching private ped memory.
            for (int relationship = 1; relationship <= 4; ++relationship)
                ScriptCommand(0x077B).I(handle).I(relationship).I(0).Run();
            ScriptCommand(0x077A).I(handle).I(1).I(0).Run();
            ++newlyRecognized;
        }

        // Restore pedestrians that have left the local recognition radius or
        // have been removed from the pool. Generation-encoded handles prevent
        // a recycled pool slot from inheriting an old relationship snapshot.
        for (size_t i = 0; i < g_lapd1RecognitionPeds.size();)
        {
            const LAPD1RecognitionPedState state = g_lapd1RecognitionPeds[i];
            if (std::find(seenHandles.begin(), seenHandles.end(), state.handle) != seenHandles.end())
            {
                ++i;
                continue;
            }
            if (g_getPed && g_getPed(state.handle))
            {
                for (int relationship = 1; relationship <= 4; ++relationship)
                    ScriptCommand(0x077B).I(state.handle).I(relationship).I(0).Run();
                for (int relationship = 1; relationship <= 4; ++relationship)
                {
                    if (state.originalRelationshipMask & (1u << relationship))
                        ScriptCommand(0x077A).I(state.handle).I(relationship).I(0).Run();
                }
            }
            g_lapd1RecognitionPeds.erase(g_lapd1RecognitionPeds.begin() + i);
        }

        if (newlyRecognized > 0)
            WriteLog("INFO", "LAPD1 uniform recognition updated %d nearby ambient pedestrians. Player ped type remains unchanged.", newlyRecognized);
    }

    void EnsureLAPD1PlayerLoadout(void* player)
    {
        if (!player || !g_getPedRef)
            return;

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0)
            return;
        if (g_lapd1LoadoutPed == player && g_lapd1LoadoutHandle == playerHandle)
            return;

        // Identify the currently selected weapon before granting the police
        // weapons. Restore it afterward so an unarmed player stays unarmed.
        int selectedWeapon = -1;
        for (int weapon = 0; weapon <= 46; ++weapon)
        {
            if (ScriptCommand(0x02D8).I(playerHandle).I(weapon).Run())
            {
                selectedWeapon = weapon;
                break;
            }
        }

        if (selectedWeapon < 0)
        {
            if (!g_lapd1LoadoutWarningLogged)
            {
                WriteLog("WARN", "Could not identify the player's selected weapon. Skipping player police loadout to preserve manual weapon control.");
                g_lapd1LoadoutWarningLogged = true;
            }
            return;
        }

        ScriptCommand(0x01B2).I(playerHandle).I(3).I(999999).Run();
        ScriptCommand(0x01B2).I(playerHandle).I(22).I(999999).Run();
        ScriptCommand(0x01B9).I(playerHandle).I(selectedWeapon).Run();

        g_lapd1LoadoutPed = player;
        g_lapd1LoadoutHandle = playerHandle;
        WriteLog("INFO", "Granted player LAPD1 nightstick and Colt .45 while restoring selected weapon %d.", selectedWeapon);
    }

    int8_t HookGetPedWeaponSkill(void* ped, int weaponType)
    {
        const int8_t originalSkill = g_originalGetPedWeaponSkill
            ? g_originalGetPedWeaponSkill(ped, weaponType)
            : 0;

        // The player weapon skill is normally read from CStats when the gun task
        // captures its CWeaponInfo. Override only LAPD1's Colt .45 lookup so the
        // task receives the game's native COP weapon info and colt_cop animations.
        if (g_enabled && g_colt45AnimationLoaded &&
            ped && ped == (g_findPlayerPed ? g_findPlayerPed(-1) : nullptr) &&
            IsLAPD1Player(ped) && weaponType == kColt45WeaponType)
        {
            if (!g_coltCopSkillUseLogged)
            {
                WriteLog("INFO", "LAPD1 player's Colt .45 requested native COP weapon skill 3.");
                g_coltCopSkillUseLogged = true;
            }
            return kColt45CopWeaponSkill;
        }

        return originalSkill;
    }

    // GTA's global speech contexts are translated through the active ped speech
    // entity. Model 280 is configured as VOICE_EMG_LAPD1 in the game's ped data.
    constexpr uint16_t kSpeechContextSolo = 199;
    constexpr uint16_t kSpeechContextChaseFoot = 43;
    constexpr uint16_t kSpeechContextShoot = 184;
    // Android GTA SA 2.11.311 CPed::m_pedSpeech layout, independently
    // verified against SA:COOP's PedSpeech.cpp and CopyPed.cpp:
    // CPed + 0x340, size 0x130, initialized 0xB8, voice type 0xBA, voice ID 0xBC.
    constexpr size_t kPedSpeechOffset = 0x340;
    constexpr size_t kPedSpeechSize = 0x130;
    constexpr size_t kPedSpeechInitializedOffset = 0xB8;
    constexpr size_t kPedSpeechVoiceTypeOffset = 0xBA;
    constexpr size_t kPedSpeechVoiceIdOffset = 0xBC;

    bool InitialiseLAPD1PlayerSpeech(void* player, uint64_t now)
    {
        if (!player || !IsLAPD1Player(player))
            return false;
        if (g_lapd1SpeechPed == player && g_lapd1SpeechReady)
            return true;
        if (g_lapd1SpeechPed == player && g_lapd1SpeechLastInitAttemptMs &&
            now >= g_lapd1SpeechLastInitAttemptMs && now - g_lapd1SpeechLastInitAttemptMs < 5000)
            return false;

        const bool speechPedChanged = g_lapd1SpeechPed != player;
        g_lapd1SpeechPed = player;
        g_lapd1SpeechLastInitAttemptMs = now;
        if (speechPedChanged)
            g_lapd1SpeechNoVoiceWarningLogged = false;
        g_lapd1SpeechReady = false;
        g_lapd1SpeechSampleValid = false;
        g_lapd1SpeechLastSampleMs = 0;
        g_lapd1LastWalkVoiceMs = 0;
        g_lapd1LastWalkVoiceAttemptMs = 0;
        g_lapd1LastChaseVoiceMs = 0;
        g_lapd1LastKillVoiceMs = 0;
        g_lapd1PendingKillVoice = false;
        g_lapd1ReportedKillHandles.clear();

        if (!g_pedSpeechInitialise || !g_pedSpeechStop)
        {
            if (!g_lapd1SpeechInitWarningLogged)
            {
                WriteLog("WARN", "LAPD1 player voice initialization unavailable. Required native CAEPedSpeechAudioEntity symbols were not resolved.");
                g_lapd1SpeechInitWarningLogged = true;
            }
            return false;
        }

        // Use the Android 2.11.311 CPed layout confirmed by SA:COOP's own
        // speech synchronization and player-model code. Do not use the older
        // 0x294 PC/mobile layout here. Stop the old slot, initialize from model
        // 280, and restore the previous speech entity if no voice is assigned.
        uint8_t* speech = (uint8_t*)player + kPedSpeechOffset;
        g_pedSpeechStop(speech);
        uint8_t previousSpeech[kPedSpeechSize]{};
        std::memcpy(previousSpeech, speech, sizeof(previousSpeech));
        g_pedSpeechInitialise(speech, player);

        const bool initialized = speech[kPedSpeechInitializedOffset] != 0;
        if (!initialized)
        {
            std::memcpy(speech, previousSpeech, sizeof(previousSpeech));
            if (!g_lapd1SpeechNoVoiceWarningLogged)
            {
                WriteLog("WARN", "LAPD1 model 280 speech entity did not initialize. Previous player speech entity was preserved. Retry interval=5000ms.");
                g_lapd1SpeechNoVoiceWarningLogged = true;
            }
            return false;
        }

        const int voiceType = *(int16_t*)(speech + kPedSpeechVoiceTypeOffset);
        const int voiceId = *(int16_t*)(speech + kPedSpeechVoiceIdOffset);
        g_lapd1SpeechReady = true;
        g_lapd1SpeechNoVoiceWarningLogged = false;
        WriteLog("INFO", "Initialized native player speech from LAPD1 model 280. speech_voice_type=%d speech_voice_id=%d.",
            voiceType, voiceId);
        return true;
    }

    bool SayLAPD1PoliceContext(void* player, uint16_t context)
    {
        if (!player || !g_lapd1SpeechReady || !g_pedSayContext)
            return false;
        if (g_pedGetTalking && g_pedGetTalking(player))
            return false;

        const int16_t soundId = g_pedSayContext(player, context, 0, 1.0f, false, false, false);
        return soundId >= 0;
    }

    void UpdateLAPD1Voice(void* player, uint64_t now)
    {
        if (!player || !IsLAPD1Player(player))
        {
            if (g_lapd1SpeechPed)
            {
                g_lapd1SpeechPed = nullptr;
                g_lapd1SpeechReady = false;
                g_lapd1SpeechLastInitAttemptMs = 0;
                g_lapd1SpeechNoVoiceWarningLogged = false;
                g_lapd1SpeechSampleValid = false;
                g_lapd1PendingKillVoice = false;
                g_lapd1ReportedKillHandles.clear();
            }
            return;
        }

        if (!InitialiseLAPD1PlayerSpeech(player, now))
            return;

        const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
        if (playerHandle < 0)
            return;

        // A dead pedestrian whose last recorded damage source is the LAPD1
        // player is a confirmed player kill. Do not react to unrelated deaths.
        if (g_pedPoolSlotAddress && g_getPed)
        {
            uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
            if (pool)
            {
                int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
                const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
                if (map && size > 0)
                {
                    for (int i = 0; i < size; ++i)
                    {
                        if (map[i] < 0)
                            continue;
                        const int handle = (i << 8) | (uint8_t)map[i];
                        if (handle == playerHandle ||
                            std::find(g_lapd1ReportedKillHandles.begin(), g_lapd1ReportedKillHandles.end(), handle) != g_lapd1ReportedKillHandles.end())
                            continue;

                        void* victim = g_getPed(handle);
                        if (!victim || *(float*)((uint8_t*)victim + kPedHealth) > 0.0f)
                            continue;
                        if (!ScriptCommand(0x051A).I(handle).I(playerHandle).Run())
                            continue;

                        g_lapd1ReportedKillHandles.push_back(handle);
                        if (g_lapd1ReportedKillHandles.size() > 128)
                            g_lapd1ReportedKillHandles.erase(g_lapd1ReportedKillHandles.begin(),
                                g_lapd1ReportedKillHandles.begin() + 64);
                        g_lapd1PendingKillVoice = true;
                        WriteLog("INFO", "Detected player-attributed pedestrian kill for LAPD1 voice response. victim=%d.", handle);
                    }
                }
            }
        }

        if (g_lapd1PendingKillVoice && now - g_lapd1LastKillVoiceMs >= 1800)
        {
            g_lapd1LastKillVoiceMs = now;
            if (SayLAPD1PoliceContext(player, kSpeechContextShoot))
            {
                g_lapd1PendingKillVoice = false;
                WriteLog("INFO", "Played LAPD1 native police shoot response after confirmed player kill.");
                return;
            }
        }

        const Vec3 position = PedPosition(player);
        float speed = 0.0f;
        if (g_lapd1SpeechSampleValid && now > g_lapd1SpeechLastSampleMs)
        {
            const float seconds = (float)(now - g_lapd1SpeechLastSampleMs) / 1000.0f;
            if (seconds > 0.0f)
                speed = std::sqrt(DistanceSquared(position, g_lapd1SpeechLastPosition)) / seconds;
        }
        g_lapd1SpeechLastPosition = position;
        g_lapd1SpeechLastSampleMs = now;
        g_lapd1SpeechSampleValid = true;

        if (IsInVehicle(player))
            return;

        const int nearbyCriminal = FindNearestPoliceVoiceSuspect(player, 40.0f);
        if (nearbyCriminal >= 0 && speed >= 1.4f &&
            now - g_lapd1LastChaseVoiceMs >= 14000)
        {
            g_lapd1LastChaseVoiceMs = now;
            if (SayLAPD1PoliceContext(player, kSpeechContextChaseFoot))
            {
                WriteLog("INFO", "Played LAPD1 native police foot-pursuit voice context. suspect=%d speed=%.2f.",
                    nearbyCriminal, speed);
                return;
            }
        }

        // Ambient patrol/search comments are intentionally infrequent and only
        // occur while the player is actually moving on foot.
        // CTX_GLOBAL_SOLO (199) maps to the emergency-ped solo/patrol voice
        // table. It contains relaxed ambient comments rather than search/chase
        // bark lines. A lower movement threshold includes ordinary slow walks.
        // Only start the cooldown after GTA accepts the speech event.
        if (speed >= 0.20f && now - g_lapd1LastWalkVoiceMs >= 30000 &&
            now - g_lapd1LastWalkVoiceAttemptMs >= 5000)
        {
            g_lapd1LastWalkVoiceAttemptMs = now;
            if (SayLAPD1PoliceContext(player, kSpeechContextSolo))
            {
                g_lapd1LastWalkVoiceMs = now;
                WriteLog("INFO", "Played LAPD1 relaxed patrol voice context CTX_GLOBAL_SOLO (199). speed=%.2f.", speed);
            }
        }
    }

    void UpdateNeverWanted(void* player)
    {
        if (!player || !IsLAPD1Player(player))
        {
            if (g_neverWantedApplied)
            {
                ScriptCommand(0x01F0).I(6).Run();
                g_neverWantedApplied = false;
                g_lastWantedProtectionMs = 0;
                WriteLog("INFO", "LAPD1 never-wanted protection ended. Restored the normal six-star ceiling.");
            }
            return;
        }

        if (!g_neverWantedApplied)
        {
            g_neverWantedApplied = true;
            WriteLog("INFO", "LAPD1 never-wanted protection active. Maximum wanted level is zero.");
        }

        const uint64_t now = NowMs();
        if (now - g_lastWantedProtectionMs < 500)
            return;
        g_lastWantedProtectionMs = now;

        // Reapply the zero-star ceiling in case another game script changes it.
        // Clear both a current level and queued crime escalation every half-second.
        ScriptCommand(0x01F0).I(0).Run(); // SET_MAX_WANTED_LEVEL 0
        ScriptCommand(0x010D).I(0).I(0).Run(); // ALTER_WANTED_LEVEL player 0 to level 0
        ScriptCommand(0x0110).I(0).Run();       // CLEAR_WANTED_LEVEL player 0
    }


    void UpdateWantedLevelSwatDispatch(void* player)
    {
        if (!player)
            return;

        int wantedLevel = 0;
        if (!ScriptCommand(0x01C0).I(0).Out(&wantedLevel).Run())
            return;

        if (wantedLevel < policeai::kSwatWantedLevelThreshold)
        {
            g_swatWantedDispatchTriggered = false;
            return;
        }

        // LAPD1's intentional never-wanted mode must not dispatch SWAT.
        if (g_neverWantedApplied ||
            !policeai::ShouldAutoDispatchSwat(wantedLevel, g_swatWantedDispatchTriggered))
            return;

        bool swatAlreadyQueued = g_backupAgency == BackupAgency::SWAT &&
            (g_pendingBackup > 0 || g_backupVehicleHandle >= 0);
        for (const BackupRequest& request : g_backupRequestQueue)
            if (request.agency == BackupAgency::SWAT)
            {
                swatAlreadyQueued = true;
                break;
            }

        if (swatAlreadyQueued)
        {
            g_swatWantedDispatchTriggered = true;
            return;
        }

        if (g_backupRequestQueue.size() >= 8)
            return;

        const uint64_t now = NowMs();
        if (policeai::IsBackupRequestOnCooldown(now, g_lastBackupRequestAtMs))
            return;

        const size_t queueSizeBefore = g_backupRequestQueue.size();
        RequestBackup(player, BackupAgency::SWAT);
        if (g_backupRequestQueue.size() > queueSizeBefore)
        {
            g_swatWantedDispatchTriggered = true;
            WriteLog("INFO", "Native wanted-level response: dispatched SWAT backup at %d wanted stars.", wantedLevel);
        }
    }

    void DeleteCruiser()
    {
        g_pendingCruiserSpawn = false;
        const bool preserveCruiserVehicle =
            g_cruiserHandle >= 0 && HasExternalVehicleOccupant(g_cruiserHandle);
        if (g_cruiserSirenActive && g_cruiserHandle >= 0 &&
            g_getVehicle && g_getVehicle(g_cruiserHandle))
            ScriptCommand(0x0397).I(g_cruiserHandle).I(0).Run();
        if (g_cruiserDriverHandle >= 0 && g_getPed && g_getPed(g_cruiserDriverHandle))
            ScriptCommand(0x009B).I(g_cruiserDriverHandle).Run(); // DELETE_CHAR
        if (g_cruiserHandle >= 0 && g_getVehicle && g_getVehicle(g_cruiserHandle))
        {
            if (preserveCruiserVehicle)
                WriteLog("INFO", "Preserving occupied patrol cruiser during cleanup. vehicle=%d.", g_cruiserHandle);
            else
                ScriptCommand(0x00A6).I(g_cruiserHandle).Run(); // DELETE_CAR
        }
        g_cruiserDriverHandle = -1;
        g_cruiserHandle = -1;
        g_cruiserTargetHandle = -1;
        g_cruiserSirenActive = false;
        g_lastCruiserOrderMs = 0;
        g_lastCruiserModelRequestMs = 0;
    }

    void DispatchCruiser(void* player)
    {
        if (!player || *(int8_t*)((uint8_t*)player + kPedArea) != 0)
        {
            Toast("Police cruiser dispatch is available outdoors only.");
            return;
        }

        void* existingCar = g_cruiserHandle >= 0 && g_getVehicle ? g_getVehicle(g_cruiserHandle) : nullptr;
        void* existingDriver = g_cruiserDriverHandle >= 0 && g_getPed ? g_getPed(g_cruiserDriverHandle) : nullptr;
        if (existingCar && existingDriver &&
            *(float*)((uint8_t*)existingDriver + kPedHealth) > 0.0f &&
            IsInVehicle(existingDriver) &&
            *reinterpret_cast<void**>((uint8_t*)existingDriver + kPedVehicle) == existingCar)
        {
            g_lastCruiserOrderMs = 0;
            Toast("Patrol cruiser redirected.");
            return;
        }
        if (g_cruiserHandle >= 0 || g_cruiserDriverHandle >= 0)
        {
            const int requestedTarget = g_cruiserTargetHandle;
            DeleteCruiser();
            g_cruiserTargetHandle = requestedTarget;        }

        if (g_pendingCruiserSpawn)
        {
            Toast("Patrol cruiser is being prepared.");
            return;        }

        g_pendingCruiserSpawn = true;
        g_cruiserPoolWarning = false;
        g_lastCruiserModelRequestMs = 0;
        Toast("Patrol cruiser requested.");
    }

    void UpdateCruiser(void* player, uint64_t now)
    {
        if (!g_pendingCruiserSpawn && g_cruiserHandle < 0)
            return;
        if (!player || *(int8_t*)((uint8_t*)player + kPedArea) != 0)
            return;

        if (g_pendingCruiserSpawn)
        {
            if (!ScriptCommand(0x0248).I(kLAPDCruiserModel).Run())
            {
                if (now - g_lastCruiserModelRequestMs > 1000)
                {
                    ScriptCommand(0x0247).I(kLAPDCruiserModel).Run();
                    g_lastCruiserModelRequestMs = now;
                }
                return;
            }

            if (!ScriptCommand(0x0248).I(kLAPD1Model).Run())
            {
                if (now - g_lastCruiserModelRequestMs > 1000)
                {
                    ScriptCommand(0x0247).I(kLAPD1Model).Run();
                    g_lastCruiserModelRequestMs = now;
                }
                return;
            }

            if (!VehiclePoolHasRoom())
            {
                if (!g_cruiserPoolWarning)
                {
                    Toast("Police AI: vehicle pool is nearly full.");
                    g_cruiserPoolWarning = true;
                }
                g_pendingCruiserSpawn = false;
                return;
            }

            const Vec3 playerPosition = PedPosition(player);
            const float heading = *(float*)((uint8_t*)player + 0x6C4);
            const float spawnAngle = heading + 3.14159265f;
            Vec3 spawn{
                playerPosition.x + std::cos(spawnAngle) * 18.0f,
                playerPosition.y + std::sin(spawnAngle) * 18.0f,
                playerPosition.z
            };

            int carHandle = -1;
            ScriptCommand(0x00A5)
                .I(kLAPDCruiserModel)
                .F(spawn.x)
                .F(spawn.y)
                .F(spawn.z)
                .Out(&carHandle)
                .Run();

            if (carHandle < 0 || !g_getVehicle || !g_getVehicle(carHandle))
            {
                Toast("Police cruiser could not be created.");
                g_pendingCruiserSpawn = false;
                return;
            }

            if (!PedPoolHasRoom())
            {
                ScriptCommand(0x00A6).I(carHandle).Run();
                Toast("Police AI: not enough pedestrian pool space for a cruiser driver.");
                g_pendingCruiserSpawn = false;
                return;
            }

            int driverHandle = -1;
            ScriptCommand(0x009A)
                .I(6)
                .I(kLAPD1Model)
                .F(spawn.x)
                .F(spawn.y)
                .F(spawn.z - 1.0f)
                .Out(&driverHandle)
                .Run();

            if (driverHandle < 0 || !g_getPed || !g_getPed(driverHandle))
            {
                ScriptCommand(0x00A6).I(carHandle).Run();
                Toast("Police cruiser driver could not be created.");
                g_pendingCruiserSpawn = false;
                return;
            }

            ScriptCommand(0x0175).I(carHandle).F(heading * 57.29578f).Run(); // SET_CAR_HEADING
            ScriptCommand(0x072A).I(driverHandle).I(carHandle).Run(); // PUT_CHAR_INTO_CAR_DRIVER_SEAT

            void* driverPed = g_getPed ? g_getPed(driverHandle) : nullptr;
            void* cruiserCar = g_getVehicle ? g_getVehicle(carHandle) : nullptr;
            if (!driverPed || !cruiserCar || !IsInVehicle(driverPed) ||
                *reinterpret_cast<void**>((uint8_t*)driverPed + kPedVehicle) != cruiserCar ||
                GetVehicleDriverHandle(carHandle) != driverHandle)
            {
                ScriptCommand(0x009B).I(driverHandle).Run();
                ScriptCommand(0x00A6).I(carHandle).Run();
                Toast("Police cruiser driver could not enter the vehicle.");
                g_pendingCruiserSpawn = false;
                return;
            }

            g_cruiserHandle = carHandle;
            g_cruiserDriverHandle = driverHandle;
            g_cruiserPoolWarning = false;
            g_pendingCruiserSpawn = false;
            g_lastCruiserOrderMs = 0;
            logger->Info("Police cruiser created with vehicle %d and driver %d.", carHandle, driverHandle);
            WriteLog("INFO", "Police cruiser created vehicle=%d driver=%d.", carHandle, driverHandle);
        }

        if (g_cruiserHandle < 0 || g_cruiserDriverHandle < 0 || !player)
            return;

        void* car = g_getVehicle ? g_getVehicle(g_cruiserHandle) : nullptr;
        void* driver = g_getPed ? g_getPed(g_cruiserDriverHandle) : nullptr;
        if (!car || !driver || *(float*)((uint8_t*)driver + kPedHealth) <= 0.0f ||
            !IsInVehicle(driver) ||
            *reinterpret_cast<void**>((uint8_t*)driver + kPedVehicle) != car ||
            GetVehicleDriverHandle(g_cruiserHandle) != g_cruiserDriverHandle)
        {
            const bool occupiedByExternalPed =
                car && HasExternalVehicleOccupant(g_cruiserHandle);
            DeleteCruiser();
            Toast(occupiedByExternalPed
                ? "Patrol cruiser is occupied. AI tracking released and the vehicle was preserved."
                : "Patrol cruiser is no longer available.");
            return;
        }

        void* suspect = g_cruiserTargetHandle >= 0
            ? GetVehicleSuspectByHandle(g_cruiserTargetHandle, player) : nullptr;
        if (g_cruiserTargetHandle >= 0 && !suspect)
        {
            WriteLog("INFO", "Vehicle pursuit target %d is no longer valid. Returning cruiser to player.", g_cruiserTargetHandle);
            g_cruiserTargetHandle = -1;
        }

        const bool pursuing = suspect != nullptr;
        if (g_cruiserSirenActive != pursuing)
        {
            ScriptCommand(0x0397).I(g_cruiserHandle).I(pursuing ? 1 : 0).Run();
            g_cruiserSirenActive = pursuing;
            WriteLog("INFO", "Patrol cruiser siren %s.", pursuing ? "enabled for vehicle pursuit" : "disabled after pursuit");
        }
        const uint64_t orderInterval = pursuing ? 3500 : 5000;
        if (g_lastCruiserOrderMs && now - g_lastCruiserOrderMs < orderInterval)
            return;

        Vec3 target{};
        float speed = 12.0f;
        if (pursuing)
        {
            const Vec3 suspectPosition = PedPosition(suspect);
            const float suspectHeading = *(float*)((uint8_t*)suspect + 0x6C4);
            const float followAngle = suspectHeading + 3.14159265f;
            target = {
                suspectPosition.x + std::cos(followAngle) * 8.0f,
                suspectPosition.y + std::sin(followAngle) * 8.0f,
                suspectPosition.z
            };
            speed = 15.0f;
        }
        else
        {
            const Vec3 playerPosition = PedPosition(player);
            const float heading = *(float*)((uint8_t*)player + 0x6C4);
            const float sideAngle = heading + 1.5707963f;
            target = {
                playerPosition.x + std::cos(sideAngle) * 7.0f,
                playerPosition.y + std::sin(sideAngle) * 7.0f,
                playerPosition.z
            };
        }

        ScriptCommand(0x05D1)
            .I(g_cruiserDriverHandle)
            .I(g_cruiserHandle)
            .F(target.x)
            .F(target.y)
            .F(target.z)
            .F(speed)
            .I(0)
            .I(kLAPDCruiserModel)
            .I(kBackupResponseDrivingStyle)
            .Run(); // TASK_CAR_DRIVE_TO_COORD
        g_lastCruiserOrderMs = now;
    }

    void StartVehiclePursuit(void* player)
    {
        if (!player || *(int8_t*)((uint8_t*)player + kPedArea) != 0)
        {
            Toast("Vehicle pursuit is available outdoors only.");
            return;
        }

        const int suspectHandle = FindNearestVehicleCriminal(player, 220.0f);
        if (suspectHandle < 0)
        {
            Toast("No nearby criminal vehicle was found.");
            return;
        }

        g_cruiserTargetHandle = suspectHandle;
        if (!g_pendingCruiserSpawn)
            DispatchCruiser(player);
        else
            g_lastCruiserOrderMs = 0;
        WriteLog("INFO", "Vehicle pursuit started. Suspect handle=%d.", suspectHandle);
        Toast("Patrol cruiser is pursuing the nearest criminal vehicle.");
    }

    void DisablePoliceAI(bool deleteOfficers)
    {
        g_enabled = false;
        g_colt45AnimationLoaded = false;
        g_lastColt45AnimationCheckMs = 0;
        g_pendingBackup = 0;
        g_suspectHandle = -1;
        SetMode(OfficerMode::Off);
        if (deleteOfficers)
        {
            DeleteOfficers();
            DeleteCruiser();
        }
    }

    void EnterNearestPatrolCruiserAsPassenger(void* player)
    {
        if (!player || !g_getPedRef || !g_vehiclePoolSlotAddress || !g_getVehicle)
        {
            Toast("Patrol cruiser boarding is unavailable.");
            WriteLog("WARN", "Patrol cruiser boarding rejected because player or vehicle-pool references are unavailable.");
            return;
        }

        if (IsInVehicle(player))
        {
            Toast("Exit your current vehicle first.");
            return;
        }

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0)
        {
            Toast("Could not identify the player.");
            return;
        }

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
        {
            Toast("Vehicle pool is unavailable.");
            return;
        }

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || size <= 0)
        {
            Toast("No patrol cruisers found nearby.");
            return;
        }

        const Vec3 playerPosition = PedPosition(player);
        const int8_t playerArea = *(int8_t*)((uint8_t*)player + kPedArea);
        constexpr float kMaxPatrolCruiserDistanceSquared = 55.0f * 55.0f;
        float nearestDistance = kMaxPatrolCruiserDistanceSquared;
        int nearestVehicle = -1;
        int nearestDriver = -1;
        int nearestSeat = -1;

        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;

            const int vehicleHandle = (index << 8) | (uint8_t)map[index];
            void* vehicle = g_getVehicle(vehicleHandle);
            if (!vehicle || vehicleHandle == g_backupVehicleHandle ||
                vehicleHandle == g_airSupportVehicleHandle ||
                IsManagedConvoyVehicle(vehicleHandle))
                continue;

            int model = 0;
            if (!ScriptCommand(0x0441).I(vehicleHandle).Out(&model).Run() ||
                model != kLAPDCruiserModel)
                continue;

            const int driverHandle = GetVehicleDriverHandle(vehicleHandle);
            void* driver = driverHandle >= 0 ? g_getPed(driverHandle) : nullptr;
            if (!driver || driver == player ||
                *(int16_t*)((uint8_t*)driver + kPedModel) < 0 ||
                *(float*)((uint8_t*)driver + kPedHealth) <= 0.0f ||
                *(int32_t*)((uint8_t*)driver + kPedType) != kCopPedType ||
                *(int8_t*)((uint8_t*)driver + kPedArea) != playerArea)
                continue;

            const int passengerCapacity = GetVehiclePassengerCapacity(vehicleHandle);
            int freeSeat = -1;
            for (int seat = 0; seat < passengerCapacity; ++seat)
            {
                if (IsVehiclePassengerSeatFree(vehicleHandle, seat))
                {
                    freeSeat = seat;
                    break;
                }
            }
            if (freeSeat < 0)
                continue;

            Vec3 vehiclePosition{};
            if (!ScriptCommand(0x00AA).I(vehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z)).Run())
                continue;

            const float distance = DistanceSquared(playerPosition, vehiclePosition);
            if (distance >= nearestDistance)
                continue;

            nearestDistance = distance;
            nearestVehicle = vehicleHandle;
            nearestDriver = driverHandle;
            nearestSeat = freeSeat;
        }

        if (nearestVehicle < 0 || nearestSeat < 0)
        {
            Toast("No nearby occupied LAPD patrol cruiser with an empty passenger seat.");
            WriteLog("INFO", "No eligible LAPD patrol cruiser found within 55 metres. Player remains on foot.");
            return;
        }

        // 05CA is TASK_ENTER_CAR_AS_PASSENGER. The officer remains the driver.
        ScriptCommand(0x05CA).I(playerHandle).I(nearestVehicle).I(15000).I(nearestSeat).Run();
        WriteLog("INFO", "Player ordered to board occupied LAPD patrol cruiser as passenger. player=%d driver=%d vehicle=%d seat=%d distance=%.1f.",
            playerHandle, nearestDriver, nearestVehicle, nearestSeat, std::sqrt(nearestDistance));
        Toast("Joining the LAPD patrol cruiser as a passenger.");
    }

    void HandleAction(int action, void* player)
    {
        if (action == 0)
        {
            if (g_enabled)
            {
                DisablePoliceAI(true);
                Toast("Police AI disabled.");
                return;
            }

            if (!IsLAPD1Player(player))
            {
                WriteLog("WARN", "Enable rejected: player model is not LAPD1.");
                Toast("Police AI requires the LAPD1 player model, ID 280.");
                return;
            }

            g_enabled = true;
            SetMode(OfficerMode::Follow);
            RequestPoliceAnimations();
            Toast("Police AI enabled. Your character remains under your control.");
            return;
        }

        if (action == 1)
        {
            DisablePoliceAI(true);
            Toast("Police AI stopped. Your controls were not changed.");
            return;
        }

        if (!g_enabled || !IsLAPD1Player(player))
        {
            WriteLog("WARN", "Action %d rejected because Police AI is disabled or player model changed.", action);
            Toast("Enable Police AI while using LAPD1 first.");
            return;
        }

        if (action != 2 && action != 3 && action != 11 && action != 20 && action != 21 && action != 22 &&
            action != 25 && action != 26 && action != 27 && action != 28 && action != 29 && action != 30 && g_officers.empty() && g_pendingBackup <= 0)
        {
            WriteLog("WARN", "Action %d rejected because no officers are assigned.", action);
            Toast("Call backup first to assign officers to your team.");
            return;
        }

        WriteLog("INFO", "Executing Police AI action %d.", action);
        switch (action)
        {
            case 30:
                EnterNearestPatrolCruiserAsPassenger(player);
                break;
            case 2:
                RequestBackup(player);
                break;
            case 25:
                RequestBackup(player, BackupAgency::SWAT);
                break;
            case 26:
                RequestBackup(player, BackupAgency::FBI);
                break;
            case 29:
                RequestBackup(player, BackupAgency::Military);
                break;
            case 27:
                RequestAirSupport(player);
                break;
            case 28:
                DismissAirSupportBackup(player, NowMs());
                break;
            case 3:
                if (g_officers.empty())
                    RequestBackup(player);
                else
                {
                    SetMode(OfficerMode::Follow);
                    Toast("Officer team following.");
                }
                break;
            case 4:
                SetMode(OfficerMode::Hold);
                Toast("Officer team ordered to hold position.");
                break;
            case 5:
                SetMode(OfficerMode::Patrol);
                Toast("Officers are patrolling independently.");
                break;
            case 6:
                SetMode(OfficerMode::Follow);
                Toast("Officers following your position.");
                break;
            case 7:
                SetMode(OfficerMode::Hold);
                Toast("Officers holding position.");
                break;
            case 8:
            {
                const int suspect = FindNearestCriminal(player, 65.0f);
                if (suspect < 0)
                {
                    SetMode(OfficerMode::Hold);
                    for (int handle : g_officers)
                        ScriptCommand(0x05C8).I(handle).Run(); // TASK_LOOK_AROUND
                    Toast("No nearby criminal ped found to investigate.");
                }
                else
                {
                    SetMode(OfficerMode::Investigate, suspect);
                    Toast("Officers investigating the nearest criminal ped.");
                }                break;
            }
            case 9:
            {
                const int suspect = FindNearestCriminal(player, 90.0f);
                if (suspect < 0)                {
                    Toast("No nearby criminal ped found for pursuit.");
                }
                else                {
                    SetMode(OfficerMode::Pursuit, suspect);
                    Toast("Pursuit started against the nearest criminal ped.");
                }
                break;
            }
            case 10:
            {
                const int suspect = FindNearestCriminal(player, 45.0f);
                if (suspect < 0)
                {
                    Toast("No nearby criminal ped found for arrest.");
                }
                else
                {
                    SetMode(OfficerMode::Arrest, suspect);
                    Toast("Officers approaching. The suspect will be ordered to raise their hands.");
                }
                break;
            }
            case 13:
            case 23:
                if (g_backupIsHelicopter)
                    Toast("SWAT officers remain aboard their helicopter.");
                else
                    OrderRideAlong(player);
                break;
            case 24:
                // Pressing USE CRUISER again while escorting switches formation.
                if (g_convoyModeActive && g_convoyForceAll)
                {
                    g_convoySingleFile = !g_convoySingleFile;
                    Toast(g_convoySingleFile
                        ? "Escort formation: single file behind you."
                        : "Escort formation: left, right and rear.");
                    WriteLog("INFO", "Escort formation changed. single_file=%d.", g_convoySingleFile ? 1 : 0);
                    break;
                }
                if (g_backupIsHelicopter)
                {
                    Toast("SWAT helicopter transport cannot be changed to a patrol car.");
                    break;
                }
                {
                    int playerHandle = -1;
                    int playerVehicleHandle = -1;
                    int playerVehicleModel = 0;
                    int playerVehicleDriver = -1;
                    bool playerIsOnBike = false;
                    const bool playerDriving = ResolvePlayerDrivingVehicle(player,
                        playerHandle, playerVehicleHandle, playerVehicleModel,
                        playerVehicleDriver, playerIsOnBike);
                    WriteLog(playerDriving ? "INFO" : "WARN",
                        "USE CRUISER button vehicle check. player=%d selected_vehicle=%d model=%d driver=%d is_bike=%d driving=%d.",
                        playerHandle, playerVehicleHandle, playerVehicleModel,
                        playerVehicleDriver, playerIsOnBike ? 1 : 0,
                        playerDriving ? 1 : 0);
                    if (!playerDriving)
                    {
                        Toast("Police AI could not confirm you as the driver. Check policeai.log for vehicle details.");
                        break;
                    }
                }
                SetMode(OfficerMode::Follow);
                g_convoyModeActive = true;
                g_convoyForceAll = true;
                g_convoyPoolWarning = false;
                g_convoyPendingOfficerHandles.clear();
                g_convoyNextHoldAtMs = 0;
                g_backupTransportMode = BackupTransportMode::PatrolCruiser;
                g_backupChoiceDeadlineAtMs = 0;
                g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
                g_rideAlongPendingHandles.clear();
                g_rideAlongPendingSeats.clear();
                g_rideAlongPendingSinceMs.clear();
                g_rideAlongBoardedHandles.clear();
                g_rideAlongAttemptedHandles.clear();
                g_convoyExitStates.clear();
                g_rideAlongVehicleHandle = -1;
                g_rideAlongPlayerExited = false;
                g_lastRideAlongOrderMs = 0;
                g_backupPatrolWanderIssued = false;
                for (int handle : g_officers)
                {
                    QueueConvoyOfficer(handle);
                    // Pending officers are deliberately not given TASK_STAND_STILL.
                    // They remain under normal Follow/Protect AI until a cruiser is
                    // found and an escort vehicle assignment is actually reserved.
                }
                if (g_backupVehicleHandle >= 0 && g_backupArrivalHandled && !g_backupIsHelicopter)
                    IssueBackupArrivalExitTasks(g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr);
                Toast("Officers are preparing individual cruisers to escort you from behind and both sides.");
                WriteLog("INFO", "Backup transport set to individual escort cruiser formation. force_all=%d.",
                    g_convoyForceAll ? 1 : 0);
                break;
            case 14:
                OrderOfficersExitVehicles(player);
                break;
            case 15:
                SetMode(OfficerMode::Guard);
                PlayAnimationForOfficers("Coplook_nod", "COP_AMBIENT", false, 5300);
                g_actionHoldUntilMs = NowMs() + 5600;
                Toast("Officers greeted you and are keeping watch.");
                break;
            case 16:
                SetMode(OfficerMode::Guard);
                PlayAnimationForOfficers("Coplook_think", "COP_AMBIENT", false, 3300);
                g_actionHoldUntilMs = NowMs() + 3800;
                Toast("Officer conversation started.");
                break;
            case 17:
                SetMode(OfficerMode::Guard);
                Toast("Officers are taking positions around you.");
                break;
            case 19:
            {
                static const char* gestures[] = {"CopTraf_Stop", "CopTraf_Come", "CopTraf_Left", "CopTraf_Away"};
                static const char* lines[] = {
                    "Traffic, stop. Hold your position.",
                    "Traffic, move forward when clear.",
                    "Directing traffic to the left.",
                    "Traffic, move along."
                };
                bool played = false;
                for (int handle : g_officers)
                {
                    if (PlayAnimation(handle, gestures[g_trafficGestureIndex], "POLICE", false, 2500))
                    {
                        if (g_mode == OfficerMode::Guard)
                            g_guardAnimated.push_back(handle);
                        played = true;
                        break;
                    }
                }
                g_trafficGestureIndex = (g_trafficGestureIndex + 1) % 4;
                g_actionHoldUntilMs = NowMs() + 3000;
                Toast(played ? "Officer traffic signal animation played." : "Traffic animation data is loading or no officer is on foot.");
                break;
            }
            case 20:
                g_cruiserTargetHandle = -1;
                DispatchCruiser(player);
                break;
            case 21:
                DeleteCruiser();
                Toast("Patrol cruiser AI dismissed. Occupied vehicles are preserved.");
                break;
            case 22:
                StartVehiclePursuit(player);
                break;
            default:
                break;
        }
    }

    void ProcessActionQueue(void* player)
    {
        for (;;)
        {
            int action = -1;
            {
                std::lock_guard<std::mutex> lock(g_actionMutex);
                if (g_actionQueue.empty())
                    break;
                action = g_actionQueue.front();
                g_actionQueue.pop_front();
            }
            HandleAction(action, player);
        }
    }

    void PruneOfficers()
    {
        g_officers.erase(std::remove_if(g_officers.begin(), g_officers.end(),
            [](int handle) {
                void* ped = g_getPed ? g_getPed(handle) : nullptr;
                return handle < 0 || !ped || ScriptCommand(0x0118).I(handle).Run();
            }), g_officers.end());
    }

    void UpdatePoliceAI(uint64_t now)
    {
        if (!g_enabled)
            return;

        // Do not return COP weapon skill until its backing COLT45 animation
        // block is actually loaded. This avoids selecting an unavailable
        // animation association while RenderWare updates the ped hierarchy.
        if (!g_colt45AnimationLoaded &&
            (!g_lastColt45AnimationCheckMs || now - g_lastColt45AnimationCheckMs >= 500))
        {
            g_lastColt45AnimationCheckMs = now;
            if (ScriptCommand(0x04EE).S("COLT45").Run())
            {
                g_colt45AnimationLoaded = true;
                WriteLog("INFO", "COLT45 animation block confirmed loaded. Native COP weapon skill is now enabled for LAPD1.");
            }
        }

        PruneOfficers();
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!player)
        {
            if (!g_lastPlayerMissingMs)
                g_lastPlayerMissingMs = now;
            if (now - g_lastPlayerMissingMs > 8000)
            {
                logger->Print(LogP_Warn, "Police AI disabled because the player ped remained unavailable.");
                DisablePoliceAI(true);
            }
            return;
        }

        g_lastPlayerMissingMs = 0;
        if (!IsLAPD1Player(player))
        {
            logger->Info("Police AI stopped because the player no longer uses LAPD1 model 280.");
            DisablePoliceAI(true);
            Toast("Police AI stopped. Switch back to LAPD1 to use it.");
            return;
        }

        EnsureLAPD1PlayerLoadout(player);
        UpdateBackupSpawning(player, now);
        UpdateBackupVehicle(player, now);
        UpdateCruiser(player, now);
        UpdateAutomaticRideAlong(player, now);
        UpdateBackupConvoy(player, now);
        UpdateAutomaticPlayerDefense(player);
        ApplyMode(player, now);
    }

    void GameThreadTick()
    {
        const uint64_t now = NowMs();

        if (now - g_lastTickMs < 120)
            return;
        g_lastTickMs = now;

        SetPoliceCrashStage(1); // player lookup and wanted-level protection
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;

        // Preserve the local player's selected weapon and native player type.
        // Stage markers are written only on fatal crashes, not every tick.
        UpdateNeverWanted(player);
        SetPoliceCrashStage(2); // LAPD1 ambient recognition
        UpdateLAPD1Recognition(player, now);
        SetPoliceCrashStage(3); // native gang relationship override
        UpdateLAPD1GangChallengeSuppression(player);
        SetPoliceCrashStage(4); // LAPD1 speech entity and voice playback
        UpdateLAPD1Voice(player, now);
        SetPoliceCrashStage(5); // wanted-level SWAT dispatch and queued UI actions
        UpdateWantedLevelSwatDispatch(player);
        ProcessActionQueue(player);
        // Actions can create timed tasks using NowMs(). Refresh the tick time
        // after processing them so every scheduler sees a timestamp that is
        // not older than the work just queued in this same frame.
        const uint64_t updateNow = NowMs();
        SetPoliceCrashStage(6); // backup voice playback
        UpdateBackupVoiceLine(updateNow);
        SetPoliceCrashStage(7); // backup spawning, officers, vehicles and convoy
        UpdatePoliceAI(updateNow);
        // Air support has its own lifecycle and must continue its departure
        // after STOP AI disables the ground-officer controller.
        SetPoliceCrashStage(8); // helicopter and air-support lifecycle
        UpdateAirSupport(player, updateNow);
        SetPoliceCrashStage(9); // shared scripted task-record pressure diagnostics
        UpdateTaskRecordDiagnostics(NowMs());
        SetPoliceCrashStage(0);
    }
 
    bool HookApplicationTick(float deltaTime)
    {
        const bool keepRunning = g_originalApplicationTick
            ? g_originalApplicationTick(deltaTime)
            : true;

        // Run outside CRunningScript::Process. SA:COOP tracks CurrentScript()
        // while a script is executing and uses it to classify script-created
        // peds and vehicles. Running Police AI's ProcessOneCommand calls from
        // inside that scope makes the multiplayer hooks mistake our officers
        // and cruisers for objects created by the active mission script.
        static thread_local bool insidePoliceTick = false;
        if (!g_unloading && !insidePoliceTick)
        {
            insidePoliceTick = true;
            GameThreadTick();
            insidePoliceTick = false;
        }
        return keepRunning;
    }



    void JNICALL OnPoliceAction(JNIEnv*, jclass, jint action)
    {
        std::lock_guard<std::mutex> lock(g_actionMutex);
        if (g_actionQueue.size() < 16)
            g_actionQueue.push_back((int)action);
    }

    void AttachOverlayOnUiThread(void*)
    {
        JNIEnv* env = aml->GetJNIEnvironment();
        if (!env || !g_overlay || !g_activity)
        {
            logger->Error("Could not attach Police AI controls. JNI references are unavailable.");
            return;
        }

        jclass overlayClass = env->GetObjectClass(g_overlay);
        if (!overlayClass)
        {
            logger->Error("Could not resolve Police AI overlay class.");
            return;
        }

        jmethodID attachMethod = env->GetMethodID(overlayClass, "attach", "(Landroid/app/Activity;)V");
        if (!attachMethod)
        {
            if (env->ExceptionCheck()) env->ExceptionClear();
            logger->Error("Could not resolve Police AI overlay attach method.");
            env->DeleteLocalRef(overlayClass);
            return;
        }

        env->CallVoidMethod(g_overlay, attachMethod, g_activity);
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            logger->Error("Police AI overlay attachment failed.");
        }
        else
        {
            logger->Info("Police AI control panel attached.");
            WriteLog("INFO", "Android overlay successfully attached.");
        }
        env->DeleteLocalRef(overlayClass);
    }

    bool ValidateTargetGame()
    {
        const char* packageName = aml->GetRealCurrentGame();
        if (!packageName || std::strcmp(packageName, kGamePackage) != 0)
        {
            logger->Error("Unsupported package. Police AI supports GTA SA Classic 2.11.311 only.");
            return false;
        }

        const char* versionName = aml->GetAppVersionName();
        if (!versionName || std::strcmp(versionName, kGameVersion) != 0)
        {
            logger->Error("Unsupported GTA SA version. Expected %s, detected %s.",
                          kGameVersion, versionName ? versionName : "<unknown>");
            return false;
        }

        g_gameBase = aml->GetLib("libGame.so");
        if (!g_gameBase)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            return false;
        }

        return VerifyExactGameBuild();
    }

    bool BindGameplayBackend()
    {
        g_scriptInit = Resolve<ScriptInitFn>("_ZN14CRunningScript4InitEv");
        g_getPedWeaponSkill = Resolve<GetPedWeaponSkillFn>("_ZN4CPed14GetWeaponSkillE11eWeaponType");
        g_pedSayScript = Resolve<PedSayScriptFn>("_ZN4CPed9SayScriptEihhh");
        g_pedSayContext = Resolve<PedSayContextFn>("_ZN4CPed3SayEtjfhhh");
        g_getPedTypeAcquaintances = Resolve<GetPedTypeAcquaintancesFn>("_ZN8CPedType23GetPedTypeAcquaintancesEii");
        g_setPedTypeAsAcquaintance = Resolve<SetPedTypeAsAcquaintanceFn>("_ZN8CPedType24SetPedTypeAsAcquaintanceEiii");
        g_clearPedTypeAsAcquaintance = Resolve<ClearPedTypeAsAcquaintanceFn>("_ZN8CPedType26ClearPedTypeAsAcquaintanceEiii");
        g_pedGetTalking = Resolve<PedGetTalkingFn>("_ZN4CPed13GetPedTalkingEv");
        g_pedSpeechInitialise = Resolve<PedSpeechInitialiseFn>("_ZN23CAEPedSpeechAudioEntity10InitialiseEP8CEntity");
        g_pedSpeechStop = Resolve<PedSpeechStopFn>("_ZN23CAEPedSpeechAudioEntity17StopCurrentSpeechEv");
        g_pedSetDefaultDecisionMaker = Resolve<PedSetDefaultDecisionMakerFn>("_ZN4CPed26SetPedDefaultDecisionMakerEv");
        if (g_pedSayScript)
            WriteLog("INFO", "Native CPed::SayScript resolved for original scripted ped voice playback.");
        else
            WriteLog("WARN", "Native CPed::SayScript was not found. Mission-audio fallback will be used.");
        WriteLog(g_pedSayContext && g_pedGetTalking && g_pedSpeechInitialise && g_pedSpeechStop ? "INFO" : "WARN",
            "LAPD1 native speech backend: Say=%d GetPedTalking=%d SpeechInitialise=%d StopCurrentSpeech=%d.",
            g_pedSayContext ? 1 : 0, g_pedGetTalking ? 1 : 0,
            g_pedSpeechInitialise ? 1 : 0, g_pedSpeechStop ? 1 : 0);
        if (g_pedSetDefaultDecisionMaker)
            WriteLog("INFO", "Native CPed::SetPedDefaultDecisionMaker resolved for backup NPC threat awareness.");
        else
            WriteLog("WARN", "Native CPed::SetPedDefaultDecisionMaker unavailable. Explicit backup threat scanning remains active.");
        if (g_getPedWeaponSkill &&
            aml->Hook((void*)g_getPedWeaponSkill, (void*)HookGetPedWeaponSkill,
                      (void**)&g_originalGetPedWeaponSkill))
        {
            g_coltCopWeaponSkillHookInstalled = true;
            WriteLog("INFO", "Native CPed::GetWeaponSkill override installed for LAPD1 Colt .45 COP animations.");
        }
        else
        {
            WriteLog("WARN", "Could not hook CPed::GetWeaponSkill. LAPD1 Colt .45 will retain the game's default animation skill.");
        }
        g_processOneCommand = Resolve<ProcessOneCommandFn>("_ZN14CRunningScript17ProcessOneCommandEv");
        g_findPlayerPed = Resolve<FindPlayerPedFn>("_Z13FindPlayerPedi");
        g_getPed = Resolve<GetPedFn>("_ZN6CPools6GetPedEi");
        g_getPedRef = Resolve<GetPedRefFn>("_ZN6CPools9GetPedRefEP4CPed");
        g_findPlayerVehicle = Resolve<FindPlayerVehicleFn>("_Z17FindPlayerVehicleib");
        g_getVehicleRef = Resolve<GetVehicleRefFn>("_ZN6CPools13GetVehicleRefEP8CVehicle");
        g_getVehicle = Resolve<GetVehicleFn>("_ZN6CPools10GetVehicleEi");
        g_pedPoolSlotAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN6CPools11ms_pPedPoolE");
        g_vehiclePoolSlotAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN6CPools15ms_pVehiclePoolE");
        g_scriptedTaskRecordsAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN22CPedScriptedTaskRecord16ms_scriptedTasksE");
        WriteLog(g_scriptedTaskRecordsAddress ? "INFO" : "WARN",
            "SA:COOP scripted task-record monitor %s. Duplicate active task suppression %s.",
            g_scriptedTaskRecordsAddress ? "resolved" : "unavailable",
            g_scriptedTaskRecordsAddress ? "enabled" : "disabled");

        WriteLog("INFO", "SWAT backup uses a ground-based Enforcer truck with four model-285 officers.");

        const uintptr_t applicationTickAddress = (uintptr_t)aml->GetSym(g_gameBase, "_Z18OS_ApplicationTickf");
        if (!g_scriptInit || !g_processOneCommand || !g_findPlayerPed || !g_getPed || !g_getPedRef ||
            !g_findPlayerVehicle || !g_getVehicleRef || !g_getVehicle || !g_pedPoolSlotAddress ||
            !g_vehiclePoolSlotAddress || !applicationTickAddress)
        {
            logger->Error("Police AI could not resolve every required 2.11.311 game symbol.");
            return false;
        }

        if (!aml->Hook((void*)applicationTickAddress, (void*)HookApplicationTick,
                       (void**)&g_originalApplicationTick))
        {
            logger->Error("Police AI could not install its OS_ApplicationTick game-thread hook.");
            return false;
        }

        const uintptr_t pedTypeSaveAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN8CPedType4SaveEv");
        if (pedTypeSaveAddress &&
            aml->Hook((void*)pedTypeSaveAddress, (void*)HookPedTypeSave, (void**)&g_originalPedTypeSave))
        {
            g_pedTypeSaveHookInstalled = true;
            WriteLog("INFO", "Native CPedType::Save hook installed to keep LAPD1 gang relationships out of save data.");
        }
        else
        {
            g_pedTypeSaveHookInstalled = false;
            WriteLog("WARN", "Native CPedType::Save hook unavailable. LAPD1 gang relationship overrides will remain disabled to protect save data.");
        }

        WriteLog("INFO", "Native Colt COP weapon-skill override: %s.",
            g_coltCopWeaponSkillHookInstalled ? "INSTALLED" : "MISSING");
        WriteLog(g_getPedTypeAcquaintances ? "INFO" : "WARN",
            "LAPD1 recognition relationship-template lookup: %s.",
            g_getPedTypeAcquaintances ? "RESOLVED" : "UNAVAILABLE");
        WriteLog("INFO", "LAPD1 recognition uses native actor relationship opcodes 077A/077B. Gang challenge suppression uses reversible CPedType relationships with save-time restoration. Player ped type is never modified.");
        logger->Info("Police AI gameplay backend bound to verified GTA SA 2.11.311 ARM64 symbols.");
        WriteLog("INFO", "OS_ApplicationTick hook installed. Police AI updates now run outside active script context.");
        WriteLog("INFO", "Native speech layout: CPed+0x340 size=0x130 initialized=0xB8 voice_type=0xBA voice_id=0xBC.");
        return true;
    }
}

ON_MOD_LOAD()
{
    logger->SetTag("Police AI");
    InitLogFile();
    InitializePoliceCrashLogger();
    WriteLog("INFO", "Mod load callback started.");

    if (!ValidateTargetGame())
    {
        logger->Error("Police AI gameplay remains disabled because the exact game build was not verified.");
        WriteLog("ERROR", "Target package, version, library, or ARM64 build identity validation failed.");
        return;
    }
    WriteLog("INFO", "Target package, version, library, and ARM64 build identity validated.");
    const size_t mappedModules = RefreshPoliceCrashLoggerModuleRanges();
    WriteLog("INFO", "Crash logger refreshed ELF module ranges after libGame.so validation. modules=%zu game_base=0x%zx.", mappedModules, (size_t)g_gameBase);

    if (!BindGameplayBackend())
    {
        logger->Error("Police AI gameplay backend could not be initialized.");
        WriteLog("ERROR", "Required native symbols or script hook could not be initialized.");
        return;
    }
    WriteLog("INFO", "Native gameplay backend initialized.");

    JNIEnv* env = aml->GetJNIEnvironment();
    if (!env)
    {
        logger->Error("AML did not provide a JNI environment.");
        return;
    }

    jobject overlayLocal = aml->InjectSmaliDEX(
        PoliceAIOverlay_dex,
        PoliceAIOverlay_dex_len,
        kOverlayClass);

    if (!overlayLocal)
    {
        logger->Error("AML could not inject the Police AI overlay DEX.");
        return;
    }

    jclass overlayClass = env->GetObjectClass(overlayLocal);
    if (!overlayClass)
    {
        logger->Error("Could not get the injected Police AI overlay class.");
        return;
    }

    JNINativeMethod nativeMethods[] = {
        {
            const_cast<char*>("onPoliceAction"),
            const_cast<char*>("(I)V"),
            reinterpret_cast<void*>(OnPoliceAction)
        }
    };

    if (env->RegisterNatives(overlayClass, nativeMethods, 1) != JNI_OK)
    {
        if (env->ExceptionCheck()) env->ExceptionClear();
        logger->Error("Could not register Police AI callbacks.");
        env->DeleteLocalRef(overlayClass);
        return;
    }

    jobject activity = aml->GetCurrentActivity();
    if (!activity)
    {
        logger->Error("Could not find the current GTA SA Activity.");
        env->DeleteLocalRef(overlayClass);
        return;
    }

    g_overlay = env->NewGlobalRef(overlayLocal);
    g_activity = env->NewGlobalRef(activity);
    env->DeleteLocalRef(overlayClass);

    if (!g_overlay || !g_activity)
    {
        if (g_overlay) env->DeleteGlobalRef(g_overlay);
        if (g_activity) env->DeleteGlobalRef(g_activity);
        g_overlay = nullptr;
        g_activity = nullptr;
        logger->Error("Could not retain the Police AI UI references.");
        return;
    }

    if (!aml->PushToJavaUIThread(AttachOverlayOnUiThread, nullptr))
    {
        logger->Error("Could not schedule Police AI UI attachment.");
        return;
    }

    logger->Info("Police AI 0.9.38 initialized. LAPD1 recognition and gang-challenge suppression use reversible native relationships.");
    WriteLog("INFO", "Overlay attachment scheduled. Police AI 0.9.38 native backend ready.");
}

ON_MOD_UNLOAD()
{
    WriteLog("INFO", "Mod unload callback started.");
    UpdateLAPD1Recognition(nullptr, NowMs());
    RestoreLAPD1GangChallengeRelationships();
    void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
    g_unloading = true;
    g_enabled = false;
    if (g_neverWantedApplied)
    {
        ScriptCommand(0x01F0).I(6).Run();
        g_neverWantedApplied = false;
        g_lastWantedProtectionMs = 0;
    }
    JNIEnv* env = aml ? aml->GetJNIEnvironment() : nullptr;
    if (env && g_overlay && g_activity)
    {
        jclass overlayClass = env->GetObjectClass(g_overlay);
        if (overlayClass)
        {
            jmethodID detachMethod = env->GetMethodID(overlayClass, "detach", "(Landroid/app/Activity;)V");
            if (detachMethod)
            {
                env->CallVoidMethod(g_overlay, detachMethod, g_activity);
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            else if (env->ExceptionCheck())
            {
                env->ExceptionClear();
            }
            env->DeleteLocalRef(overlayClass);
        }

        env->DeleteGlobalRef(g_overlay);
        env->DeleteGlobalRef(g_activity);
    }

    g_overlay = nullptr;
    g_activity = nullptr;
    ShutdownPoliceCrashLogger();
    CloseLogFile();
}