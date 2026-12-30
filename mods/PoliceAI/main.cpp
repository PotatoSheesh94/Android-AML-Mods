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
#include <dlfcn.h>
#include <deque>
#include <mutex>
#include <limits>
#include <vector>
#include "include/ride_along_timing.h"
#include "include/convoy_driving_policy.h"
#include "include/officer_combat_policy.h"
#include "include/shared_protection_policy.h"
#include "include/backup_arrival_policy.h"
#include "include/backup_dispatch_lifecycle_policy.h"
#include "include/backup_disembark_policy.h"
#include "include/backup_driving_policy.h"
#include "include/backup_request_policy.h"
#include "include/backup_wanted_policy.h"
#include "include/backup_follow_policy.h"
#include "include/backup_teleport_policy.h"
#include "include/backup_road_node_policy.h"
#include "include/backup_blip_policy.h"
#include "include/collision_suppression_policy.h"
#include "include/native_crash_guard_policy.h"
#include "include/scripted_task_guard.h"
#include "include/shared_squad_lifecycle.h"
#include "include/npc_revive_ownership_policy.h"
#include "include/player_police_identity_policy.h"
#include "include/tactical_squad_policy.h"
#include "include/service_siren_policy.h"

#include <jni.h>
#include <mod/amlmod.h>
#include <mod/config.h>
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

MYMODCFG(net.potatosheesh.policeai, Police AI, 0.9.166, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.5.0)
END_DEPLIST()

namespace
{
    constexpr const char* kGamePackage = "com.rockstargames.gtasa";
    constexpr const char* kGameVersion = "2.11.311";
    constexpr const char* kPoliceAIVersion = "0.9.166";
    constexpr const char* kOverlayClass = "net.potatosheesh.policeai.PoliceAIOverlay";

    constexpr int kLAPD1Model = 280;
    constexpr int kSFPDModel = 281;
    constexpr int kLVPDModel = 282;
    constexpr int kSwatPedModel = 285;
    constexpr int kFbiPedModel = 286;
    constexpr int kPedPlayerData = 0x540; // SA:COOP CPlayerPed::m_pPlayerData
    constexpr int kPedCreatedBy = 0x548; // CPed::m_nCreatedBy in SA:COOP's exact 2.11.311 source
    constexpr uint64_t kSharedSquadDisconnectGraceMs = 10000;
    constexpr int kColt45WeaponType = 22;
    constexpr int8_t kColt45CopWeaponSkill = 3;
    constexpr int kLAPDCruiserModel = 596;
    constexpr int kSFPDCruiserModel = 597;
    constexpr int kLVPDCruiserModel = 598;
    constexpr int kRangerVehicleModel = 599;
    constexpr int kPredatorModel = 430;
    constexpr int kFBIRancherModel = 490;
    constexpr int kSWATEnforcerModel = 427;
    constexpr int kPoliceMaverickModel = 497;
    constexpr int kPoliceBikeModel = 523; // HPV-1000 police motorcycle
    constexpr int kMotorOfficerPedModel = 284; // LAPDM1 motor officer with leather jacket and helmet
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
    constexpr int kMp5WeaponType = 29; // WEAPONTYPE_MP5
    constexpr int kMp5WeaponModel = 353; // weapon model for WEAPONTYPE_MP5
    // Runtime settings (patch 002). Defaults are exactly the current
    // policeai:: policy values, so behaviour is unchanged when no config
    // file exists. No wanted-suppression or SA:COOP-owner settings.
    struct PoliceAISettings
    {
        float emergencyCruiseSpeed = policeai::kEmergencyResponseCruiseSpeed; // 42
        float stallRecoverySpeed = policeai::kEmergencyResponseRecoverySpeed; // 20
        float escortMaximumSpeed = policeai::kEscortMaximumSpeed; // 55
        uint64_t backupRequestCooldownMs = policeai::kBackupRequestCooldownMs; // 5000
        uint64_t backupBlipScanIntervalMs = policeai::kBackupOfficerBlipScanIntervalMs; // 500
    };
    PoliceAISettings g_settings;

    void LoadPoliceAISettings()
    {
        if (!cfg)
            return;
        // cfg is the MYMODCFG global Config* (shared/aml/mod/config.h).
        // GetFloat/GetInt fall back to the defaults above when no key exists.
        g_settings.emergencyCruiseSpeed = std::clamp(
            cfg->GetFloat("EmergencyCruiseSpeed", g_settings.emergencyCruiseSpeed, "PoliceAI"), 5.0f, 80.0f);
        g_settings.stallRecoverySpeed = std::clamp(
            cfg->GetFloat("StallRecoverySpeed", g_settings.stallRecoverySpeed, "PoliceAI"), 5.0f, 60.0f);
        g_settings.escortMaximumSpeed = std::clamp(
            cfg->GetFloat("EscortMaximumSpeed", g_settings.escortMaximumSpeed, "PoliceAI"), 10.0f, 55.0f);
        g_settings.backupRequestCooldownMs = static_cast<uint64_t>(std::clamp(
            cfg->GetInt("BackupRequestCooldownMs", static_cast<int>(g_settings.backupRequestCooldownMs), "PoliceAI"), 1000, 60000));
        g_settings.backupBlipScanIntervalMs = static_cast<uint64_t>(std::clamp(
            cfg->GetInt("BackupBlipScanIntervalMs", static_cast<int>(g_settings.backupBlipScanIntervalMs), "PoliceAI"), 100, 5000));
        if (cfg->IsValueChanged())
            cfg->Save();
        WriteLog("INFO", "Police AI settings loaded. cruise=%.1f recovery=%.1f escortMax=%.1f backupCooldown=%llu blipScan=%llu.",
            static_cast<double>(g_settings.emergencyCruiseSpeed),
            static_cast<double>(g_settings.stallRecoverySpeed),
            static_cast<double>(g_settings.escortMaximumSpeed),
            static_cast<unsigned long long>(g_settings.backupRequestCooldownMs),
            static_cast<unsigned long long>(g_settings.backupBlipScanIntervalMs));
    }
    // Ground emergency response vehicles use GTA's AVOID_CARS style 2.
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

    enum class FollowMovementMode : int
    {
        Walk = 4,
        Run = 6,
        Sprint = 7
    };

    struct FollowMovementState
    {
        int officerHandle = -1;
        int targetHandle = -1;
        FollowMovementMode mode = FollowMovementMode::Walk;
        Vec3 lastTargetPosition{};
        uint64_t lastIssuedAtMs = 0;
        Vec3 lastOfficerPosition{};
        uint64_t lastProgressSampleMs = 0;
        uint64_t stalledSinceMs = 0;
    };

    struct ConvoyExitState
    {
        int officerHandle = -1;
        uint64_t lastIssuedAtMs = 0;
    };

    struct ProtectedPlayerVehicle
    {
        int vehicleHandle = -1;
        int playerHandle = -1;
        uint64_t lastSeenMs = 0;
    };

    struct SharedProtectionAssignment
    {
        int playerHandle = -1;
        int suspectHandle = -1;
        // The NPC may have attacked a backup officer rather than the player.
        // Preserve the actual victim so damage attribution can be revalidated.
        int victimHandle = -1;
        uint64_t lastConfirmedAtMs = 0;
        // Multiple live hostile targets let each squad spread its fire instead
        // of repeatedly ordering every officer to shoot the same NPC.
        std::vector<int> suspectHandles;
    };

    struct SharedOfficerSquad
    {
        int playerHandle = -1;
        uint64_t lastTeleportAtMs = 0;
        uint64_t lastSeenAtMs = 0;
        uint64_t lastRecoveryScanAtMs = 0;
        std::vector<int> officerHandles;
    };

    struct MissingOfficerState
    {
        int handle = -1;
        uint64_t firstMissingAtMs = 0;
    };

    struct TacticalPositionState
    {
        int officerHandle = -1;
        int targetHandle = -1;
        policeai::TacticalOfficerRole role = policeai::TacticalOfficerRole::Patrol;
        Vec3 lastTargetPosition{};
        Vec3 lastDestination{};
        uint64_t lastIssuedAtMs = 0;
    };

    std::vector<MissingOfficerState> g_missingOfficerStates;
    std::vector<TacticalPositionState> g_tacticalPositionStates;
    std::vector<int> g_injuredOfficerReportedHandles;
    uint64_t g_lastConfirmedThreatAtMs = 0;
    uint64_t g_lastInjuredOfficerReportAtMs = 0;
    uint64_t g_lastAutomaticReinforcementAtMs = 0;

    struct TaskCommandStamp
    {
        int pedHandle = -1;
        uint16_t opcode = 0;
        uint64_t fingerprint = 0;
        uint64_t issuedAtMs = 0;
    };

    struct SharedPlayerRideAlongState
    {
        int playerHandle = -1;
        int vehicleHandle = -1;
        uint64_t lastOrderMs = 0;
        uint64_t notDrivingSinceMs = 0;
        bool disembarking = false;
        std::vector<int> assignedOfficerHandles;
        std::vector<int> trackedOfficerHandles;
        std::vector<int> pendingHandles;
        std::vector<int> pendingSeats;
        std::vector<uint64_t> pendingSinceMs;
        std::vector<int> attemptedHandles;
        std::vector<int> exitIssuedHandles;
        std::vector<uint64_t> exitIssuedAtMs;
        std::vector<int> exitReservedSeats;
    };


    struct PassengerDriveByState
    {
        int officerHandle = -1;
        int targetHandle = -1;
        int originalWeapon = -1;
        uint64_t lastOrderMs = 0;
    };
    std::vector<PassengerDriveByState> g_passengerDriveByStates;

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
        // A brief GTA seat/driver-handle mismatch must not release a working
        // escort assignment and send the officer to another nearby police car.
        uint64_t unseatedSinceMs = 0;
        Vec3 routeTarget{};
        Vec3 routeAnchor{};
        Vec3 lastProgressPosition{};
        uint64_t lastProgressSampleMs = 0;
        uint64_t stalledSinceMs = 0;
        uint64_t lastRouteWarningMs = 0;
        int routeRecoveryCount = 0;
        bool routeTargetValid = false;
        uint64_t blockedSinceMs = 0;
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
    using VehicleUsesSirenFn = bool (*)(void*);
    using ProcessSirenAndHornFn = void (*)(void*, bool);
    using ProcessDrivingAnimsFn = void (*)(void*, void*, uint8_t);
    using ReApplyMoveAnimsFn = void (*)(void*);
    using ApplicationTickFn = bool (*)(float);
    using SetStatValueFn = void (*)(uint16_t, float);
    using GetPedWeaponSkillFn = int8_t (*)(void*, int);
    using PedSayScriptFn = void (*)(void*, int, bool, bool, bool);
    using PedSayContextFn = int16_t (*)(void*, uint16_t, uint32_t, float, bool, bool, bool);
    using PedGetTalkingFn = bool (*)(void*);
    using PedSpeechStopFn = void (*)(void*);
    using PedSpeechInitialiseFn = void (*)(void*, void*);
    using PedSpeechEnableScriptSpeechFn = void (*)(void*);
    using PedSetDefaultDecisionMakerFn = void (*)(void*);
    using PedSetCharCreatedByFn = void (*)(void*, uint8_t);
    using PedGetTaskUseGunFn = void* (*)(void*);
    using PedGetTaskFightingFn = void* (*)(void*);
    using TaskManagerFindActiveTaskByTypeFn = void* (*)(void*, int);
    using TaskManagerFindTaskByTypeFn = void* (*)(void*, int, int);
    using TaskOperatorNewFn = void* (*)(size_t);
    using TaskManagerSetTaskFn = void (*)(void*, void*, int, bool);
    using AccidentManagerGetInstanceFn = void* (*)();
    using AccidentManagerReportAccidentFn = void (*)(void*, void*);
    using AccidentManagerGetNearestFreeAccidentExceptThisOneFn = void* (*)(void*, const Vec3*, void*, bool);
    using TreatAccidentTaskConstructorFn = void (*)(void*, void*);
    using ObjectRenderFn = void (*)(void*);
    using CreateUpgradeAtomicFn = void* (*)(void*, void*, const void*, void*, bool);

    uintptr_t g_gameBase = 0;
    void* g_gameLibraryHandle = nullptr;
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
    VehicleUsesSirenFn g_vehicleUsesSiren = nullptr;
    ProcessSirenAndHornFn g_originalProcessSirenAndHorn = nullptr;
    ProcessDrivingAnimsFn g_originalProcessDrivingAnims = nullptr;
    bool g_lapd1DrivingAnimationHookInstalled = false;
    bool g_serviceSirenHookInstalled = false;
    ReApplyMoveAnimsFn g_reApplyMoveAnims = nullptr;
    ApplicationTickFn g_originalApplicationTick = nullptr;
    SetStatValueFn g_setStatValue = nullptr;
    bool g_playerDrivingSkillApplied = false;
    GetPedWeaponSkillFn g_getPedWeaponSkill = nullptr;
    GetPedWeaponSkillFn g_originalGetPedWeaponSkill = nullptr;
    PedSayScriptFn g_pedSayScript = nullptr;
    PedSayContextFn g_pedSayContext = nullptr;
    PedGetTalkingFn g_pedGetTalking = nullptr;
    PedSpeechStopFn g_pedSpeechStop = nullptr;
    PedSpeechInitialiseFn g_pedSpeechInitialise = nullptr;
    PedSpeechEnableScriptSpeechFn g_pedSpeechEnableScriptSpeech = nullptr;
    void* g_pedSpeechAddSayEventSymbol = nullptr;
    void* g_pedSpeechLoadAndPlaySymbol = nullptr;
    void* g_pedSpeechSetNextPlayTimeSymbol = nullptr;
    void* g_pedSpeechSlotsSymbol = nullptr;
    void* g_pedSpeechNextSlotSymbol = nullptr;
    void* g_pedSpeechAllDisabledSymbol = nullptr;
    void* g_pedSpeechCameraSymbol = nullptr;
    void* g_pedSpeechAudioEngineSymbol = nullptr;
    void* g_pedSpeechFindPlayerVehicleSymbol = nullptr;
    PedSetDefaultDecisionMakerFn g_pedSetDefaultDecisionMaker = nullptr;
    PedSetCharCreatedByFn g_pedSetCharCreatedBy = nullptr;
    PedGetTaskUseGunFn g_pedGetTaskUseGun = nullptr;
    PedGetTaskFightingFn g_pedGetTaskFighting = nullptr;
    TaskManagerFindActiveTaskByTypeFn g_taskManagerFindActiveTaskByType = nullptr;
    TaskManagerFindTaskByTypeFn g_taskManagerFindTaskByType = nullptr;
    TaskOperatorNewFn g_taskOperatorNew = nullptr;
    TaskManagerSetTaskFn g_taskManagerSetTask = nullptr;
    AccidentManagerGetInstanceFn g_accidentManagerGetInstance = nullptr;
    AccidentManagerReportAccidentFn g_accidentManagerReportAccident = nullptr;
    AccidentManagerGetNearestFreeAccidentExceptThisOneFn g_accidentManagerGetNearestFreeAccidentExceptThisOne = nullptr;
    TreatAccidentTaskConstructorFn g_treatAccidentTaskConstructor = nullptr;
    enum class NpcRevivePhase { Idle, LoadingAnimation, PerformingCpr };
    NpcRevivePhase g_npcRevivePhase = NpcRevivePhase::Idle;
    int g_npcReviveTargetHandle = -1;
    void* g_npcReviveAccident = nullptr;
    void* g_npcReviveTask = nullptr;
    uint64_t g_npcReviveStartedAtMs = 0;
    uint64_t g_npcReviveNextAnimationCheckAtMs = 0;
    uint64_t g_npcReviveTaskIssuedAtMs = 0;
    uint64_t g_npcReviveLastTaskSeenAtMs = 0;
    ObjectRenderFn g_originalObjectRender = nullptr;
    CreateUpgradeAtomicFn g_originalCreateUpgradeAtomic = nullptr;
    uintptr_t g_atomicModelInfoCreateInstance = 0;
    uintptr_t g_damageAtomicModelInfoCreateInstance = 0;
    uint8_t* g_damageAtomicCreateDamagedVersion = nullptr;
    bool g_coltCopWeaponSkillHookInstalled = false;
    bool g_coltCopSkillUseLogged = false;
    bool g_colt45AnimationLoaded = false;
    uint64_t g_lastColt45AnimationCheckMs = 0;
    void* g_lapd1SpeechPed = nullptr;
    bool g_lapd1SpeechReady = false;
    bool g_lapd1SpeechInitWarningLogged = false;
    uint64_t g_lapd1SpeechInitRetryAtMs = 0;
    bool g_lapd1SpeechSampleValid = false;
    Vec3 g_lapd1SpeechLastPosition{};
    uint64_t g_lapd1SpeechLastSampleMs = 0;
    uint64_t g_lapd1LastWalkVoiceMs = 0;
    bool g_lapd1NextPatrolVoiceUsesSolo = false;
    uint64_t g_lapd1LastSearchVoiceMs = 0;
    uint64_t g_lapd1LastChaseVoiceMs = 0;
    int g_lapd1ChaseCandidateHandle = -1;
    float g_lapd1ChaseLastDistance = 0.0f;
    uint64_t g_lapd1ChaseLastSampleMs = 0;
    uint64_t g_lapd1ChaseStartedMs = 0;
    int g_lapd1ChaseClosingSamples = 0;
    bool g_lapd1ChaseActive = false;
    uint64_t g_lapd1ChaseLastActiveMs = 0;
    uint64_t g_lapd1LastKillVoiceMs = 0;
    uint64_t g_lapd1NextVoiceAttemptMs = 0;
    uint64_t g_lapd1LastDiagnosticMs = 0;
    bool g_lapd1PendingKillVoice = false;
    std::vector<int> g_lapd1ReportedKillHandles;
    int g_lapd1LastDrivenVehicleHandle = -1;
    bool g_lapd1DrivingWeaponSuppressed = false;
    int g_lapd1DrivingWeaponPedHandle = -1;
    int g_lapd1DrivingWeaponVehicleHandle = -1;
    int g_lapd1SavedDrivingWeapon = -1;
    // GTA's native fast/yelp siren tone is selected when CVehicle::m_HornCounter
    // is nonzero while bSirenOrAlarm is set. SA:COOP carries that bit as F_HORN
    // inside G_PLAYER_DRIVER, so the alternating tone is replicated automatically.
    constexpr size_t kVehicleSirenFlagByteOffset = 0x56D;
    constexpr size_t kVehicleHornCounterOffset = 0x6A4;
    constexpr uint8_t kVehicleSirenFlagMask = 0x80;
    constexpr uint32_t kPoliceAiFastSirenCounter = 1u;
    constexpr int kFiretruckModel = 407;
    constexpr int kAmbulanceModel = 416;
    constexpr int kFbiTruckModel = 528;
    constexpr int kLosSantosFiretruckModel = 544;
    constexpr int kMrWhoopModel = 583;
    int g_serviceSirenVehicleHandle = -1;
    uint64_t g_serviceSirenStartedAtMs = 0;
    uint64_t g_serviceSirenCycleIndex = 0;
    bool g_serviceSirenFastPulseStartedThisCycle = false;
    void* g_lapd1WalkStylePed = nullptr;
    int g_lapd1WalkStyleHandle = -1;
    bool g_lapd1WalkStyleApplied = false;
    uint64_t g_lapd1NextWalkStyleCheckMs = 0;

    std::atomic_flag g_scriptCommandActive = ATOMIC_FLAG_INIT;
    uint64_t g_lastAutomaticDefenseScanMs = 0;
    uint64_t g_lastAmbientPoliceDefenseScanMs = 0;
    jobject g_overlay = nullptr;
    jobject g_activity = nullptr;

    std::mutex g_actionMutex;
    std::mutex g_logMutex;
    FILE* g_logFile = nullptr;
    std::deque<int> g_actionQueue;
    struct BackupOfficerBlip
    {
        int pedHandle = -1;
        int blipHandle = -1;
    };
    struct BackupVehicleBlip
    {
        int vehicleHandle = -1;
        int blipHandle = -1;
    };
    std::vector<BackupOfficerBlip> g_backupOfficerBlips;
    std::vector<BackupVehicleBlip> g_backupVehicleBlips;
    uint64_t g_nextBackupBlipScanMs = 0;
    uint64_t g_nextBackupVehicleBlipScanMs = 0;
    std::vector<int> g_officers;
    std::vector<int> g_backupOfficerHandles;
    std::vector<int> g_backupRappelHandles;
    std::vector<int> g_swatKnownPedHandles;
    std::vector<int> g_backupArrivalExitIssuedHandles;
    std::vector<int> g_backupArrivalImmediateExitHandles;
    std::vector<int> g_backupArrivalLeaveAnyCarHandles;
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
    uint64_t g_airSupportVehicleMissingSinceMs = 0;
    Vec3 g_airSupportLastKnownPosition{};
    bool g_airSupportLastKnownPositionValid = false;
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
    Vec3 g_airSupportLastFollowPlayerPosition{};
    Vec3 g_airSupportLeaveTarget{};
    Vec3 g_airSupportLeaveOrigin{};
    uint64_t g_airSupportLeaveStartedMs = 0;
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
        policeai::LAPDBackupDispatchType dispatchType;
    };

    std::deque<BackupRequest> g_backupRequestQueue;
    bool g_policeBikeBackupPending = false;
    uint64_t g_policeBikeModelRequestAtMs = 0;
    int g_policeBikePedModel = kMotorOfficerPedModel;
    int g_policeBikeVehicleHandle = -1;
    int g_policeBikeOfficerHandle = -1;
    int g_policeBikePreviousBackupVehicleHandle = -1;
    uint64_t g_policeBikeLastOrderMs = 0;
    Vec3 g_policeBikeLastTarget{};
    bool g_policeBikeTargetValid = false;
    bool g_policeBikeDismountIssued = false;
    bool g_policeBikeDismounted = false;
    uint64_t g_policeBikeDismountOrderMs = 0;
    uint64_t g_lastBackupRequestAtMs = 0;
    BackupAgency g_backupAgency = BackupAgency::LAPD;
    policeai::LAPDBackupDispatchType g_backupDispatchType = policeai::LAPDBackupDispatchType::Precinct;
    BackupTransportMode g_backupTransportMode = BackupTransportMode::AwaitingChoice;
    bool g_backupPatrolWanderIssued = false;

    enum class OfficerMode
    {
        Off,
        Follow,
        Hold,
        Guard,
        Protect,
        // Only follow, guard, hold, and damage-confirmed protection are supported.
    };

    OfficerMode g_mode = OfficerMode::Off;
    bool g_enabled = false;
    void* g_lapd1LoadoutPed = nullptr;
    int g_lapd1LoadoutHandle = -1;
    bool g_lapd1LoadoutWarningLogged = false;
    int g_pendingBackup = 0;
    uint64_t g_backupDispatchStartedAtMs = 0;
    int g_backupVehicleHandle = -1;
    uint64_t g_backupVehicleMissingSinceMs = 0;
    Vec3 g_backupLastKnownVehiclePosition{};
    bool g_backupLastKnownVehiclePositionValid = false;
    bool g_backupReplacementQueued = false;
    bool g_backupOnFootFallbackActive = false;
    int g_backupDriverHandle = -1;
    int g_backupVehicleModel = 0;
    int g_backupPedModel = kLAPD1Model;
    bool g_backupIsHelicopter = false;
    bool g_swatDeploymentPending = false;
    int g_backupRequestedCount = 0;
    Vec3 g_backupArrivalNode{};
    Vec3 g_backupArrivalNodePlayerPosition{};
    bool g_backupArrivalNodeValid = false;
    bool g_backupAlternateRouteActive = false;
    bool g_backupRouteBlocked = false;
    Vec3 g_backupAlternateRoutePlayerPosition{};
    Vec3 g_backupLastDriveTarget{};
    Vec3 g_backupLastProgressPosition{};
    uint64_t g_backupLastProgressSampleMs = 0;
    uint64_t g_backupStalledSinceMs = 0;
    int g_backupStallRecoveryCount = 0;
    bool g_backupProgressSampleValid = false;
    bool g_backupDriveTaskIssued = false;
    uint64_t g_lastBackupModelRequestMs = 0;
    uint64_t g_lastBackupOrderMs = 0;
    uint64_t g_backupDriveCommandLastAttemptMs = 0;
    uint64_t g_backupSpawnedAtMs = 0;
    uint64_t g_lastBackupEntryRetryMs = 0;
    uint64_t g_lastRideAlongOrderMs = 0;
    uint64_t g_rideAlongNextExitTaskAtMs = 0;
    int g_rideAlongVehicleHandle = -1;
    bool g_rideAlongPlayerExited = false;
    uint64_t g_rideAlongNotDrivingSinceMs = 0;
    std::vector<int> g_followFootstepsIssuedHandles;
    std::vector<FollowMovementState> g_followMovementStates;
    std::vector<int> g_protectTaskIssuedHandles;
    std::vector<int> g_ambientPoliceDismountingHandles;
    std::vector<int> g_ambientPoliceRespondingHandles;
    std::vector<uint64_t> g_protectTaskIssuedAtMs;
    std::vector<TaskCommandStamp> g_taskCommandStamps;
    uint64_t g_lastTaskRecordDiagnosticMs = 0;
    uint64_t g_suppressedTaskCommandCount = 0;
    bool g_backupArrivalHandled = false;
    int g_suspectHandle = -1;
    std::vector<SharedProtectionAssignment> g_sharedProtectionAssignments;
    struct ProvokedOfficer { int handle; uint64_t hitAtMs; int passes; };
    std::vector<ProvokedOfficer> g_provokedOfficers;
    std::vector<ProtectedPlayerVehicle> g_protectedPlayerVehicles;
    std::vector<int> g_collisionResponseClearedHandles;
    std::vector<SharedPlayerRideAlongState> g_sharedPlayerRideAlongStates;
    std::vector<SharedOfficerSquad> g_sharedOfficerSquads;
    size_t g_sharedSquadNextAssignmentStartIndex = 0;
    int g_protectVehicleHandle = -1;
    uint64_t g_lastTickMs = 0;
    uint64_t g_lastPlayerPoliceIdentityRefreshMs = 0;
    uint64_t g_lastInteriorPoliceCeasefireMs = 0;
    bool g_playerPoliceIdentityLogged = false;
    uint64_t g_lastOrderMs = 0;
    uint64_t g_lastFollowRecoveryMs = 0;
    uint64_t g_lastPlayerMissingMs = 0;
    uint64_t g_actionHoldUntilMs = 0;
    int g_trafficGestureIndex = 0;
    bool g_unloading = false;
    bool g_poolWarning = false;
    bool g_pendingCruiserSpawn = false;
    bool g_cruiserPoolWarning = false;
    int g_cruiserHandle = -1;
    int g_cruiserDriverHandle = -1;
    bool g_cruiserSirenActive = false;
    uint64_t g_lastCruiserOrderMs = 0;
    uint64_t g_lastCruiserModelRequestMs = 0;
    std::vector<int> g_convoyPendingOfficerHandles;
    std::vector<ConvoyExitState> g_convoyExitStates;
    std::vector<ConvoyCruiser> g_convoyCruisers;
    struct ConvoyRider
    {
        int officerHandle;
        int vehicleHandle;
        int seat;
        uint64_t startedAtMs;
        bool boarded;
        // Ignore brief seat/vehicle-handle transitions before releasing a passenger.
        uint64_t unseatedSinceMs = 0;
    };
    std::vector<ConvoyRider> g_convoyRiders; // passengers in escort cars
    std::vector<int> g_convoyRetiredVehicleHandles;
    bool g_convoyModeActive = false;
    bool g_convoyForceAll = false;
    bool g_convoyPlayerInVehicle = false;
    bool g_convoySingleFile = false; // for one-way and narrow roads
    uint64_t g_convoyPlayerOutSinceMs = 0;
    int g_playerLastDrivenHandle = -1;
    uint64_t g_playerOnFootSinceMs = 0;
    uint64_t g_dismountNextOrderMs = 0;
    std::vector<int> g_dismountHandles;
    std::vector<Vec3> g_playerTrail; // where the player has driven, newest last
    Vec3 g_playerLastSample{};
    uint64_t g_playerLastSampleMs = 0;
    float g_playerSpeed = 0.0f;
    std::vector<int> g_convoyBlockedVehicleHandles; // cars an officer failed to enter
    std::vector<int> g_convoyDisembarkIssuedVehicleHandles;
    bool g_convoyDisembarkPending = false;
    uint64_t g_convoyDisembarkDeadlineMs = 0;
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

    class TaskRecordCrashContextScope
    {
    public:
        TaskRecordCrashContextScope()
            : m_previous(SetPoliceCrashContext(POLICE_CRASH_STAGE_TASK_RECORD_SCAN))
        {
        }
        ~TaskRecordCrashContextScope() { RestorePoliceCrashContext(m_previous); }
    private:
        int m_previous;
    };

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
            case 0x05D1: // TASK_CAR_DRIVE_TO_COORD
            case 0x05CA: // TASK_ENTER_CAR_AS_PASSENGER
            case 0x05CB: // TASK_ENTER_CAR_AS_DRIVER
            case 0x05CD: // TASK_LEAVE_CAR
            case 0x0622: // TASK_LEAVE_CAR_IMMEDIATELY
            case 0x05D3: // TASK_GO_STRAIGHT_TO_COORD / TASK_GOTO_POINT
            case 0x05D9: // TASK_GOTO_CHAR_ON_FOOT
            case 0x0859: // TASK_WALK_ALONGSIDE_CHAR
            case 0x05DE: // TASK_WANDER_STANDARD
            case 0x05E2: // TASK_KILL_CHAR_ON_FOOT
            case 0x0633: // TASK_LEAVE_ANY_CAR
            case 0x0687: // CLEAR_CHAR_TASKS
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
            case 0x05D1: return 2500;
            case 0x05CA: return 12000;
            case 0x05CB: return 10000;
            case 0x05CD: return 3000;
            case 0x0622: return 3000;
            case 0x05D3: return 2200;
            case 0x05D9: return 2500;
            case 0x0859: return 5000;
            case 0x05DE: return 15000;
            case 0x05E2: return 8000;
            case 0x0633: return 3000;
            case 0x0687: return 3000;
            default: return 0;
        }
    }

    bool HasActiveTaskRecord(uint16_t opcode, void* ped)
    {
        TaskRecordCrashContextScope crashContext;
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

    std::size_t CountActiveTaskRecords()
    {
        TaskRecordCrashContextScope crashContext;
        if (!g_scriptedTaskRecordsAddress)
            return 0;
        const uint8_t* records = reinterpret_cast<const uint8_t*>(g_scriptedTaskRecordsAddress);
        std::size_t occupied = 0;
        for (int i = 0; i < 128; ++i)
        {
            void* recordPed = nullptr;
            std::memcpy(&recordPed, records + i * 0x28 + 0x18, sizeof(recordPed));
            if (recordPed)
                ++occupied;
        }
        return occupied;
    }

    bool ShouldDeferNewTaskCommand(uint16_t opcode)
    {
        if (!g_scriptedTaskRecordsAddress || !IsTrackedTaskOpcode(opcode))
            return false;
        const bool cleanupTask = opcode == 0x05CD || opcode == 0x0622 || opcode == 0x0633 || opcode == 0x0687;
        return policeai::ShouldDeferTaskRecordCommand(
            true, cleanupTask, CountActiveTaskRecords(), 112);
    }

    bool ShouldSuppressDuplicateTaskCommand(uint16_t opcode, const uint8_t* code, size_t size, uint64_t now)
    {
        TaskRecordCrashContextScope crashContext;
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
        const auto stamp = std::find_if(g_taskCommandStamps.begin(), g_taskCommandStamps.end(),
            [pedHandle, opcode](const TaskCommandStamp& item)
            {
                return item.pedHandle == pedHandle && item.opcode == opcode;
            });
        if (stamp == g_taskCommandStamps.end())
            return false;
        return policeai::ShouldSuppressTaskRecordCommand(
            true, true, now, stamp->issuedAtMs,
            TaskCommandMinimumInterval(opcode));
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
            [pedHandle, opcode](const TaskCommandStamp& item)
            {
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
        TaskRecordCrashContextScope crashContext;
        if (!g_scriptedTaskRecordsAddress ||
            (g_lastTaskRecordDiagnosticMs && now >= g_lastTaskRecordDiagnosticMs &&
             now - g_lastTaskRecordDiagnosticMs < 10000))
            return;
        g_lastTaskRecordDiagnosticMs = now;
        const uint8_t* records = reinterpret_cast<const uint8_t*>(g_scriptedTaskRecordsAddress);
        int occupied = 0;
        int policeAI = 0;
        for (int i = 0; i < 128; ++i)
        {
            void* recordPed = nullptr;
            std::memcpy(&recordPed, records + i * 0x28 + 0x18, sizeof(recordPed));
            if (!recordPed)
                continue;
            ++occupied;
            bool managed = false;
            for (int handle : g_officers)
                if (g_getPed && g_getPed(handle) == recordPed) { managed = true; break; }
            if (!managed)
                for (int handle : g_backupOfficerHandles)
                    if (g_getPed && g_getPed(handle) == recordPed) { managed = true; break; }
            if (!managed && g_backupDriverHandle >= 0 && g_getPed &&
                g_getPed(g_backupDriverHandle) == recordPed)
                managed = true;
            if (!managed && g_airSupportPilotHandle >= 0 && g_getPed &&
                g_getPed(g_airSupportPilotHandle) == recordPed)
                managed = true;
            if (managed)
                ++policeAI;
        }
        WriteLog(occupied >= 96 ? "WARN" : "INFO",
            "SA:COOP scripted task-record usage. occupied=%d/128 police_ai=%d task_commands_suppressed_or_deferred=%llu.",
            occupied, policeAI, (unsigned long long)g_suppressedTaskCommandCount);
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

    enum class EntityPoolKind
    {
        Ped,
        Vehicle
    };

    bool IsValidEntityPoolCapacity(int32_t size, EntityPoolKind kind)
    {
        constexpr int32_t kMaximumPoolCapacity = 4096;
        if (size > 0 && size <= kMaximumPoolCapacity)
            return true;

        static bool pedWarningLogged = false;
        static bool vehicleWarningLogged = false;
        bool& warningLogged = kind == EntityPoolKind::Ped
            ? pedWarningLogged : vehicleWarningLogged;
        if (!warningLogged)
        {
            WriteLog("WARN", "Ignoring invalid %s pool capacity. size=%d maximum=%d.",
                kind == EntityPoolKind::Ped ? "ped" : "vehicle", size, kMaximumPoolCapacity);
            warningLogged = true;
        }
        return false;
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
        WriteLog("INFO", "Police AI %s session started. Target=GTA SA Android %s. Log file reset for this session.", kPoliceAIVersion, kGameVersion);
        WriteLog("INFO", "============================================================");
        if (!g_logFile && logger)
            logger->Print(LogP_Warn, "Police AI %s could not open Download/policeai.log. File logging is unavailable. Check Android storage access.", kPoliceAIVersion);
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
        uintptr_t address = aml && g_gameBase ? aml->GetSym(g_gameBase, symbol) : 0;
        // AML's resolver remains primary. Use Android's own dynamic linker as
        // a fallback for exported libGame.so symbols that AML did not return.
        if (!address && g_gameLibraryHandle)
            address = reinterpret_cast<uintptr_t>(dlsym(g_gameLibraryHandle, symbol));
        return reinterpret_cast<T>(address);
    }

    class PoliceCrashContextScope
    {
    public:
        explicit PoliceCrashContextScope(int stage, unsigned int opcode = 0)
            : m_previous(SetPoliceCrashContext(stage, opcode))
        {
        }

        ~PoliceCrashContextScope()
        {
            RestorePoliceCrashContext(m_previous);
        }

    private:
        int m_previous;
    };

    // Defined with the SA:COOP player-ped identity helpers below.
    bool IsSaCoopPlayerCopy(void* ped);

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

            // The game has one shared script interpreter context. Never allow
            // two Police AI calls, or a re-entrant SA:COOP callback, to process
            // commands against overlapping script state.
            if (g_scriptCommandActive.test_and_set(std::memory_order_acquire))
                return false;
            struct ActiveCommandGuard
            {
                ~ActiveCommandGuard()
                {
                    g_scriptCommandActive.clear(std::memory_order_release);
                }
            } activeCommandGuard;

            // Keep each temporary script context local instead of reusing a
            // global RunningScript object that can be overwritten by callbacks.
            uint16_t opcode = 0;
            std::memcpy(&opcode, m_code, sizeof(opcode));
            const uint64_t now = NowMs();

            // Final safety boundary: no Police AI scripted task may ever use
            // the local or a mirrored SA:COOP player ped as its subject.
            // Caller-level checks are not sufficient because handles can be
            // recycled or resolved differently after vehicle disembarkation.
            if (IsTrackedTaskOpcode(opcode) && m_size >= 7 && m_code[2] == 0x01 && g_getPed)
            {
                int32_t subjectHandle = -1;
                std::memcpy(&subjectHandle, m_code + 3, sizeof(subjectHandle));
                void* subject = subjectHandle >= 0 ? g_getPed(subjectHandle) : nullptr;
                void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
                if (subject && (subject == localPlayer || IsSaCoopPlayerCopy(subject)))
                {
                    ++g_suppressedTaskCommandCount;
                    WriteLog("WARN", "Blocked scripted task from targeting a player ped. opcode=0x%04X subject=%d local=%d.",
                        opcode, subjectHandle, subject == localPlayer ? 1 : 0);
                    return false;
                }
            }

            if (ShouldSuppressDuplicateTaskCommand(opcode, m_code, m_size, now))
            {
                ++g_suppressedTaskCommandCount;
                m_duplicateSuppressed = true;
                return true;
            }
            if (ShouldDeferNewTaskCommand(opcode))
            {
                ++g_suppressedTaskCommandCount;
                return false;
            }

            alignas(16) RunningScript script{};
            g_scriptInit(&script);
            std::memcpy(script.name, "policeai", 8);
            script.baseIP = m_code;
            script.currentIP = m_code;
            script.isMission = 0;
            {
                PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_SCRIPT_OPCODE, opcode);
                g_processOneCommand(&script);
                m_executed = true;
            }
            RememberTaskCommand(opcode, m_code, m_size, now);

            for (int i = 0; i < m_outputCount; ++i)
            {
                if (m_outputs[i])
                    *m_outputs[i] = script.locals[i];
            }
            return script.condResult != 0;
        }

        // Conditional SCM return values do not indicate whether an action
        // command ran. Distinguish executed or duplicate-accepted tasks from
        // commands deferred by the task guard or rejected as re-entrant.
        bool WasAccepted() const noexcept
        {
            return m_executed || m_duplicateSuppressed;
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
        bool m_executed = false;
        bool m_duplicateSuppressed = false;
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
            // Replace the model's default copy so the loadout contains one
            // Micro SMG. Hitman skill is disabled separately to prevent dual wield.
            ScriptCommand(0x0555).I(pedHandle).I(kMicroSmgWeaponType).Run();
            ScriptCommand(0x01B2).I(pedHandle).I(kMicroSmgWeaponType).I(999999).Run();
        }
        else if (agency == BackupAgency::Military)
        {
            // Military model 287 can arrive with a model-default firearm.
            // Strip every other weapon type before issuing the M4-only kit.
            for (int weaponType = 1; weaponType <= 46; ++weaponType)
                if (weaponType != kM4WeaponType)
                    ScriptCommand(0x0555).I(pedHandle).I(weaponType).Run();
            ScriptCommand(0x01B2).I(pedHandle).I(kM4WeaponType).I(999999).Run();
        }
        else
        {
            ScriptCommand(0x01B2).I(pedHandle).I(kMp5WeaponType).I(999999).Run();
        }
    }

    int GetBackupCombatWeapon(BackupAgency agency)
    {
        switch (agency)
        {
            case BackupAgency::SWAT: return kMicroSmgWeaponType;
            case BackupAgency::FBI: return kMp5WeaponType;
            case BackupAgency::Military: return kM4WeaponType;
            case BackupAgency::LAPD: return kColt45WeaponType;
            default: return kColt45WeaponType;
        }
    }

    // Make each managed officer individually LIKE both local PLAYER1 and
    // SA:COOP PLAYER2. Opcode 077A is per-actor, unlike 0746 which changes
    // relationships for every ped of a type. This prevents friendly-fire
    // retaliation without changing relationships for unrelated mission peds.
    void SetBackupOfficerFriendlyPlayerRelationships(int pedHandle)
    {
        if (pedHandle < 0 || !g_getPed || !g_getPedRef)
            return;
        void* ped = g_getPed(pedHandle);
        if (!ped || !policeai::IsCurrentPedHandle(pedHandle, g_getPedRef(ped)) ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f)
            return;
        ScriptCommand(0x077A).I(pedHandle)
            .I(policeai::kBackupOfficerPlayerAcquaintanceLike)
            .I(policeai::kLocalPlayerPedType).Run();
        ScriptCommand(0x077A).I(pedHandle)
            .I(policeai::kBackupOfficerPlayerAcquaintanceLike)
            .I(policeai::kRemotePlayerPedType).Run();
    }

    // Never retain a CPed pointer across SCM interpreter calls. Resolve the
    // generation-encoded handle immediately before invoking the native method.
    void RestoreNativeDefaultDecisionMakerForHandle(int pedHandle)
    {
        if (pedHandle < 0 || !g_getPed || !g_getPedRef)
            return;
        void* ped = g_getPed(pedHandle);
        if (!ped || !policeai::IsCurrentPedHandle(pedHandle, g_getPedRef(ped)) ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f)
            return;
        if (g_pedSetDefaultDecisionMaker)
        {
            PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_NATIVE_DECISION_MAKER);
            g_pedSetDefaultDecisionMaker(ped);
        }
    }

    void RestoreDefaultDecisionMakerForHandle(int pedHandle)
    {
        RestoreNativeDefaultDecisionMakerForHandle(pedHandle);
        SetBackupOfficerFriendlyPlayerRelationships(pedHandle);
    }

    bool ShouldIssueProtectTaskForOfficer(int pedHandle, uint64_t now)
    {
        const auto found = std::find(g_protectTaskIssuedHandles.begin(),
            g_protectTaskIssuedHandles.end(), pedHandle);
        if (found == g_protectTaskIssuedHandles.end())
            return true;
        const size_t index = static_cast<size_t>(found - g_protectTaskIssuedHandles.begin());
        const uint64_t lastIssuedAt = index < g_protectTaskIssuedAtMs.size()
            ? g_protectTaskIssuedAtMs[index] : 0;
        return policeai::ShouldIssueDefensiveShootTask(true, now, lastIssuedAt,
            policeai::kDefensiveShootTaskRefreshMs);
    }

    void MarkProtectTaskIssued(int pedHandle, uint64_t now)
    {
        const auto found = std::find(g_protectTaskIssuedHandles.begin(),
            g_protectTaskIssuedHandles.end(), pedHandle);
        if (found == g_protectTaskIssuedHandles.end())
        {
            g_protectTaskIssuedHandles.push_back(pedHandle);
            g_protectTaskIssuedAtMs.push_back(now);
            return;
        }
        const size_t index = static_cast<size_t>(found - g_protectTaskIssuedHandles.begin());
        if (index < g_protectTaskIssuedAtMs.size())
            g_protectTaskIssuedAtMs[index] = now;
        else
            g_protectTaskIssuedAtMs.resize(g_protectTaskIssuedHandles.size(), now);
    }

    void ApplyBackupCombatProfile(int pedHandle, BackupAgency agency)
    {
        if (pedHandle < 0)
            return;
        void* ped = g_getPed ? g_getPed(pedHandle) : nullptr;
        if (!ped || !g_getPedRef ||
            !policeai::IsCurrentPedHandle(pedHandle, g_getPedRef(ped)) ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f)
            return;

        // Native GTA SA SCM fields consumed directly by the weapon tasks:
        // 02E2 = SET_CHAR_ACCURACY, 07DD = SET_CHAR_SHOOT_RATE,
        // 081A = SET_CHAR_WEAPON_SKILL (0 poor, 1 standard, 2 pro, 3 cop).
        ScriptCommand(0x02E2).I(pedHandle)
            .I(policeai::kBackupWeaponAccuracyPercent).Run();
        ScriptCommand(0x07DD).I(pedHandle)
            .I(policeai::kBackupWeaponAccuracyPercent).Run();
        // SWAT uses Gangster skill (1), not Hitman (2). Hitman enables
        // dual-wielding for the Micro SMG. Explicit 100% weapon accuracy and
        // 100% fire rate remain applied independently through the two opcodes.
        // LAPD keeps the dedicated COP single-pistol skill.
        const int weaponSkill = agency == BackupAgency::LAPD ? kColt45CopWeaponSkill :
            agency == BackupAgency::SWAT ? policeai::kSwatSingleMicroSmgSkill : 2;
        ScriptCommand(0x081A).I(pedHandle).I(weaponSkill).Run();

        // Restore the game's standard event/decision response so managed
        // mission peds can perceive and react to nearby world events.
        RestoreDefaultDecisionMakerForHandle(pedHandle);

        const int combatWeapon = GetBackupCombatWeapon(agency);
        ScriptCommand(0x01B9).I(pedHandle).I(combatWeapon).Run();
        const char* weaponSkillName = agency == BackupAgency::LAPD ? "COP_SINGLE_WIELD" :
            agency == BackupAgency::SWAT ? "GANGSTER_SINGLE_MICRO_SMG" : "HITMAN";
        WriteLog("INFO", "Applied elite backup combat profile. ped=%d agency=%d accuracy=100 shoot_rate=100 weapon_skill=%s weapon=%d default_decision_maker=%d.",
            pedHandle, (int)agency, weaponSkillName, combatWeapon,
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

    int GetCityIdAtPosition(const Vec3& position)
    {
        int cityId = 0;
        ScriptCommand(0x07EF).F(position.x).F(position.y).F(position.z)
            .Out(&cityId).Run();
        return cityId;
    }

    policeai::LAPDBackupCityProfile GetLAPDBackupCityProfile(const Vec3& position)
    {
        return policeai::GetLAPDBackupCityProfile(GetCityIdAtPosition(position));
    }

    int GetPoliceVehicleModelForPedModel(int pedModel)
    {
        if (pedModel == kSFPDModel) return kSFPDCruiserModel;
        if (pedModel == kLVPDModel) return kLVPDCruiserModel;
        if (pedModel == kLAPD1Model) return kLAPDCruiserModel;
        if (policeai::IsRuralSheriffPedModel(pedModel)) return kRangerVehicleModel;
        if (pedModel == kSwatPedModel) return kSWATEnforcerModel;
        if (pedModel == kFbiPedModel) return kFBIRancherModel;
        return kMilitaryPatriotModel;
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
        for (int officer : g_backupOfficerHandles)
            if (officer == handle)
                return true;
        for (const SharedOfficerSquad& squad : g_sharedOfficerSquads)
            if (std::find(squad.officerHandles.begin(), squad.officerHandles.end(), handle) != squad.officerHandles.end())
                return true;
        return false;
    }

    std::vector<int> CollectManagedBackupOfficerHandles()
    {
        std::vector<int> handles;
        handles.reserve(g_officers.size() + g_backupOfficerHandles.size() + 8);
        const auto appendUnique = [&handles](int handle)
        {
            if (handle >= 0 && std::find(handles.begin(), handles.end(), handle) == handles.end())
                handles.push_back(handle);
        };
        for (int handle : g_officers)
            appendUnique(handle);
        for (int handle : g_backupOfficerHandles)
            appendUnique(handle);
        for (const SharedOfficerSquad& squad : g_sharedOfficerSquads)
            for (int handle : squad.officerHandles)
                appendUnique(handle);
        return handles;
    }

    bool IsSaCoopPlayerCopy(void* ped)
    {
        return ped && *reinterpret_cast<void**>((uint8_t*)ped + kPedPlayerData) != nullptr;
    }

    bool IsManagedPoliceOfficerModel(int model)
    {
        return policeai::IsLAPDBackupPedModel(model) || policeai::IsRuralSheriffPedModel(model) ||
            model == kSwatPedModel ||
            model == kFbiPedModel || model == kMilitarySoldierModel;
    }

    bool IsMirroredPoliceOfficerPed(void* ped)
    {
        if (!ped || IsSaCoopPlayerCopy(ped))
            return false;
        return IsManagedPoliceOfficerModel(*(int16_t*)((uint8_t*)ped + kPedModel));
    }

    int GetPedVehicleHandle(int pedHandle);
    bool IsVehiclePassengerSeatFree(int vehicleHandle, int seat);

    // Keep passenger capacity available for nearby story-friendly allies such
    // as Sweet, Big Smoke, and Ryder. The scan is read-only and uses the
    // generation-encoded GTA ped-pool handles verified for Android 2.11.311.
    int ReserveNearbyMissionFriendlySeats(
        int vehicleHandle,
        void* player,
        bool* reservedSeats,
        int passengerCapacity)
    {
        constexpr float kMissionFriendlyBoardingRange = 55.0f;
        if (vehicleHandle < 0 || !player || !reservedSeats ||
            passengerCapacity <= 0 || !g_pedPoolSlotAddress ||
            !g_getPed || !g_getPedRef)
            return 0;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return 0;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return 0;

        const Vec3 playerPosition = PedPosition(player);
        const int8_t playerArea = *(int8_t*)((uint8_t*)player + kPedArea);
        const float maxDistanceSquared =
            kMissionFriendlyBoardingRange * kMissionFriendlyBoardingRange;
        int reservedCount = 0;

        for (int index = 0; index < size && reservedCount < passengerCapacity; ++index)
        {
            if (map[index] < 0)
                continue;
            const int handle = (index << 8) | (uint8_t)map[index];
            void* candidate = g_getPed(handle);
            if (!candidate || candidate == player || IsSaCoopPlayerCopy(candidate) ||
                IsMirroredPoliceOfficerPed(candidate) || IsOfficerHandle(handle) ||
                !policeai::IsCurrentPedHandle(handle, g_getPedRef(candidate)) ||
                *(float*)((uint8_t*)candidate + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)candidate + kPedArea) != playerArea ||
                !([&candidate]()
                {
                    const int model = *(int16_t*)((uint8_t*)candidate + kPedModel);
                    return model == 269 || model == 270 || model == 271 ||
                        model == 300 || model == 301 || model == 311;
                })() ||
                GetPedVehicleHandle(handle) >= 0 ||
                DistanceSquared(playerPosition, PedPosition(candidate)) > maxDistanceSquared)
                continue;

            for (int seat = 0; seat < passengerCapacity; ++seat)
            {
                if (reservedSeats[seat] ||
                    !IsVehiclePassengerSeatFree(vehicleHandle, seat))
                    continue;
                reservedSeats[seat] = true;
                ++reservedCount;
                WriteLog("INFO", "Reserved passenger seat for nearby mission-friendly ally. ped=%d vehicle=%d seat=%d range=%.0f.",
                    handle, vehicleHandle, seat, kMissionFriendlyBoardingRange);
                break;
            }
        }
        return reservedCount;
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
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Vehicle))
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
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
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
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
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
            if (!ped || IsSaCoopPlayerCopy(ped) ||
                *(int16_t*)((uint8_t*)ped + kPedModel) != kSwatPedModel)
                continue;
            const int handle = g_getPedRef(ped);
            if (handle >= 0)
                g_swatKnownPedHandles.push_back(handle);
        }
        WriteLog("INFO", "Captured %zu pre-existing SWAT-model pedestrians before native helicopter deployment.",
            g_swatKnownPedHandles.size());
    }

    void TrackNativeSwatRappellers(const Vec3& helicopterPosition, const Vec3& playerPosition, uint64_t now)
    {
        if (!g_pedPoolSlotAddress || !g_getPed || !g_getPedRef)
            return;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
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
            if (!ped || IsSaCoopPlayerCopy(ped) ||
                *(int16_t*)((uint8_t*)ped + kPedModel) != kSwatPedModel)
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
            // Another SA:COOP client can deploy the same model concurrently.
            // Require this deployment's helicopter, player area, and original
            // native abseil animation before claiming a newly-created ped.
            void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
            if (!localPlayer ||
                DistanceSquared(pedPosition, helicopterPosition) > 150.0f * 150.0f ||
                DistanceSquared(pedPosition, playerPosition) > 100.0f * 100.0f ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != *(int8_t*)((uint8_t*)localPlayer + kPedArea) ||
                !ScriptCommand(0x0611).I(handle).S("abseil").Run())
                continue;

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
    bool IsPedTaskTargetingPed(void* attacker, void* protectedTarget, bool includeAimPoint);

    bool IsLAPD1PedEngagedWithPlayer(void* player, int playerHandle, int pedHandle, void* ped)
    {
        if (!player || playerHandle < 0 || pedHandle < 0 || !ped || ped == player)
            return false;
        // Include both sides of a live fight, weapon lock, and native damage
        // attribution. A civilian becomes a suspect only after real engagement.
        return IsPedTaskTargetingPed(player, ped, true) ||
            IsPedTaskTargetingPed(ped, player, true) ||
            ScriptCommand(0x051A).I(pedHandle).I(playerHandle).Run() ||
            ScriptCommand(0x051A).I(playerHandle).I(pedHandle).Run();
    }

    void* GetAttackerByHandle(int handle, void* player, bool allowVehicle = false)
    {
        if (handle < 0 || !player || !g_getPed)
            return nullptr;
        void* ped = g_getPed(handle);
        if (!ped || ped == player || IsSaCoopPlayerCopy(ped) ||
            IsMirroredPoliceOfficerPed(ped) || !g_getPedRef ||
            !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
            *(int16_t*)((uint8_t*)ped + kPedModel) < 0 ||
            *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
            (IsInVehicle(ped) && !allowVehicle) ||
            *(int8_t*)((uint8_t*)ped + kPedArea) != *(int8_t*)((uint8_t*)player + kPedArea))
            return nullptr;
        const int type = *(int32_t*)((uint8_t*)ped + kPedType);
        const int modelId = *(int16_t*)((uint8_t*)ped + kPedModel);
        if (policeai::IsProtectedMissionFriendlyModel(modelId))
            return nullptr;
        // Final target validation shared by Police AI protection tasks and
        // air-support target selection. Never issue an attack task against a
        // local or remote SA:COOP player, even if a stale suspect handle exists.
        if (policeai::IsProtectedPlayerPedType(type) ||
            type == kCopPedType || IsOfficerHandle(handle))
            return nullptr;
        return ped;
    }

    int FindNearestPoliceVoiceSuspect(void* player, float maxDistance)
    {
        if (!player || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return -1;

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;

        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return -1;

        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        const float maxDistanceSquared = maxDistance * maxDistance;
        float bestDistance = maxDistanceSquared;
        int bestPriority = 0;
        int bestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;

            const int handle = (i << 8) | (uint8_t)map[i];
            if (handle == playerHandle || IsOfficerHandle(handle))
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player || IsSaCoopPlayerCopy(ped) ||
                IsMirroredPoliceOfficerPed(ped) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                IsInVehicle(ped) ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;

            const int type = *(int32_t*)((uint8_t*)ped + kPedType);
            if (type == kCopPedType || policeai::IsProtectedPlayerPedType(type))
                continue;

            const float distance = DistanceSquared(origin, PedPosition(ped));
            if (distance >= maxDistanceSquared)
                continue;

            const bool criminalOrGang = type == kCriminalPedType ||
                (type >= kFirstGangPedType && type <= kLastGangPedType);
            const bool engagedWithPlayer = IsLAPD1PedEngagedWithPlayer(
                player, playerHandle, handle, ped);
            if (!criminalOrGang && !engagedWithPlayer)
                continue;

            // Prefer the NPC the player is actually aiming at or fighting over
            // an unrelated nearby gang member or criminal.
            const int priority = engagedWithPlayer ? 2 : 1;
            if (priority < bestPriority ||
                (priority == bestPriority && distance >= bestDistance))
                continue;

            bestPriority = priority;
            bestDistance = distance;
            bestHandle = handle;
        }
        return bestHandle;
    }

    // Use GTA's live acquaintance table so mission allies and enemies are
    // distinguished by the relationships configured by the active mission.
    // 07E8 tests a specific relationship from one ped type to another.
    bool IsHostilePedTypeToBackup(int pedType)
    {
        // SCM 07E8 is SET_ACQUAINTANCE, not a relationship query. Calling it
        // from a threat scan mutates global ped-type relationships and can
        // make otherwise neutral pedestrians hostile. Until a verified
        // read-only relationship API is bound for Android 2.11.311, mission
        // actors are eligible only after native damage attribution confirms
        // an actual attack.
        (void)pedType;
        return false;
    }

    bool IsHostilePedTypeToPlayerType(int pedType, int targetPedType)
    {
        // No read-only Android 2.11.311 relationship getter is currently
        // verified. Never use SCM 07E8 here because it changes relationships.
        (void)pedType;
        (void)targetPedType;
        return false;
    }

    // GTA's acquaintance table applies to ambient gang, criminal, and
    // mission ped types. Treat an NPC as hostile when its live relationship
    // marks it as wanted or hated by either player slot or the backup group.
    bool IsHostilePedTypeToProtectedTeam(int pedType)
    {
        return IsHostilePedTypeToBackup(pedType) ||
            IsHostilePedTypeToPlayerType(pedType, 0) ||
            IsHostilePedTypeToPlayerType(pedType, 1);
    }

    // The local player is first, followed by every live streamed PLAYER2 copy.
    // SA:COOP changes a remote player's model for skins, not its ped type.
    std::vector<int> CollectProtectedPlayerHandles(void* localPlayer)
    {
        PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_PLAYER_ENUMERATION);
        std::vector<int> players;
        if (!localPlayer || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return players;
        const int localHandle = g_getPedRef(localPlayer);
        if (localHandle < 0) return players;
        players.push_back(localHandle);
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool) return players;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped)) return players;
        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0) continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (handle == localHandle) continue;
            void* ped = g_getPed(handle);
            if (!ped || !IsSaCoopPlayerCopy(ped) ||
                !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int32_t*)((uint8_t*)ped + kPedType) != 1)
                continue;
            // Connected remote players remain eligible even when they are in
            // a different GTA interior. Threat scans still use their own area.
            players.push_back(handle);
        }
        return players;
    }

    bool IsPedTaskTargetingPed(void* attacker, void* protectedTarget, bool includeAimPoint = true);

    int GetPedVehicleHandle(int pedHandle);

    // Remember vehicles occupied by every local and remote SA:COOP player.
    // GTA can eject a driver before the next damage-response scan.
    void UpdateProtectedPlayerVehicleHistory(void* localPlayer, uint64_t now)
    {
        const std::vector<int> players = CollectProtectedPlayerHandles(localPlayer);
        for (int playerHandle : players)
        {
            const int vehicleHandle = GetPedVehicleHandle(playerHandle);
            if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle)) continue;
            auto entry = std::find_if(g_protectedPlayerVehicles.begin(), g_protectedPlayerVehicles.end(),
                [vehicleHandle](const ProtectedPlayerVehicle& item) { return item.vehicleHandle == vehicleHandle; });
            if (entry == g_protectedPlayerVehicles.end()) g_protectedPlayerVehicles.push_back({vehicleHandle, playerHandle, now});
            else { entry->playerHandle = playerHandle; entry->lastSeenMs = now; }
        }
        constexpr uint64_t kProtectedVehicleGraceMs = 10000;
        g_protectedPlayerVehicles.erase(std::remove_if(g_protectedPlayerVehicles.begin(), g_protectedPlayerVehicles.end(),
            [now](const ProtectedPlayerVehicle& item)
            {
                return !policeai::ShouldRetainProtectedVehicle(now, item.lastSeenMs, kProtectedVehicleGraceMs) ||
                    (g_getVehicle && !g_getVehicle(item.vehicleHandle));
            }), g_protectedPlayerVehicles.end());
    }

    bool IsProtectedPlayerVehicle(int vehicleHandle)
    {
        for (const ProtectedPlayerVehicle& item : g_protectedPlayerVehicles)
            if (item.vehicleHandle == vehicleHandle) return true;
        return false;
    }

    // Clear GTA's pending damage event when a protected player or their recently
    // occupied vehicle hits an officer, preventing default AI retaliation.
    bool SuppressProtectedPlayerDamageResponse(int officerHandle, const std::vector<int>& players)
    {
        bool damagedByProtectedSource = false;
        for (int playerHandle : players)
        {
            void* protectedPed = g_getPed ? g_getPed(playerHandle) : nullptr;
            if (!protectedPed || !g_getPedRef || !policeai::IsCurrentPedHandle(playerHandle, g_getPedRef(protectedPed))) continue;
            if (ScriptCommand(0x051A).I(officerHandle).I(playerHandle).Run())
            { damagedByProtectedSource = true; break; }
        }
        if (!damagedByProtectedSource)
        {
            for (const ProtectedPlayerVehicle& item : g_protectedPlayerVehicles)
            {
                if (!g_getVehicle || !g_getVehicle(item.vehicleHandle)) continue;
                if (ScriptCommand(0x051B).I(officerHandle).I(item.vehicleHandle).Run())
                { damagedByProtectedSource = true; break; }
            }
        }
        if (policeai::ShouldSuppressPlayerDamageResponse(damagedByProtectedSource, false))
        {
            ScriptCommand(0x054E).I(officerHandle).Run();
            return true;
        }
        return false;
    }

    // A dispatched crew still driving in. Nothing else may order it out of
    // its cruiser, or the entry retry and that order loop forever.
    bool IsDispatchCrewEnRoute(int handle)
    {
        return g_backupVehicleHandle >= 0 && !g_backupArrivalHandled && !g_backupIsHelicopter &&
            std::find(g_backupOfficerHandles.begin(), g_backupOfficerHandles.end(), handle) !=
                g_backupOfficerHandles.end();
    }

    std::vector<int> GetSharedSquadOfficerHandles(int playerHandle)
    {
        const auto squad = std::find_if(g_sharedOfficerSquads.begin(), g_sharedOfficerSquads.end(),
            [playerHandle](const SharedOfficerSquad& entry) { return entry.playerHandle == playerHandle; });
        return squad == g_sharedOfficerSquads.end() ? std::vector<int>{} : squad->officerHandles;
    }

    std::vector<int> GetLocalPlayerSquad(void* player)
    {
        if (!player || !g_getPedRef)
            return {};
        return GetSharedSquadOfficerHandles(g_getPedRef(player));
    }

    int GetSharedSquadPlayerHandle(int officerHandle)
    {
        const auto squad = std::find_if(g_sharedOfficerSquads.begin(), g_sharedOfficerSquads.end(),
            [officerHandle](const SharedOfficerSquad& entry)
            {
                return std::find(entry.officerHandles.begin(), entry.officerHandles.end(), officerHandle) != entry.officerHandles.end();
            });
        return squad == g_sharedOfficerSquads.end() ? -1 : squad->playerHandle;
    }

    void ReconcileSharedOfficerSquads(void* localPlayer)
    {
        PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_SHARED_SQUADS);
        if (!localPlayer || !g_getPed || !g_getPedRef)
            return;
        const std::vector<int> connectedPlayers = CollectProtectedPlayerHandles(localPlayer);
        if (connectedPlayers.empty())
            return;

        const uint64_t now = NowMs();
        // SA:COOP keeps connected player copies in the ped pool even across
        // different areas. Treat a missing copy as a short network/streaming
        // gap, then expire its squad and redistribute its surviving officers.
        for (size_t i = 0; i < g_sharedOfficerSquads.size();)
        {
            SharedOfficerSquad& squad = g_sharedOfficerSquads[i];
            const bool connected = std::find(connectedPlayers.begin(), connectedPlayers.end(),
                squad.playerHandle) != connectedPlayers.end();
            if (connected)
            {
                squad.lastSeenAtMs = now;
                ++i;
                continue;
            }
            const bool rideAlongStillDraining = std::any_of(
                g_sharedPlayerRideAlongStates.begin(), g_sharedPlayerRideAlongStates.end(),
                [&squad](const SharedPlayerRideAlongState& state)
                {
                    return state.playerHandle == squad.playerHandle;
                });
            if (policeai::ShouldExpireSharedSquad(false, now, squad.lastSeenAtMs,
                    kSharedSquadDisconnectGraceMs) && !rideAlongStillDraining)
            {
                const int departedPlayer = squad.playerHandle;
                g_sharedProtectionAssignments.erase(std::remove_if(
                    g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                    [departedPlayer](const SharedProtectionAssignment& assignment)
                    {
                        return assignment.playerHandle == departedPlayer;
                    }), g_sharedProtectionAssignments.end());
                WriteLog("INFO", "Expired disconnected SA:COOP player squad after grace period. player=%d officers=%zu. Officers will be redistributed.",
                    departedPlayer, squad.officerHandles.size());
                g_sharedOfficerSquads.erase(g_sharedOfficerSquads.begin() + i);
                continue;
            }
            ++i;
        }

        // A null lookup can mean the officer is streamed out. Only confirmed
        // dead peds are removed from their permanent squad.
        for (SharedOfficerSquad& squad : g_sharedOfficerSquads)
        {
            squad.officerHandles.erase(std::remove_if(squad.officerHandles.begin(), squad.officerHandles.end(),
                [](int handle)
                {
                    void* ped = g_getPed ? g_getPed(handle) : nullptr;
                    if (!ped)
                        return false;
                    return *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                        ScriptCommand(0x0118).I(handle).Run();
                }), squad.officerHandles.end());
        }

        for (int playerHandle : connectedPlayers)
        {
            void* playerPed = g_getPed(playerHandle);
            if (!playerPed || !policeai::IsCurrentPedHandle(playerHandle, g_getPedRef(playerPed)))
                continue;
            const auto squad = std::find_if(g_sharedOfficerSquads.begin(), g_sharedOfficerSquads.end(),
                [playerHandle](const SharedOfficerSquad& entry) { return entry.playerHandle == playerHandle; });
            if (squad == g_sharedOfficerSquads.end())
            {
                SharedOfficerSquad entry;
                entry.playerHandle = playerHandle;
                entry.lastSeenAtMs = now;
                g_sharedOfficerSquads.push_back(entry);
                WriteLog("INFO", "Created independent backup squad for connected player %d.", playerHandle);
            }
        }

        // Build the currently connected squads in player-list order. New
        // officers always go to the smallest squad, with rotating tie breaks.
        // Existing officers stay with connected players. After a confirmed
        // disconnect grace period, the old squad expires and its officers are
        // fairly assigned to the remaining connected players.
        std::vector<SharedOfficerSquad*> connectedSquads;
        std::vector<size_t> squadCounts;
        connectedSquads.reserve(connectedPlayers.size());
        squadCounts.reserve(connectedPlayers.size());
        for (int playerHandle : connectedPlayers)
        {
            auto squad = std::find_if(g_sharedOfficerSquads.begin(), g_sharedOfficerSquads.end(),
                [playerHandle](const SharedOfficerSquad& entry) { return entry.playerHandle == playerHandle; });
            if (squad == g_sharedOfficerSquads.end())
                continue;
            squad->lastSeenAtMs = now;
            connectedSquads.push_back(&(*squad));
            squadCounts.push_back(squad->officerHandles.size());
        }

        if (connectedSquads.empty())
            return;
        g_sharedSquadNextAssignmentStartIndex %= connectedSquads.size();

        for (int officerHandle : g_officers)
        {
            const bool alreadyAssigned = std::any_of(g_sharedOfficerSquads.begin(), g_sharedOfficerSquads.end(),
                [officerHandle](const SharedOfficerSquad& squad)
                {
                    return std::find(squad.officerHandles.begin(), squad.officerHandles.end(), officerHandle) != squad.officerHandles.end();
                });
            if (alreadyAssigned)
                continue;
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;

            const size_t squadIndex = policeai::FindLeastPopulatedSharedSquad(
                squadCounts.data(), squadCounts.size(), g_sharedSquadNextAssignmentStartIndex);
            if (squadIndex >= connectedSquads.size() ||
                !policeai::CanAssignSharedSquadOfficer(squadCounts[squadIndex]))
                continue;

            SharedOfficerSquad* squad = connectedSquads[squadIndex];
            squad->officerHandles.push_back(officerHandle);
            ++squadCounts[squadIndex];
            g_sharedSquadNextAssignmentStartIndex = (squadIndex + 1) % connectedSquads.size();
            WriteLog("INFO", "Fairly assigned officer %d to player %d squad. squad_size=%zu connected_players=%zu.",
                officerHandle, squad->playerHandle, squad->officerHandles.size(), connectedSquads.size());
        }
    }

    bool IsInVehicle(void* ped);
    int GetVehicleDriverHandle(int vehicleHandle);
    int GetPedVehicleHandle(int pedHandle);

    int GetPedCurrentWeaponType(int pedHandle)
    {
        int weaponType = 0;
        if (pedHandle >= 0)
            ScriptCommand(0x0470).I(pedHandle).Out(&weaponType).Run();
        return weaponType;
    }

    int FindNearestAttacker(
        void* victim,
        float maxDistance,
        const std::vector<int>* claimedTargets = nullptr)
    {
        if (!victim || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return -1;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return -1;
        const int victimHandle = g_getPedRef(victim);
        if (victimHandle < 0)
            return -1;
        const Vec3 origin = PedPosition(victim);
        const int8_t area = *(int8_t*)((uint8_t*)victim + kPedArea);
        const float maxDistanceSquared = maxDistance * maxDistance;
        float bestScore = std::numeric_limits<float>::lowest();
        int bestHandle = -1;
        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (handle == victimHandle || IsOfficerHandle(handle) ||
                (claimedTargets && !policeai::IsUnclaimedSharedThreatTarget(
                    handle, claimedTargets->data(), claimedTargets->size())))
                continue;
            void* ped = g_getPed(handle);
            if (!ped || IsSaCoopPlayerCopy(ped) || IsMirroredPoliceOfficerPed(ped) ||
                !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;
            const int pedType = *(int32_t*)((uint8_t*)ped + kPedType);
            const int modelId = *(int16_t*)((uint8_t*)ped + kPedModel);
            if (policeai::IsProtectedPlayerPedType(pedType) ||
                pedType == kCopPedType ||
                policeai::IsProtectedMissionFriendlyModel(modelId))
                continue;

            const float distanceSquared = DistanceSquared(origin, PedPosition(ped));
            if (distanceSquared > maxDistanceSquared)
                continue;
            const bool damagedVictim = ScriptCommand(0x051A).I(victimHandle).I(handle).Run();
            const bool activelyTargeting = IsPedTaskTargetingPed(ped, victim);
            const bool confirmedRetaliation = policeai::ShouldRetaliateToPed(
                damagedVictim, handle == victimHandle, IsOfficerHandle(handle),
                policeai::IsMissionPedType(pedType),
                IsHostilePedTypeToBackup(pedType) || policeai::IsRivalGangModel(modelId));
            if (!confirmedRetaliation &&
                !policeai::ShouldEngagePreemptiveThreat(false, activelyTargeting))
                continue;
            // Final safe-target validation also permits a hostile driver while
            // continuing to reject local/remote players, cops, and managed backup.
            if (!GetAttackerByHandle(handle, victim, true))
                continue;

            const int weaponType = GetPedCurrentWeaponType(handle);
            const bool rangedThreat = policeai::IsRangedCombatWeapon(weaponType);
            const bool vehicleThreat = GetPedVehicleHandle(handle) >= 0;
            const float score = policeai::CombatThreatPriorityScore(
                damagedVictim, activelyTargeting, rangedThreat, vehicleThreat,
                policeai::IsRivalGangModel(modelId), distanceSquared);
            if (score > bestScore)
            {
                bestScore = score;
                bestHandle = handle;
            }
        }
        return bestHandle;
    }

    // Forward declaration: remote SA:COOP player copies need the directional
    // aim fallback because damage attribution is local to the victim's phone.
    bool IsPedAttackingToward(void* attacker, void* protectedTarget);

    // Return the driver of the nearest vehicle that GTA confirms damaged this
    // on-foot managed officer. Criminal classification and vehicle proximity
    // alone are never sufficient to trigger this response.
    // Read the active native weapon task to identify NPCs already aiming at a
    // protected player. SA:COOP's Android 2.11.311 ARM64 source verifies the
    // intelligence pointer, GetTaskUseGun accessor, task target offset, and
    // gang drive-by target offset. This is read-only and does not alter tasks.
    bool IsPedTaskTargetingPed(void* attacker, void* protectedTarget, bool includeAimPoint)
    {
#if defined(__aarch64__)
        constexpr int kPedIntelligence = 0x538;
        // The Android 64-bit CTaskSimpleFight layout places m_pTargetEntity
        // at +0x20. SA:COOP independently verifies its trailing combo fields
        // at +0x38/+0x39 in this exact Android 2.11.311 build.
        constexpr int kTaskFightTarget = 0x20;
        constexpr int kTaskUseGunTarget = 0x28;
        constexpr int kTaskUseGunTargetAt = 0x30;
        constexpr int kTaskGangDriveByType = 1022;
        constexpr int kTaskGangDriveByTarget = 0x48;
        constexpr int kTaskGangDriveByTargetAt = 0x50;
        constexpr float kAimPointProtectionRadius = 3.0f;
        if (!attacker || !protectedTarget)
            return false;
        void* intelligence = *reinterpret_cast<void**>((uint8_t*)attacker + kPedIntelligence);
        if (!intelligence)
            return false;
        if (g_pedGetTaskFighting)
        {
            void* fightTask = g_pedGetTaskFighting(intelligence);
            if (fightTask &&
                *reinterpret_cast<void**>((uint8_t*)fightTask + kTaskFightTarget) == protectedTarget)
                return true;
        }
        if (g_pedGetTaskUseGun)
        {
            void* gunTask = g_pedGetTaskUseGun(intelligence);
            if (gunTask)
            {
                if (*reinterpret_cast<void**>((uint8_t*)gunTask + kTaskUseGunTarget) == protectedTarget)
                    return true;
                const Vec3 aimPoint = *reinterpret_cast<Vec3*>((uint8_t*)gunTask + kTaskUseGunTargetAt);
                if (includeAimPoint && DistanceSquared(aimPoint, PedPosition(protectedTarget)) <=
                    kAimPointProtectionRadius * kAimPointProtectionRadius)
                    return true;
            }
        }
        if (g_taskManagerFindActiveTaskByType)
        {
            void* taskManager = (uint8_t*)intelligence + 8;
            void* driveByTask = g_taskManagerFindActiveTaskByType(taskManager, kTaskGangDriveByType);
            if (driveByTask)
            {
                if (*reinterpret_cast<void**>((uint8_t*)driveByTask + kTaskGangDriveByTarget) == protectedTarget)
                    return true;
                const Vec3 aimPoint = *reinterpret_cast<Vec3*>((uint8_t*)driveByTask + kTaskGangDriveByTargetAt);
                if (includeAimPoint && DistanceSquared(aimPoint, PedPosition(protectedTarget)) <=
                    kAimPointProtectionRadius * kAimPointProtectionRadius)
                    return true;
            }
        }
#else
        (void)attacker;
        (void)protectedTarget;
#endif
        return false;
    }

    // GTA police are normally excluded from hostile-target selection. For a
    // connected remote player with wanted stars, an original police ped
    // actively targeting that player is a valid defensive target.
    int FindNearestPoliceOfficerTargetingPed(
        void* protectedTarget,
        float maxDistance,
        const std::vector<int>& claimedTargets)
    {
        if (!protectedTarget || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return -1;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return -1;
        const int protectedHandle = g_getPedRef(protectedTarget);
        if (protectedHandle < 0)
            return -1;
        const Vec3 origin = PedPosition(protectedTarget);
        const int8_t area = *(int8_t*)((uint8_t*)protectedTarget + kPedArea);
        float nearestDistanceSquared = maxDistance * maxDistance;
        int nearestHandle = -1;
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int candidateHandle = (index << 8) | (uint8_t)map[index];
            if (candidateHandle == protectedHandle || IsOfficerHandle(candidateHandle) ||
                !policeai::IsUnclaimedSharedThreatTarget(
                    candidateHandle, claimedTargets.data(), claimedTargets.size()))
                continue;
            void* candidate = g_getPed(candidateHandle);
            if (!candidate || IsSaCoopPlayerCopy(candidate) || IsMirroredPoliceOfficerPed(candidate) ||
                !policeai::IsCurrentPedHandle(candidateHandle, g_getPedRef(candidate)) ||
                *(float*)((uint8_t*)candidate + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)candidate + kPedArea) != area ||
                *(int32_t*)((uint8_t*)candidate + kPedType) != kCopPedType)
                continue;
            const bool damageConfirmed =
                ScriptCommand(0x051A).I(protectedHandle).I(candidateHandle).Run();
            if (!damageConfirmed &&
                !IsPedTaskTargetingPed(candidate, protectedTarget) &&
                !IsPedTaskTargetingPed(candidate, protectedTarget, true) &&
                !IsPedAttackingToward(candidate, protectedTarget))
                continue;
            const float distanceSquared = DistanceSquared(origin, PedPosition(candidate));
            if (distanceSquared > nearestDistanceSquared)
                continue;
            nearestDistanceSquared = distanceSquared;
            nearestHandle = candidateHandle;
        }
        return nearestHandle;
    }

    // SA:COOP applies a friend's damage only on the friend's phone, so this
    // game never sees who hurt them, and a copied gunman does not always
    // carry their ped as its task target. Also treat an NPC that is aiming a
    // gun their way, or brawling right beside them, as their attacker.
    bool IsPedAttackingToward(void* attacker, void* protectedTarget)
    {
#if defined(__aarch64__)
        if (!attacker || !protectedTarget || !IsSaCoopPlayerCopy(protectedTarget))
            return false;
        // Grove Street allies may be shooting past the player at enemies.
        const int model = *(int16_t*)((uint8_t*)attacker + kPedModel);
        if (model >= 105 && model <= 107)
            return false;
        void* intelligence = *reinterpret_cast<void**>((uint8_t*)attacker + 0x538);
        if (!intelligence)
            return false;
        const Vec3 from = PedPosition(attacker);
        const Vec3 to = PedPosition(protectedTarget);
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (std::fabs(to.z - from.z) > 15.0f)
            return false;
        if (distance <= 2.5f && g_pedGetTaskFighting && g_pedGetTaskFighting(intelligence))
            return true;
        if (distance > 45.0f || distance < 0.5f || IsInVehicle(attacker) ||
            !g_pedGetTaskUseGun || !g_pedGetTaskUseGun(intelligence))
            return false;
        const float heading = *(float*)((uint8_t*)attacker + 0x6C4);
        return (-std::sin(heading) * dx + std::cos(heading) * dy) / distance >= 0.93f;
#else
        (void)attacker;
        (void)protectedTarget;
        return false;
#endif
    }

    bool IsConfirmedPoliceThreat(
        int attackerHandle,
        int victimHandle,
        void* attacker,
        void* protectedTarget)
    {
        if (attackerHandle < 0 || victimHandle < 0 || !attacker ||
            !protectedTarget || !g_getPedRef ||
            !policeai::IsCurrentPedHandle(attackerHandle, g_getPedRef(attacker)) ||
            *(float*)((uint8_t*)attacker + kPedHealth) <= 0.0f ||
            *(int32_t*)((uint8_t*)attacker + kPedType) != kCopPedType)
            return false;

        // Accept confirmed damage, a native weapon/fight task locked on the
        // protected player, or a directional gun aim toward an SA:COOP copy.
        const bool directTaskTarget =
            IsPedTaskTargetingPed(attacker, protectedTarget);
        return ScriptCommand(0x051A).I(victimHandle).I(attackerHandle).Run() ||
            directTaskTarget ||
            IsPedTaskTargetingPed(attacker, protectedTarget, true) ||
            IsPedAttackingToward(attacker, protectedTarget);
    }

    int FindNearestTaskTargetingPed(
        void* protectedTarget,
        float maxDistance,
        const std::vector<int>& claimedTargets)
    {
#if defined(__aarch64__)
        if (!protectedTarget || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return -1;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return -1;
        const int protectedHandle = g_getPedRef(protectedTarget);
        if (protectedHandle < 0)
            return -1;
        const Vec3 origin = PedPosition(protectedTarget);
        const int8_t area = *(int8_t*)((uint8_t*)protectedTarget + kPedArea);
        float bestScore = std::numeric_limits<float>::lowest();
        int bestHandle = -1;
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int candidateHandle = (index << 8) | (uint8_t)map[index];
            if (candidateHandle == protectedHandle || IsOfficerHandle(candidateHandle) ||
                !policeai::IsUnclaimedSharedThreatTarget(
                    candidateHandle, claimedTargets.data(), claimedTargets.size()))
                continue;
            void* candidate = g_getPed(candidateHandle);
            if (!candidate || IsSaCoopPlayerCopy(candidate) ||
                IsMirroredPoliceOfficerPed(candidate) ||
                !policeai::IsCurrentPedHandle(candidateHandle, g_getPedRef(candidate)) ||
                *(float*)((uint8_t*)candidate + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)candidate + kPedArea) != area)
                continue;
            const bool allowVehicle = IsInVehicle(candidate);
            const bool activelyTargeting = IsPedTaskTargetingPed(candidate, protectedTarget) ||
                IsPedAttackingToward(candidate, protectedTarget);
            if (!GetAttackerByHandle(candidateHandle, protectedTarget, allowVehicle) ||
                !policeai::ShouldEngagePreemptiveThreat(false, activelyTargeting))
                continue;
            const float distance = DistanceSquared(origin, PedPosition(candidate));
            if (distance > maxDistance * maxDistance)
                continue;
            const int weaponType = GetPedCurrentWeaponType(candidateHandle);
            const bool rangedThreat = policeai::IsRangedCombatWeapon(weaponType);
            const bool vehicleThreat = GetPedVehicleHandle(candidateHandle) >= 0;
            const int modelId = *(int16_t*)((uint8_t*)candidate + kPedModel);
            const float score = policeai::CombatThreatPriorityScore(
                false, activelyTargeting, rangedThreat, vehicleThreat,
                policeai::IsRivalGangModel(modelId), distance);
            if (score > bestScore)
            {
                bestScore = score;
                bestHandle = candidateHandle;
            }
        }
        return bestHandle;
#else
        (void)protectedTarget;
        (void)maxDistance;
        (void)claimedTargets;
        return -1;
#endif
    }

    // Grove Street protection explicitly treats Ballas and Los Santos Vagos
    // as rival gangs. Original GTA SA model IDs avoid mutating global relationships.
    int FindNearestRivalGangMember(
        void* protectedTarget,
        float maxDistance,
        const std::vector<int>& claimedTargets)
    {
        if (!protectedTarget || !g_getPed || !g_getPedRef || !g_pedPoolSlotAddress)
            return -1;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return -1;
        const int protectedHandle = g_getPedRef(protectedTarget);
        if (protectedHandle < 0)
            return -1;
        const Vec3 origin = PedPosition(protectedTarget);
        const int8_t area = *(int8_t*)((uint8_t*)protectedTarget + kPedArea);
        float bestDistance = maxDistance * maxDistance;
        int bestHandle = -1;
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int candidateHandle = (index << 8) | (uint8_t)map[index];
            if (candidateHandle == protectedHandle || IsOfficerHandle(candidateHandle) ||
                !policeai::IsUnclaimedSharedThreatTarget(
                    candidateHandle, claimedTargets.data(), claimedTargets.size()))
                continue;
            void* candidate = g_getPed(candidateHandle);
            if (!candidate || IsSaCoopPlayerCopy(candidate) ||
                IsMirroredPoliceOfficerPed(candidate) ||
                !policeai::IsCurrentPedHandle(candidateHandle, g_getPedRef(candidate)) ||
                *(float*)((uint8_t*)candidate + kPedHealth) <= 0.0f ||
                *(int8_t*)((uint8_t*)candidate + kPedArea) != area)
                continue;
            const int pedType = *(int32_t*)((uint8_t*)candidate + kPedType);
            const int modelId = *(int16_t*)((uint8_t*)candidate + kPedModel);
            if (!policeai::ShouldEngageRivalGangModel(
                    modelId, policeai::IsProtectedPlayerPedType(pedType),
                    pedType == kCopPedType, IsOfficerHandle(candidateHandle)))
                continue;
            if (!GetAttackerByHandle(candidateHandle, protectedTarget, IsInVehicle(candidate)))
                continue;
            const float distance = DistanceSquared(origin, PedPosition(candidate));
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestHandle = candidateHandle;
            }
        }
        return bestHandle;
    }

    int FindNearestVehicleAttacker(void* victim, float maxDistance, int& vehicleHandle)
    {
        vehicleHandle = -1;
        if (!victim || IsInVehicle(victim) || !g_getPedRef || !g_getVehicle ||
            !g_vehiclePoolSlotAddress)
            return -1;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
            return -1;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Vehicle))
            return -1;

        const int victimHandle = g_getPedRef(victim);
        if (victimHandle < 0)
            return -1;

        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const int playerHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        const int playerVehicleHandle = playerHandle >= 0
            ? GetPedVehicleHandle(playerHandle) : -1;
        const Vec3 origin = PedPosition(victim);
        const int8_t area = *(int8_t*)((uint8_t*)victim + kPedArea);
        float bestDistance = maxDistance * maxDistance;
        int bestDriverHandle = -1;
        int bestVehicleHandle = -1;

        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;

            const int candidateHandle = (index << 8) | (uint8_t)map[index];
            if (candidateHandle == playerVehicleHandle || IsProtectedPlayerVehicle(candidateHandle) ||
                candidateHandle == g_backupVehicleHandle ||
                candidateHandle == g_cruiserHandle ||
                candidateHandle == g_airSupportVehicleHandle)
                continue;

            bool managedConvoyVehicle = false;
            for (const ConvoyCruiser& unit : g_convoyCruisers)
            {
                if (unit.vehicleHandle == candidateHandle)
                {
                    managedConvoyVehicle = true;
                    break;
                }
            }
            if (managedConvoyVehicle)
                continue;

            void* vehicle = g_getVehicle(candidateHandle);
            if (!vehicle)
                continue;

            Vec3 vehiclePosition{};
            ScriptCommand(0x00AA).I(candidateHandle)
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
                .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z))
                .Run();

            const float distance = DistanceSquared(origin, vehiclePosition);
            if (distance >= bestDistance)
                continue;

            // SCM 051B is GTA's native "actor damaged by car" attribution.
            if (!ScriptCommand(0x051B).I(victimHandle).I(candidateHandle).Run())
                continue;

            const int driverHandle = GetVehicleDriverHandle(candidateHandle);
            void* driver = driverHandle >= 0 ? g_getPed(driverHandle) : nullptr;
            if (!driver || IsSaCoopPlayerCopy(driver) || IsMirroredPoliceOfficerPed(driver) ||
                driverHandle == playerHandle || driverHandle == g_airSupportPilotHandle ||
                IsOfficerHandle(driverHandle) ||
                *(float*)((uint8_t*)driver + kPedHealth) <= 0.0f ||
                !IsInVehicle(driver) ||
                GetPedVehicleHandle(driverHandle) != candidateHandle ||
                *(int8_t*)((uint8_t*)driver + kPedArea) != area)
                continue;

            const int driverType = *(int32_t*)((uint8_t*)driver + kPedType);
            const int driverModelId = *(int16_t*)((uint8_t*)driver + kPedModel);
            if (policeai::IsProtectedPlayerPedType(driverType) ||
                driverType == kCopPedType ||
                policeai::IsProtectedMissionFriendlyModel(driverModelId))
                continue;
            if (policeai::IsMissionPedType(driverType) &&
                !IsHostilePedTypeToBackup(driverType) &&
                !policeai::IsRivalGangModel(driverModelId))
                continue;

            bestDistance = distance;
            bestDriverHandle = driverHandle;
            bestVehicleHandle = candidateHandle;
        }

        vehicleHandle = bestVehicleHandle;
        return bestDriverHandle;
    }


    // A timed GTA go-to order teleports the ped onto its target when the time
    // runs out. A time of -2 starts no timer.
    constexpr int kNeverWarpTaskTime = -2;

    void GoTo(int officer, const Vec3& target, int movement = 4, int duration = kNeverWarpTaskTime)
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

    // GTA SCM 06AC returns the actor's current movement speed. This works
    // for both the local player ped and SA:COOP's streamed PLAYER2 ped copies.
    bool GetActorMovementSpeed(int actorHandle, float& speed)
    {
        speed = 0.0f;
        int32_t speedBits = 0;
        if (actorHandle < 0 || !ScriptCommand(0x06AC).I(actorHandle).Out(&speedBits).Run())
            return false;
        std::memcpy(&speed, &speedBits, sizeof(speed));
        if (!std::isfinite(speed) || speed < 0.0f)
        {
            speed = 0.0f;
            return false;
        }
        return true;
    }

    void ForgetFollowMovementState(int officerHandle)
    {
        g_followMovementStates.erase(
            std::remove_if(g_followMovementStates.begin(), g_followMovementStates.end(),
                [officerHandle](const FollowMovementState& state)
                {
                    return state.officerHandle == officerHandle;
                }),
            g_followMovementStates.end());
    }

    // Adapt each officer to the assigned player's actual movement. 0859 is
    // GTA's native walk-alongside task. 05F5 uses GTA's pedestrian path network
    // for run/sprint catch-up instead of sending officers straight through
    // buildings. The target is refreshed as the player changes streets, while
    // a progress monitor retries the native path task if an officer gets stuck.
    // This controller is shared by local and remote-player squads.
    bool IssueAdaptiveFollowOrder(int officerHandle, int targetHandle, uint64_t now)
    {
        if (officerHandle < 0 || targetHandle < 0 || !g_getPed || !g_getPedRef)
            return false;
        void* officer = g_getPed(officerHandle);
        void* target = g_getPed(targetHandle);
        void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        // A local player ped does not carry SA:COOP's remote-player data pointer.
        // Explicitly reject it as an AI task subject before issuing any follow task.
        if (!officer || !target || officer == target || officer == localPlayer || IsSaCoopPlayerCopy(officer) ||
            !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
            !policeai::IsCurrentPedHandle(targetHandle, g_getPedRef(target)) ||
            *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
            *(float*)((uint8_t*)target + kPedHealth) <= 0.0f ||
            ScriptCommand(0x0118).I(officerHandle).Run() ||
            ScriptCommand(0x0118).I(targetHandle).Run() ||
            IsInVehicle(officer) || IsInVehicle(target) ||
            *(int8_t*)((uint8_t*)officer + kPedArea) != *(int8_t*)((uint8_t*)target + kPedArea))
            return false;

        const Vec3 officerPosition = PedPosition(officer);
        const Vec3 targetPosition = PedPosition(target);
        const float distanceSquared = DistanceSquared(officerPosition, targetPosition);
        const float distance = std::sqrt(distanceSquared);
        float targetSpeed = 0.0f;
        GetActorMovementSpeed(targetHandle, targetSpeed);
        const FollowMovementMode desiredMode = static_cast<FollowMovementMode>(
            policeai::SelectFollowMoveMode(targetSpeed, distance));

        auto state = std::find_if(g_followMovementStates.begin(), g_followMovementStates.end(),
            [officerHandle](const FollowMovementState& item)
            {
                return item.officerHandle == officerHandle;
            });
        const bool sameTargetAndMode = state != g_followMovementStates.end() &&
            state->targetHandle == targetHandle && state->mode == desiredMode;
        const uint64_t elapsed = state != g_followMovementStates.end() && now >= state->lastIssuedAtMs
            ? now - state->lastIssuedAtMs : std::numeric_limits<uint64_t>::max();

        bool stalledPath = false;
        if (state != g_followMovementStates.end() && now >= state->lastProgressSampleMs &&
            now - state->lastProgressSampleMs >= policeai::kFollowPathProgressSampleMs)
        {
            const float progressDistance = std::sqrt(
                DistanceSquared(state->lastOfficerPosition, officerPosition));
            if (policeai::IsFollowPathStalled(distance, progressDistance,
                state->stalledSinceMs != 0 && now >= state->stalledSinceMs
                    ? now - state->stalledSinceMs : 0))
            {
                stalledPath = true;
            }
            if (distance > policeai::kFollowPathStallMinDistance &&
                progressDistance < policeai::kFollowPathProgressThreshold)
            {
                if (state->stalledSinceMs == 0)
                    state->stalledSinceMs = now;
                stalledPath = policeai::IsFollowPathStalled(distance, progressDistance,
                    now >= state->stalledSinceMs ? now - state->stalledSinceMs : 0);
            }
            else
            {
                state->stalledSinceMs = 0;
            }
            state->lastOfficerPosition = officerPosition;
            state->lastProgressSampleMs = now;
        }

        // Each officer holds their own spot in a ring around the player.
        const float ringAngle = static_cast<float>((officerHandle >> 8) % 8) * 0.7853982f;
        const Vec3 ringSpot{targetPosition.x + std::cos(ringAngle) * 2.4f,
            targetPosition.y + std::sin(ringAngle) * 2.4f, targetPosition.z};
        if (targetSpeed < 0.5f && distance < 9.0f)
        {
            if (DistanceSquared(officerPosition, ringSpot) <= 1.44f)
                return true;
            if (state != g_followMovementStates.end() && elapsed < 2200)
                return true;
            GoTo(officerHandle, ringSpot, 4);
            FollowMovementState next{officerHandle, targetHandle, FollowMovementMode::Walk, targetPosition, now};
            next.lastOfficerPosition = officerPosition;
            next.lastProgressSampleMs = now;
            if (state == g_followMovementStates.end())
                g_followMovementStates.push_back(next);
            else
                *state = next;
            return true;
        }

        if (desiredMode == FollowMovementMode::Walk)
        {
            if (sameTargetAndMode && elapsed < 5000 && !stalledPath)
                return true;
            const uint64_t suppressedBefore = g_suppressedTaskCommandCount;
            const bool issued = ScriptCommand(0x0859).I(officerHandle).I(targetHandle).Run();
            if (!issued || g_suppressedTaskCommandCount != suppressedBefore)
                return false;
            FollowMovementState next{officerHandle, targetHandle, desiredMode, targetPosition, now};
            next.lastOfficerPosition = officerPosition;
            next.lastProgressSampleMs = now;
            if (state == g_followMovementStates.end())
                g_followMovementStates.push_back(next);
            else
                *state = next;
            if (std::find(g_followFootstepsIssuedHandles.begin(),
                g_followFootstepsIssuedHandles.end(), officerHandle) == g_followFootstepsIssuedHandles.end())
                g_followFootstepsIssuedHandles.push_back(officerHandle);
            WriteLog("INFO", "Adaptive squad follow switched to native walking. officer=%d target=%d distance=%.1f target_speed=%.2f.",
                officerHandle, targetHandle, distance, targetSpeed);
            return true;
        }

        const bool activePathTask = HasActiveTaskRecord(0x05D3, officer);
        const bool targetMoved = state != g_followMovementStates.end() &&
            state->targetHandle == targetHandle &&
            DistanceSquared(state->lastTargetPosition, targetPosition) >=
                policeai::kFollowTargetRefreshDistance * policeai::kFollowTargetRefreshDistance;
        if (sameTargetAndMode && elapsed < policeai::kFollowTaskRefreshMs && !stalledPath)
            return true;
        if (sameTargetAndMode && activePathTask && !targetMoved && !stalledPath &&
            elapsed < policeai::kFollowBurstTaskDurationMs)
            return true;

        // Run to the ring spot, never onto the player.
        const Vec3 goal = ringSpot;
        const uint64_t suppressedBefore = g_suppressedTaskCommandCount;
        const int moveMode = static_cast<int>(desiredMode);
        const bool issued = ScriptCommand(0x05D3)
            .I(officerHandle)
            .F(goal.x).F(goal.y).F(goal.z)
            .I(moveMode).I(kNeverWarpTaskTime).Run();
        if (!issued || g_suppressedTaskCommandCount != suppressedBefore)
            return false;

        FollowMovementState next{officerHandle, targetHandle, desiredMode, targetPosition, now};
        next.lastOfficerPosition = officerPosition;
        next.lastProgressSampleMs = now;
        if (state == g_followMovementStates.end())
            g_followMovementStates.push_back(next);
        else
            *state = next;
        if (std::find(g_followFootstepsIssuedHandles.begin(),
            g_followFootstepsIssuedHandles.end(), officerHandle) == g_followFootstepsIssuedHandles.end())
            g_followFootstepsIssuedHandles.push_back(officerHandle);
        WriteLog("INFO", "Adaptive squad follow switched to GTA pedestrian pathfinding. officer=%d target=%d mode=%d distance=%.1f target_speed=%.2f recovery=%d.",
            officerHandle, targetHandle, moveMode, distance, targetSpeed, stalledPath ? 1 : 0);
        return true;
    }

    bool IssueTacticalPositionOrder(
        int officerHandle, int targetHandle, const Vec3& destination,
        policeai::TacticalOfficerRole role, uint64_t now)
    {
        if (officerHandle < 0 || targetHandle < 0 || !g_getPed || !g_getPedRef)
            return false;
        void* officer = g_getPed(officerHandle);
        void* target = g_getPed(targetHandle);
        void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        // Do not allow a player entity to become the subject of a tactical
        // formation task, even if a stale squad handle slips into the roster.
        if (!officer || !target || officer == target || officer == localPlayer || IsSaCoopPlayerCopy(officer) ||
            !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
            !policeai::IsCurrentPedHandle(targetHandle, g_getPedRef(target)) ||
            *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
            *(float*)((uint8_t*)target + kPedHealth) <= 0.0f ||
            IsInVehicle(officer) || IsInVehicle(target) ||
            *(int8_t*)((uint8_t*)officer + kPedArea) != *(int8_t*)((uint8_t*)target + kPedArea))
            return false;

        const Vec3 targetPosition = PedPosition(target);
        const Vec3 officerPosition = PedPosition(officer);
        auto state = std::find_if(g_tacticalPositionStates.begin(),
            g_tacticalPositionStates.end(),
            [officerHandle](const TacticalPositionState& item)
            {
                return item.officerHandle == officerHandle;
            });
        const bool targetChanged = state == g_tacticalPositionStates.end() ||
            state->targetHandle != targetHandle || state->role != role;
        const bool positionChanged = state == g_tacticalPositionStates.end() ||
            DistanceSquared(state->lastTargetPosition, targetPosition) >= 16.0f ||
            DistanceSquared(state->lastDestination, destination) >= 9.0f;
        if (!policeai::ShouldRefreshTacticalPosition(now,
                state == g_tacticalPositionStates.end() ? 0 : state->lastIssuedAtMs,
                targetChanged, positionChanged))
            return true;

        if (DistanceSquared(officerPosition, destination) <= 6.25f)
            return true;

        // 05F5 is GTA's established coordinate movement task, already used by the mod's
        // GoTo helper. Avoid 05F5 here because it triggered a native null-pointer
        // crash in libGame.so on the user's 2.11.311 session.
        const uint64_t suppressedBefore = g_suppressedTaskCommandCount;
        const bool issued = ScriptCommand(0x05D3)
            .I(officerHandle)
            .F(destination.x).F(destination.y).F(destination.z)
            .I(6).I(kNeverWarpTaskTime).Run();
        if (!issued || g_suppressedTaskCommandCount != suppressedBefore)
            return false;

        TacticalPositionState next{};
        next.officerHandle = officerHandle;
        next.targetHandle = targetHandle;
        next.role = role;
        next.lastTargetPosition = targetPosition;
        next.lastDestination = destination;
        next.lastIssuedAtMs = now;
        if (state == g_tacticalPositionStates.end())
            g_tacticalPositionStates.push_back(next);
        else
            *state = next;
        return true;
    }

    void LookAt(int officer, int target)
    {
        if (officer < 0 || target < 0 || !g_getPed)
            return;

        void* ped = g_getPed(officer);
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!ped || ped == player || IsSaCoopPlayerCopy(ped) || !g_getPed(target))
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
        g_policeBikeBackupPending = false;
        g_policeBikePreviousBackupVehicleHandle = -1;
        g_policeBikeModelRequestAtMs = 0;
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
        if (g_policeBikeVehicleHandle >= 0 && g_getVehicle && g_getVehicle(g_policeBikeVehicleHandle))
        {
            ScriptCommand(0x00A6).I(g_policeBikeVehicleHandle).Run();
            WriteLog("INFO", "Removed managed Motor Division HPV-1000 during STOP AI. vehicle=%d.", g_policeBikeVehicleHandle);
        }
        g_policeBikeVehicleHandle = -1;
        g_policeBikeOfficerHandle = -1;
        g_policeBikePreviousBackupVehicleHandle = -1;
        g_policeBikeLastOrderMs = 0;
        g_policeBikeLastTarget = {};
        g_policeBikeTargetValid = false;
        g_policeBikeDismountIssued = false;
        g_policeBikeDismounted = false;
        g_policeBikeDismountOrderMs = 0;
        g_officers.clear();
        g_taskCommandStamps.clear();
        g_suppressedTaskCommandCount = 0;
        g_lastTaskRecordDiagnosticMs = 0;
        g_sharedPlayerRideAlongStates.clear();
        g_passengerDriveByStates.clear();
        g_sharedOfficerSquads.clear();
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
        g_backupArrivalLeaveAnyCarHandles.clear();
        g_backupArrivalImmediateExitHandles.clear();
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
        g_backupVehicleMissingSinceMs = 0;
        g_backupLastKnownVehiclePosition = {};
        g_backupLastKnownVehiclePositionValid = false;
        g_backupReplacementQueued = false;
        g_backupOnFootFallbackActive = false;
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
        g_backupArrivalLeaveAnyCarHandles.clear();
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
        g_followMovementStates.clear();
        g_missingOfficerStates.clear();
        g_tacticalPositionStates.clear();
        g_injuredOfficerReportedHandles.clear();
        g_lastConfirmedThreatAtMs = 0;
        g_lastInjuredOfficerReportAtMs = 0;
        g_lastAutomaticReinforcementAtMs = 0;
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
            const uint64_t remainingSeconds = (g_settings.backupRequestCooldownMs - elapsed + 999) / 1000;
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
        policeai::LAPDBackupDispatchType dispatchType = policeai::LAPDBackupDispatchType::Precinct;
        int requested = 2;
        if (agency == BackupAgency::LAPD)
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            const bool playerInWater = playerHandle >= 0 && ScriptCommand(0x04AD).I(playerHandle).Run();
            const bool playerInBoat = playerHandle >= 0 && ScriptCommand(0x04A7).I(playerHandle).Run();
            const int cityId = GetCityIdAtPosition(PedPosition(player));
            dispatchType = policeai::SelectLAPDBackupDispatchType(playerInWater, playerInBoat, cityId);
            requested = policeai::GetLAPDBackupDispatchProfile(dispatchType, cityId).officerCount;
        }
        else if (agency == BackupAgency::SWAT)
            requested = 4;
        else if (agency == BackupAgency::FBI)
            requested = 3;
        else
            requested = 8;

        const bool duplicateActiveRequest =
            (g_pendingBackup > 0 || g_backupVehicleHandle >= 0) &&
            g_backupAgency == agency && g_backupDispatchType == dispatchType;
        const bool duplicateQueuedRequest = std::any_of(
            g_backupRequestQueue.begin(), g_backupRequestQueue.end(),
            [agency, dispatchType](const BackupRequest& request)
            {
                return request.agency == agency && request.dispatchType == dispatchType;
            });
        if (duplicateActiveRequest || duplicateQueuedRequest)
        {
            Toast("A matching police response is already active or queued.");
            WriteLog("INFO", "Suppressed duplicate backup request. agency=%d dispatch_type=%d active_duplicate=%d queued_duplicate=%d.",
                (int)agency, (int)dispatchType,
                duplicateActiveRequest ? 1 : 0, duplicateQueuedRequest ? 1 : 0);
            return;
        }

        PlayPlayerPhoneCallAnimation(player);
        RequestBackupVoiceLine(player);
        g_backupRequestQueue.push_back({agency, requested, dispatchType});
        g_lastBackupRequestAtMs = now;
        const bool queuedBehindAnotherUnit =
            g_pendingBackup > 0 || g_backupVehicleHandle >= 0 || g_backupRequestQueue.size() > 1;
        if (queuedBehindAnotherUnit)
            Toast("Backup request accepted and queued. Another unit will respond when the current dispatch clears.");
        else if (agency == BackupAgency::SWAT)
            Toast("SWAT truck backup request accepted.");
        else if (agency == BackupAgency::FBI)
            Toast("FBI backup request accepted.");
        else if (dispatchType == policeai::LAPDBackupDispatchType::CoastGuard)
            Toast("Coast Guard backup request accepted. A Predator boat is being dispatched.");
        else if (dispatchType == policeai::LAPDBackupDispatchType::RuralSheriff)
            Toast("County Sheriff backup request accepted. A Ranger patrol is being dispatched.");
        else
            Toast("LAPD backup request accepted.");
        WriteLog("INFO", "Backup request accepted. agency=%d dispatch_type=%d requested_officers=%d queued=%d cooldown_ms=%llu.",
            (int)agency, (int)dispatchType, requested, queuedBehindAnotherUnit ? 1 : 0,
            (unsigned long long)g_settings.backupRequestCooldownMs);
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
            const uint64_t remainingSeconds = (g_settings.backupRequestCooldownMs - elapsed + 999) / 1000;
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
            kPoliceMaverickModel, (unsigned long long)g_settings.backupRequestCooldownMs);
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

    // The CPed vehicle pointer can temporarily clear while GTA still considers
    // a ped seated. Use SCM's own occupancy query for backup dismount decisions.
    // 00DF = IS_CHAR_IN_ANY_CAR, 0811 = GET_CAR_CHAR_IS_USING.
    bool IsPedInSpecificVehicleScript(int pedHandle, int expectedVehicleHandle)
    {
        if (pedHandle < 0 || expectedVehicleHandle < 0)
            return false;
        if (!ScriptCommand(0x00DF).I(pedHandle).Run())
            return false;

        int occupiedVehicleHandle = -1;
        ScriptCommand vehicleQuery(0x0811);
        vehicleQuery.I(pedHandle).Out(&occupiedVehicleHandle).Run();
        if (!vehicleQuery.WasAccepted())
        {
            // 0811 is an unconditional SCM command, so Run()'s condition
            // result is not its execution status. Use WasAccepted(). If GTA
            // confirms car occupancy but the query cannot execute, retain the
            // vehicle association conservatively.
            WriteLog("WARN", "SCM vehicle occupancy query could not execute during backup dismount check. officer=%d expected_vehicle=%d.",
                pedHandle, expectedVehicleHandle);
            return true;
        }
        return occupiedVehicleHandle == expectedVehicleHandle;
    }

    int GetVehicleDriverHandle(int vehicleHandle)
    {
        int driverHandle = -1;
        ScriptCommand(0x046C).I(vehicleHandle).Out(&driverHandle).Run();
        return driverHandle;
    }

    // Resolve the vehicle occupied by the local player, regardless of who is
    // driving it. In SA:COOP another player may be the driver while Police AI
    // still needs to use this vehicle as the moving convoy anchor.
    bool ResolvePlayerOccupiedVehicle(void* player, int& playerHandle,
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

        // The player must actually be seated in this vehicle. Do not require
        // the local player to be the driver because SA:COOP can replicate a
        // different player as the driver of the same vehicle.
        return vehicleHandle >= 0 && g_getVehicle && g_getVehicle(vehicleHandle) &&
            pedVehicleHandle == vehicleHandle;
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
            if (IsVehiclePassengerSeatFree(vehicleHandle, seat))
                continue; // 0432 is unsafe on an empty seat
            int passengerHandle = -1;
            ScriptCommand(0x0432).I(vehicleHandle).I(seat).Out(&passengerHandle).Run();
            if (passengerHandle >= 0 && !isManagedPed(passengerHandle))
                return true;
        }
        return false;
    }

    // Issue a native leave-any-car task only after validating both pool handles,
    // the live ped identity, health, and current vehicle ownership. Batch callers
    // are capped at eight officers so one frame cannot flood the SCM task queue.
    float ReadVehicleSpeed(int vehicleHandle)
    {
        int32_t bits = 0;
        ScriptCommand(0x02E3).I(vehicleHandle).Out(&bits).Run();
        float speed = 0.0f;
        std::memcpy(&speed, &bits, sizeof(speed));
        return std::isfinite(speed) ? speed : 0.0f;
    }

    // Ease off as the vehicle closes on its stopping point instead of
    // cruising in and stopping dead. Called every tick while approaching.
    void SlowForArrival(int vehicleHandle, float distance, float stopDistance)
    {
        const float speed = ReadVehicleSpeed(vehicleHandle);
        const float limit = std::sqrt(10.0f * std::max(0.0f, distance - stopDistance)) + 3.0f;
        if (speed > limit + 0.5f)
            ScriptCommand(0x04BA).I(vehicleHandle).F(std::max(limit * 1.2f, speed * 1.1f)).Run();
    }

    bool IssueGuardedOfficerExit(int officerHandle, int expectedVehicleHandle, uint64_t now,
        bool immediate = false, bool leaveAnyCar = false)
    {
        if (officerHandle < 0 || expectedVehicleHandle < 0 || !g_getPed ||
            !g_getPedRef || !g_getVehicle || !g_getVehicle(expectedVehicleHandle))
            return false;

        void* officer = g_getPed(officerHandle);
        if (!officer || !policeai::IsCurrentPedHandle(
                officerHandle, g_getPedRef(officer)) ||
            *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
            !policeai::ShouldIssueBackupVehicleExit(
                true,
                !ScriptCommand(0x0118).I(officerHandle).Run(), // alive (0118 = is dead)
                ScriptCommand(0x00DF).I(officerHandle).Run(), // IS_CHAR_IN_ANY_CAR
                // Replaces the unreliable GetPedVehicleHandle(officerHandle) == expectedVehicleHandle
                // pointer-only test with GTA's own IS_CHAR_IN_ANY_CAR / GET_CAR_CHAR_IS_USING result.
                IsPedInSpecificVehicleScript(officerHandle, expectedVehicleHandle)))
            return false;

        // Last resort for every exit path: GTA can keep a leave-car task
        // queued forever. If this officer is still seated 3 seconds after the
        // first request, place them beside the vehicle instead.
        struct ExitRequest { int officer; int vehicle; uint64_t firstAtMs; uint64_t lastAtMs; };
        static std::vector<ExitRequest> requests;
        requests.erase(std::remove_if(requests.begin(), requests.end(),
            [now](const ExitRequest& r) { return now < r.lastAtMs || now - r.lastAtMs > 8000; }),
            requests.end());
        auto request = std::find_if(requests.begin(), requests.end(),
            [&](const ExitRequest& r)
            { return r.officer == officerHandle && r.vehicle == expectedVehicleHandle; });
        if (request == requests.end())
            requests.push_back({officerHandle, expectedVehicleHandle, now, now});
        else
        {
            request->lastAtMs = now;
            if (now - request->firstAtMs >= 3000 &&
                !ScriptCommand(0x04A7).I(officerHandle).Run()) // never into water
            {
                const float side = (officerHandle >> 8) % 2 ? 2.2f : -2.2f;
                const float along = (float)((officerHandle >> 8) % 4) * 0.8f - 1.2f;
                Vec3 beside{};
                ScriptCommand(0x0407).I(expectedVehicleHandle).F(side).F(along).F(0.0f)
                    .Out(reinterpret_cast<int32_t*>(&beside.x))
                    .Out(reinterpret_cast<int32_t*>(&beside.y))
                    .Out(reinterpret_cast<int32_t*>(&beside.z)).Run();
                ScriptCommand(0x0792).I(officerHandle).Run();
                ScriptCommand(0x0362).I(officerHandle)
                    .F(beside.x).F(beside.y).F(beside.z).Run();
                WriteLog("WARN", "Backup officer would not leave the vehicle. Placed beside it. officer=%d vehicle=%d.",
                    officerHandle, expectedVehicleHandle);
                requests.erase(request);
                return true;
            }
        }

        // Escalate in distinct native stages. 05CD uses the normal door exit,
        // 0622 requests an immediate exit, and 0633 asks GTA to leave any car.
        // The final fallback deliberately has no vehicle argument, avoiding a
        // second dependency on the vehicle-specific leave task path.
        bool issued = false;
        const char* taskName = "TASK_LEAVE_CAR";
        if (leaveAnyCar)
        {
            ScriptCommand exitCommand(0x0633);
            exitCommand.I(officerHandle).Run();
            issued = exitCommand.WasAccepted();
            taskName = "TASK_LEAVE_ANY_CAR";
        }
        else
        {
            const uint16_t exitOpcode = immediate ? 0x0622 : 0x05CD;
            ScriptCommand exitCommand(exitOpcode);
            exitCommand.I(officerHandle).I(expectedVehicleHandle).Run();
            issued = exitCommand.WasAccepted();
            taskName = immediate ? "TASK_LEAVE_CAR_IMMEDIATELY" : "TASK_LEAVE_CAR";
        }
        if (issued)
            WriteLog("INFO", "Guarded %s issued for backup officer. officer=%d vehicle=%d at_ms=%llu.",
                taskName, officerHandle, expectedVehicleHandle, (unsigned long long)now);
        return issued;
    }

    void IssueBackupArrivalExitTasks(void* car)
    {
        const uint64_t now = NowMs();
        if (!car || g_backupVehicleHandle < 0 || !g_getVehicle ||
            g_getVehicle(g_backupVehicleHandle) != car)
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
        // The driver's road task keeps restoring cruise speed after arrival, so
        // IS_CAR_STOPPED may never pass and nobody gets out. Remove that task,
        // brake our own driver, and stop waiting after a short grace period.
        if (!playerDrivingResponseVehicle && g_backupArrivalHandled &&
            g_backupDriverHandle >= 0 &&
            GetVehicleDriverHandle(g_backupVehicleHandle) == g_backupDriverHandle)
        {
            static uint64_t haltedArrivalAtMs = 0;
            if (haltedArrivalAtMs != g_backupArrivalHandledAtMs)
            {
                haltedArrivalAtMs = g_backupArrivalHandledAtMs;
                ScriptCommand(0x0687).I(g_backupDriverHandle).Run(); // end drive task
            }
            ScriptCommand(0x00AD).I(g_backupVehicleHandle).F(0.0f).Run();
            const float rolling = ReadVehicleSpeed(g_backupVehicleHandle);
            ScriptCommand(0x04BA).I(g_backupVehicleHandle).F(rolling > 1.0f ? rolling : 0.0f).Run();
        }
        const bool vehicleStopped = ScriptCommand(0x01C1).I(g_backupVehicleHandle).Run() ||
            (g_backupArrivalHandled && now >= g_backupArrivalHandledAtMs + 1500);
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

        // Drop escalation markers as soon as an officer leaves this response
        // vehicle. This prevents a recycled ped handle inheriting an old
        // immediate-exit state on a later backup call.
        auto eraseDepartedExitHandles = [&](std::vector<int>& handles)
        {
            handles.erase(std::remove_if(handles.begin(), handles.end(),
                [](int handle)
                {
                    return !IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle);
                }), handles.end());
        };
        eraseDepartedExitHandles(g_backupArrivalImmediateExitHandles);
        eraseDepartedExitHandles(g_backupArrivalLeaveAnyCarHandles);

        // The scripted-task guard suppresses identical leave commands for
        // three seconds. Retry after that window, not every 1.2 seconds, and
        // escalate through three different native exit tasks.
        if (!g_backupNextExitTaskAtMs || now >= g_backupNextExitTaskAtMs)
        {
            bool needsImmediateExit = false;
            bool needsLeaveAnyCar = false;
            for (int handle : g_backupArrivalExitIssuedHandles)
            {
                if (!policeai::ShouldEscalateBackupVehicleExit(
                    true, IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle)))
                    continue;
                const bool immediateAlreadyIssued =
                    std::find(g_backupArrivalImmediateExitHandles.begin(),
                        g_backupArrivalImmediateExitHandles.end(), handle) !=
                    g_backupArrivalImmediateExitHandles.end();
                const auto nextStage = policeai::NextBackupExitTaskStage(
                    true, true, immediateAlreadyIssued);
                if (nextStage == policeai::BackupExitTaskStage::Immediate)
                {
                    g_backupArrivalImmediateExitHandles.push_back(handle);
                    needsImmediateExit = true;
                }
                else if (nextStage == policeai::BackupExitTaskStage::LeaveAnyCar)
                {
                    if (std::find(g_backupArrivalLeaveAnyCarHandles.begin(),
                        g_backupArrivalLeaveAnyCarHandles.end(), handle) ==
                        g_backupArrivalLeaveAnyCarHandles.end())
                        g_backupArrivalLeaveAnyCarHandles.push_back(handle);
                    needsLeaveAnyCar = true;
                }
            }
            g_backupArrivalExitIssuedHandles.clear();
            if (needsLeaveAnyCar)
                WriteLog("ERROR", "Vehicle-specific cruiser exit tasks failed. Escalating remaining seated officers to native TASK_LEAVE_ANY_CAR.");
            else if (needsImmediateExit)
                WriteLog("WARN", "Normal TASK_LEAVE_CAR did not clear every occupied seat. Escalating remaining seated officers to TASK_LEAVE_CAR_IMMEDIATELY.");
            g_backupNextExitTaskAtMs = now + 3200;
        }

        std::size_t issuedThisFrame = 0;
        constexpr std::size_t kMaxSimultaneousBackupExits = 8;
        for (int handle : g_backupOfficerHandles)
        {
            if (issuedThisFrame >= kMaxSimultaneousBackupExits)
                break;
            if (handle < 0 || !IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle))
                continue;
            // Do not eject officers already adopted into the player's ride.
            if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                (g_backupVehicleHandle == g_rideAlongVehicleHandle ||
                 std::find(g_rideAlongBoardedHandles.begin(), g_rideAlongBoardedHandles.end(), handle) != g_rideAlongBoardedHandles.end()))
                continue;
            if (std::find(g_backupArrivalExitIssuedHandles.begin(),
                g_backupArrivalExitIssuedHandles.end(), handle) != g_backupArrivalExitIssuedHandles.end())
                continue;
            const bool leaveAnyCar =
                std::find(g_backupArrivalLeaveAnyCarHandles.begin(),
                    g_backupArrivalLeaveAnyCarHandles.end(), handle) !=
                g_backupArrivalLeaveAnyCarHandles.end();
            const bool immediateExit = !leaveAnyCar &&
                std::find(g_backupArrivalImmediateExitHandles.begin(),
                    g_backupArrivalImmediateExitHandles.end(), handle) !=
                g_backupArrivalImmediateExitHandles.end();
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || !g_getPedRef ||
                !policeai::IsCurrentPedHandle(handle, g_getPedRef(officer)) ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;

            // Track the attempt even when the SCM task wrapper rejects it.
            // Otherwise a rejected first TASK_LEAVE_CAR is never escalated to
            // IMMEDIATELY / LEAVE_ANY_CAR and the officer can remain seated.
            const bool exitTaskAccepted =
                IssueGuardedOfficerExit(handle, g_backupVehicleHandle, now, immediateExit, leaveAnyCar);
            ++issuedThisFrame;
            g_backupArrivalExitIssuedHandles.push_back(handle);
            if (!exitTaskAccepted)
                WriteLog("WARN", "Backup arrival exit task was not accepted. Keeping officer in the staged retry queue. officer=%d vehicle=%d immediate=%d leave_any=%d.",
                    handle, g_backupVehicleHandle, immediateExit ? 1 : 0, leaveAnyCar ? 1 : 0);
            if (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                std::find(g_rideAlongExitIssuedHandles.begin(), g_rideAlongExitIssuedHandles.end(), handle) == g_rideAlongExitIssuedHandles.end())
            {
                g_rideAlongExitIssuedHandles.push_back(handle);
                g_rideAlongExitIssuedAtMs.push_back(now);
            }
        }
        if (issuedThisFrame > 0)
            WriteLog("INFO", "Backup arrival disembark batch issued. issued=%zu limit=%zu vehicle=%d next_retry_ms=%llu.",
                issuedThisFrame, kMaxSimultaneousBackupExits, g_backupVehicleHandle,
                (unsigned long long)g_backupNextExitTaskAtMs);
    }

    void OrderRideAlong(void* player)
    {
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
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
        for (int handle : localSquad)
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
        const int missionFriendlySeats = ReserveNearbyMissionFriendlySeats(
            vehicleHandle, player, reserved, maxPassengers);

        int ordered = 0;
        int exitOrdered = 0;
        int alreadySeated = 0;
        int convoyQueued = 0;
        for (int handle : localSquad)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || officer == player || ScriptCommand(0x0118).I(handle).Run())
                continue;

            // Once an officer has a reserved escort cruiser or seat, the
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

        WriteLog("INFO", "Ride-along request processed with native seat queries. player_vehicle=%d entry_tasks=%d exit_tasks=%d mission_friendly_seats=%d.",
            vehicleHandle, ordered, exitOrdered, missionFriendlySeats);
    }

    void SetMode(OfficerMode mode, int suspect = -1);
    void QueueConvoyOfficer(int handle);
    bool IsAssignedConvoyOfficer(int handle);
    std::vector<int> CollectProtectedPlayerHandles(void* player);

    void UpdateAutomaticRideAlong(void* player, uint64_t now)
    {
        if (g_backupTransportMode != BackupTransportMode::RideWithPlayer ||
            !player || !g_findPlayerVehicle || !g_getVehicleRef || !g_getPedRef)
            return;

        void* vehicle = g_findPlayerVehicle(-1, false);
        const int currentVehicleHandle = vehicle ? g_getVehicleRef(vehicle) : -1;
        const int playerHandle = g_getPedRef(player);
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
        const bool playerStillDrivingRideAlong =
            vehicle && currentVehicleHandle >= 0 && playerHandle >= 0 &&
            currentVehicleHandle == g_rideAlongVehicleHandle &&
            GetPedVehicleHandle(playerHandle) == currentVehicleHandle &&
            GetVehicleDriverHandle(currentVehicleHandle) == playerHandle;
        if (!playerStillDrivingRideAlong)
        {
            g_lastRideAlongOrderMs = 0;
            // Require two independent indications that the player has left
            // the tracked vehicle. This avoids ejection on a transient seat-query
            // mismatch without adding an artificial 1.5-second delay.
            const bool playerConfirmedExited = playerHandle >= 0 &&
                GetPedVehicleHandle(playerHandle) != g_rideAlongVehicleHandle &&
                (!vehicle || currentVehicleHandle != g_rideAlongVehicleHandle);
            if (!g_rideAlongPlayerExited && !playerConfirmedExited)
                return;
            if (!g_rideAlongPlayerExited && g_rideAlongVehicleHandle >= 0)
            {
                g_rideAlongPlayerExited = true;
                g_rideAlongNextExitTaskAtMs = now;
                g_rideAlongExitIssuedHandles.clear();
        g_rideAlongExitIssuedAtMs.clear();
                for (int handle : localSquad)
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
                std::size_t issuedThisFrame = 0;
                constexpr std::size_t kMaxSimultaneousRideAlongExits = 8;
                if (g_getVehicle && g_getVehicle(g_rideAlongVehicleHandle))
                {
                    for (int handle : g_rideAlongBoardedHandles)
                    {
                        if (issuedThisFrame >= kMaxSimultaneousRideAlongExits)
                            break;
                        if (GetPedVehicleHandle(handle) != g_rideAlongVehicleHandle)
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
                        if (!IssueGuardedOfficerExit(handle, g_rideAlongVehicleHandle, now))
                            continue;
                        g_rideAlongExitIssuedHandles.push_back(handle);
                        g_rideAlongExitIssuedAtMs.push_back(now);
                        ++issuedThisFrame;
                    }
                }
                g_rideAlongNextExitTaskAtMs = now;
                if (issuedThisFrame > 0)
                    WriteLog("INFO", "Ride-along disembark batch completed in one game tick. issued=%zu limit=%zu vehicle=%d.",
                        issuedThisFrame, kMaxSimultaneousRideAlongExits, g_rideAlongVehicleHandle);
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
        const int missionFriendlySeats = ReserveNearbyMissionFriendlySeats(
            vehicleHandle, player, reserved, maxPassengers);
        for (int seat : g_rideAlongPendingSeats)
            if (seat >= 0 && seat < maxPassengers)
                reserved[seat] = true;

        int ordered = 0;
        int exitOrdered = 0;
        int convoyQueued = 0;
        for (int handle : localSquad)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer || officer == player ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;

            // Escort crews are exclusively controlled by the convoy scheduler.
            // Do not treat their assigned cruiser as a previous ride-along car.
            if (IsAssignedConvoyOfficer(handle) ||
                std::find(g_convoyPendingOfficerHandles.begin(),
                    g_convoyPendingOfficerHandles.end(), handle) != g_convoyPendingOfficerHandles.end())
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

        if (ordered > 0 || exitOrdered > 0 || convoyQueued > 0 || missionFriendlySeats > 0)
            WriteLog("INFO", "Automatic ride-along native task update. vehicle=%d entry_tasks=%d exit_tasks=%d convoy_queued=%d mission_friendly_seats=%d.",
                vehicleHandle, ordered, exitOrdered, convoyQueued, missionFriendlySeats);
    }

    std::vector<int> GetSharedSquadOfficerHandles(int playerHandle);
    void ReconcileSharedOfficerSquads(void* localPlayer);
    void RecoverDistantSharedSquadOfficers(void* localPlayer, uint64_t now);


    // Assigned backup passengers use GTA's native TASK_DRIVE_BY (0713).
    // Only officers seated as passengers in their own protected player's
    // vehicle may fire. GTA's live acquaintance table selects hostile NPCs.
    void UpdatePassengerDriveBy(void* localPlayer, uint64_t now)
    {
        if (!g_enabled || !localPlayer || !g_getPed || !g_getPedRef)
            return;
        const int localPlayerHandle = g_getPedRef(localPlayer);
        if (localPlayerHandle < 0)
            return;

        const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(localPlayer);
        std::vector<int> activeOfficers;
        for (int playerHandle : protectedPlayers)
        {
            void* protectedPlayer = g_getPed(playerHandle);
            if (!protectedPlayer || !policeai::IsCurrentPedHandle(
                    playerHandle, g_getPedRef(protectedPlayer)))
                continue;

            const int vehicleHandle = GetPedVehicleHandle(playerHandle);
            // The protected player may occupy any seat. Backup officers remain
            // passengers and never take control of the vehicle.
            if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle))
                continue;

            int32_t speedBits = 0;
            ScriptCommand(0x02E3).I(vehicleHandle).Out(&speedBits).Run();
            float speed = 0.0f;
            std::memcpy(&speed, &speedBits, sizeof(speed));
            // Passenger drive-by is also valid while stopped or reversing.
            if (!std::isfinite(speed) || std::fabs(speed) > 200.0f)
                continue;

            // First accept GTA's confirmed attacker. On ARM64, also detect an
            // NPC whose verified native melee, gun, or gang-driveby task is
            // already targeting this player. This starts the response before
            // damage is applied, including against shooters in other vehicles.
            int targetHandle = FindNearestAttacker(protectedPlayer, 60.0f);
            if (targetHandle < 0)
                targetHandle = FindNearestTaskTargetingPed(protectedPlayer, 60.0f, {});
            if (targetHandle < 0)
                targetHandle = FindNearestRivalGangMember(protectedPlayer, 45.0f, {});
            if (targetHandle < 0)
                continue;
            // Never order a passenger to shoot someone seated in the same car.
            if (GetPedVehicleHandle(targetHandle) == vehicleHandle)
                continue;
            void* target = g_getPed(targetHandle);
            if (!target || !policeai::IsCurrentPedHandle(
                    targetHandle, g_getPedRef(target)))
                continue;

            const std::vector<int> squad = playerHandle == localPlayerHandle
                ? GetLocalPlayerSquad(localPlayer)
                : GetSharedSquadOfficerHandles(playerHandle);
            for (int officerHandle : squad)
            {
                void* officer = g_getPed(officerHandle);
                if (!officer || officer == protectedPlayer ||
                    !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
                    *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
                    ScriptCommand(0x0118).I(officerHandle).Run() ||
                    !policeai::ShouldIssuePassengerDriveByWithAssignedWeapon())
                    continue;

                const int officerVehicleHandle = GetPedVehicleHandle(officerHandle);
                const bool officerIsPassenger =
                    GetVehicleDriverHandle(vehicleHandle) != officerHandle;
                if (!policeai::ShouldStartPassengerDriveBy(
                        vehicleHandle >= 0,
                        officerVehicleHandle == vehicleHandle,
                        officerIsPassenger,
                        targetHandle >= 0))
                    continue;

                activeOfficers.push_back(officerHandle);
                auto state = std::find_if(g_passengerDriveByStates.begin(),
                    g_passengerDriveByStates.end(),
                    [officerHandle](const PassengerDriveByState& item)
                    {
                        return item.officerHandle == officerHandle;
                    });
                if (state == g_passengerDriveByStates.end())
                {
                    PassengerDriveByState newState;
                    newState.officerHandle = officerHandle;
                    newState.targetHandle = targetHandle;
                    ScriptCommand(0x0470).I(officerHandle).Out(&newState.originalWeapon).Run();
                    // Preserve the officer's current agency weapon. Passenger
                    // drive-by must not grant or select a Micro SMG.
                    g_passengerDriveByStates.push_back(newState);
                    state = g_passengerDriveByStates.end() - 1;
                    WriteLog("INFO", "Proactive passenger drive-by armed. officer=%d player=%d vehicle=%d target=%d original_weapon=%d.",
                        officerHandle, playerHandle, vehicleHandle, targetHandle,
                        newState.originalWeapon);
                }

                if (state->targetHandle != targetHandle ||
                    !state->lastOrderMs || now < state->lastOrderMs ||
                    now - state->lastOrderMs >= 3500)
                {
                    // 0713 TASK_DRIVE_BY, style 8 = AI_ALL_DIRN.
                    ScriptCommand(0x0713).I(officerHandle).I(targetHandle).I(-1)
                        .F(0.0f).F(0.0f).F(0.0f)
                        .F(90.0f).I(8).I(1).I(100).Run();
                    state->targetHandle = targetHandle;
                    state->lastOrderMs = now;
                    WriteLog("INFO", "Passenger drive-by task issued for a confirmed or actively targeting hostile. officer=%d player=%d vehicle=%d target=%d speed=%.2f.",
                        officerHandle, playerHandle, vehicleHandle, targetHandle, speed);
                }
            }
        }

        for (size_t i = g_passengerDriveByStates.size(); i-- > 0;)
        {
            PassengerDriveByState& state = g_passengerDriveByStates[i];
            if (std::find(activeOfficers.begin(), activeOfficers.end(),
                    state.officerHandle) != activeOfficers.end())
                continue;
            void* officer = g_getPed(state.officerHandle);
            if (officer)
            {
                const int occupiedVehicle = GetPedVehicleHandle(state.officerHandle);
                if (occupiedVehicle >= 0 &&
                    GetVehicleDriverHandle(occupiedVehicle) != state.officerHandle)
                    ScriptCommand(0x0687).I(state.officerHandle).Run();
            }
            g_passengerDriveByStates.erase(g_passengerDriveByStates.begin() + i);
        }
    }

    void UpdateSharedPlayerRideAlong(void* localPlayer, uint64_t now)
    {
        if (!localPlayer || !g_getPed || !g_getPedRef)
            return;

        const int localPlayerHandle = g_getPedRef(localPlayer);
        if (localPlayerHandle < 0)
            return;

        const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(localPlayer);
        const bool sharedFollowMode =
            g_mode == OfficerMode::Follow || g_mode == OfficerMode::Guard ||
            g_mode == OfficerMode::Protect;
        std::vector<int> activeRemotePlayers;
        for (int playerHandle : protectedPlayers)
        {
            if (!sharedFollowMode || playerHandle < 0 || playerHandle == localPlayerHandle)
                continue;
            if (g_mode == OfficerMode::Protect)
            {
                const auto threatAssignment = std::find_if(
                    g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                    [playerHandle](const SharedProtectionAssignment& assignment)
                    {
                        return assignment.playerHandle == playerHandle;
                    });
                // Squads with an active hostile stay on foot to defend their
                // assigned player. Other remote-player squads may still ride.
                if (threatAssignment == g_sharedProtectionAssignments.end() ||
                    threatAssignment->suspectHandle >= 0)
                    continue;
            }

            std::vector<int> assignedOfficers = GetSharedSquadOfficerHandles(playerHandle);
            assignedOfficers.erase(std::remove_if(assignedOfficers.begin(), assignedOfficers.end(),
                [&](int officerHandle)
                {
                    return IsDispatchCrewEnRoute(officerHandle) ||
                        (g_convoyModeActive && (IsAssignedConvoyOfficer(officerHandle) ||
                        (g_convoyPlayerInVehicle && std::find(g_convoyPendingOfficerHandles.begin(),
                            g_convoyPendingOfficerHandles.end(), officerHandle) != g_convoyPendingOfficerHandles.end())));
                }), assignedOfficers.end());
            if (assignedOfficers.empty())
                continue;

            activeRemotePlayers.push_back(playerHandle);
            auto stateIt = std::find_if(g_sharedPlayerRideAlongStates.begin(),
                g_sharedPlayerRideAlongStates.end(),
                [playerHandle](const SharedPlayerRideAlongState& state)
                {
                    return state.playerHandle == playerHandle;
                });
            if (stateIt == g_sharedPlayerRideAlongStates.end())
            {
                SharedPlayerRideAlongState state;
                state.playerHandle = playerHandle;
                state.assignedOfficerHandles = assignedOfficers;
                g_sharedPlayerRideAlongStates.push_back(state);
            }
        }

        for (size_t stateIndex = 0; stateIndex < g_sharedPlayerRideAlongStates.size();)
        {
            SharedPlayerRideAlongState& state = g_sharedPlayerRideAlongStates[stateIndex];
            const bool playerStillProtected =
                std::find(activeRemotePlayers.begin(), activeRemotePlayers.end(), state.playerHandle) != activeRemotePlayers.end();
            void* protectedPed = playerStillProtected ? g_getPed(state.playerHandle) : nullptr;
            const bool playerHandleValid = protectedPed && g_getPedRef &&
                policeai::IsCurrentPedHandle(state.playerHandle, g_getPedRef(protectedPed));

            std::vector<int> currentAssignedOfficers;
            if (playerHandleValid)
            {
                currentAssignedOfficers = GetSharedSquadOfficerHandles(state.playerHandle);
                currentAssignedOfficers.erase(std::remove_if(currentAssignedOfficers.begin(), currentAssignedOfficers.end(),
                    [&](int officerHandle)
                    {
                        return IsDispatchCrewEnRoute(officerHandle) ||
                            (g_convoyModeActive && (IsAssignedConvoyOfficer(officerHandle) ||
                            (g_convoyPlayerInVehicle && std::find(g_convoyPendingOfficerHandles.begin(),
                                g_convoyPendingOfficerHandles.end(), officerHandle) != g_convoyPendingOfficerHandles.end())));
                    }), currentAssignedOfficers.end());
            }

            if (!playerHandleValid)
                state.disembarking = state.vehicleHandle >= 0;
            else if (currentAssignedOfficers != state.assignedOfficerHandles)
            {
                if (state.vehicleHandle >= 0)
                    state.disembarking = true;
                else
                    state.assignedOfficerHandles = currentAssignedOfficers;
            }

            int targetVehicleHandle = -1;
            if (playerHandleValid)
            {
                const int occupiedVehicle = GetPedVehicleHandle(state.playerHandle);
                if (occupiedVehicle >= 0 && GetVehicleDriverHandle(occupiedVehicle) == state.playerHandle)
                    targetVehicleHandle = occupiedVehicle;
            }
            const bool hasPassengerSeats = targetVehicleHandle >= 0 &&
                GetVehiclePassengerCapacity(targetVehicleHandle) > 0;
            if (!policeai::ShouldBoardSharedPlayerVehicle(
                playerHandleValid, targetVehicleHandle >= 0, hasPassengerSeats))
                targetVehicleHandle = -1;

            // Keep the squad seated if the remote player is still in the
            // tracked vehicle, even as a passenger. Once their live ped handle
            // confirms they have left it, disembark immediately.
            if (state.vehicleHandle >= 0 && targetVehicleHandle < 0 && playerHandleValid)
            {
                const int occupiedVehicleHandle = GetPedVehicleHandle(state.playerHandle);
                if (occupiedVehicleHandle == state.vehicleHandle)
                    targetVehicleHandle = state.vehicleHandle;
                else
                    state.notDrivingSinceMs = 0;
            }
            else if (targetVehicleHandle >= 0)
                state.notDrivingSinceMs = 0;

            if (state.vehicleHandle >= 0 && targetVehicleHandle != state.vehicleHandle)
                state.disembarking = true;
            if (state.vehicleHandle < 0 && targetVehicleHandle >= 0 && !state.disembarking)
            {
                state.vehicleHandle = targetVehicleHandle;
                state.lastOrderMs = 0;
                WriteLog("INFO", "Shared protection passenger transport started. player=%d vehicle=%d.",
                    state.playerHandle, state.vehicleHandle);
            }

            // Monitor native entry tasks. A late entrant is tracked so an exit
            // order can still be issued if the protected player leaves first.
            for (size_t i = state.pendingHandles.size(); i-- > 0;)
            {
                const int officerHandle = state.pendingHandles[i];
                void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
                const bool seated = officer && GetPedVehicleHandle(officerHandle) == state.vehicleHandle;
                const bool expired = policeai::HasTimedOut(
                    now, state.pendingSinceMs[i], policeai::kRideAlongMonitorTimeoutMs);
                if (seated || !officer || expired)
                {
                    state.pendingHandles.erase(state.pendingHandles.begin() + i);
                    state.pendingSeats.erase(state.pendingSeats.begin() + i);
                    state.pendingSinceMs.erase(state.pendingSinceMs.begin() + i);
                }
            }

            if (state.disembarking && state.vehicleHandle >= 0)
            {
                std::size_t issuedThisFrame = 0;
                constexpr std::size_t kMaxSimultaneousSharedExits = 8;
                if (g_getVehicle && g_getVehicle(state.vehicleHandle))
                {
                    for (int officerHandle : state.trackedOfficerHandles)
                    {
                        if (issuedThisFrame >= kMaxSimultaneousSharedExits)
                            break;
                        if (GetPedVehicleHandle(officerHandle) != state.vehicleHandle)
                            continue;

                        auto exitIt = std::find(state.exitIssuedHandles.begin(),
                            state.exitIssuedHandles.end(), officerHandle);
                        bool issueExit = exitIt == state.exitIssuedHandles.end();
                        size_t exitIndex = 0;
                        if (exitIt != state.exitIssuedHandles.end())
                        {
                            exitIndex = (size_t)(exitIt - state.exitIssuedHandles.begin());
                            const bool stalePreviousVehicleExit =
                                exitIndex < state.exitReservedSeats.size() &&
                                state.exitReservedSeats[exitIndex] >= 0;
                            if (stalePreviousVehicleExit)
                            {
                                state.exitIssuedHandles.erase(exitIt);
                                if (exitIndex < state.exitIssuedAtMs.size())
                                    state.exitIssuedAtMs.erase(state.exitIssuedAtMs.begin() + exitIndex);
                                if (exitIndex < state.exitReservedSeats.size())
                                    state.exitReservedSeats.erase(state.exitReservedSeats.begin() + exitIndex);
                                exitIt = state.exitIssuedHandles.end();
                                issueExit = true;
                            }
                            else
                                issueExit = exitIndex >= state.exitIssuedAtMs.size() ||
                                    policeai::HasTimedOut(now, state.exitIssuedAtMs[exitIndex], 2600);
                        }
                        if (!issueExit || !IssueGuardedOfficerExit(officerHandle, state.vehicleHandle, now))
                            continue;
                        if (exitIt == state.exitIssuedHandles.end())
                        {
                            state.exitIssuedHandles.push_back(officerHandle);
                            state.exitIssuedAtMs.push_back(now);
                            state.exitReservedSeats.push_back(-1);
                        }
                        else
                            state.exitIssuedAtMs[exitIndex] = now;
                        ++issuedThisFrame;
                    }
                }
                if (issuedThisFrame > 0)
                    WriteLog("INFO", "Remote-player squad disembark batch completed in one game tick. player=%d issued=%zu limit=%zu vehicle=%d.",
                        state.playerHandle, issuedThisFrame, kMaxSimultaneousSharedExits, state.vehicleHandle);

                bool allOut = state.pendingHandles.empty();
                for (int officerHandle : state.trackedOfficerHandles)
                {
                    void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
                    if (officer && !ScriptCommand(0x0118).I(officerHandle).Run() &&
                        GetPedVehicleHandle(officerHandle) == state.vehicleHandle)
                    {
                        allOut = false;
                        break;
                    }
                }
                if (allOut)
                {
                    WriteLog("INFO", "Shared protection passenger disembarkation complete. player=%d vehicle=%d.",
                        state.playerHandle, state.vehicleHandle);
                    state.vehicleHandle = -1;
                    state.disembarking = false;
                    state.lastOrderMs = 0;
                    state.notDrivingSinceMs = 0;
                    state.trackedOfficerHandles.clear();
                    state.pendingHandles.clear();
                    state.pendingSeats.clear();
                    state.pendingSinceMs.clear();
                    state.attemptedHandles.clear();
                    state.exitIssuedHandles.clear();
                    state.exitIssuedAtMs.clear();
                    state.exitReservedSeats.clear();
                    if (playerHandleValid)
                        state.assignedOfficerHandles = currentAssignedOfficers;
                }
                ++stateIndex;
                continue;
            }

            if (state.vehicleHandle < 0 || state.disembarking ||
                !playerHandleValid || targetVehicleHandle != state.vehicleHandle ||
                now < state.lastOrderMs || now - state.lastOrderMs < 900)
            {
                ++stateIndex;
                continue;
            }
            state.lastOrderMs = now;

            const int passengerCapacity = std::min(GetVehiclePassengerCapacity(state.vehicleHandle), 8);
            if (passengerCapacity <= 0)
            {
                ++stateIndex;
                continue;
            }

            bool reserved[8] = {};
            for (int seat = 0; seat < passengerCapacity; ++seat)
                reserved[seat] = !IsVehiclePassengerSeatFree(state.vehicleHandle, seat);
            for (int seat : state.pendingSeats)
                if (seat >= 0 && seat < passengerCapacity)
                    reserved[seat] = true;

            // Reserve seats for officers already ordered out of another
            // vehicle. This prevents a second on-foot officer from receiving
            // the same passenger seat while the first officer is disembarking.
            for (size_t i = 0; i < state.exitIssuedHandles.size(); ++i)
            {
                void* exitingOfficer = g_getPed ? g_getPed(state.exitIssuedHandles[i]) : nullptr;
                const int occupiedVehicle = exitingOfficer ? GetPedVehicleHandle(state.exitIssuedHandles[i]) : -1;
                const int reservedSeat = i < state.exitReservedSeats.size()
                    ? state.exitReservedSeats[i] : -1;
                if (exitingOfficer && occupiedVehicle >= 0 &&
                    occupiedVehicle != state.vehicleHandle &&
                    reservedSeat >= 0 && reservedSeat < passengerCapacity)
                    reserved[reservedSeat] = true;
            }

            const int missionFriendlySeats = ReserveNearbyMissionFriendlySeats(
                state.vehicleHandle, protectedPed, reserved, passengerCapacity);
            int availablePassengerSeats = 0;
            for (int seat = 0; seat < passengerCapacity; ++seat)
                if (!reserved[seat])
                    ++availablePassengerSeats;
            if (missionFriendlySeats > 0)
                WriteLog("INFO", "Reserved passenger capacity for story allies in remote player's vehicle. player=%d vehicle=%d seats=%d.",
                    state.playerHandle, state.vehicleHandle, missionFriendlySeats);

            for (int officerHandle : state.assignedOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
                if (!officer || officer == protectedPed ||
                    *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                    continue;

                const int occupiedVehicle = GetPedVehicleHandle(officerHandle);
                if (occupiedVehicle == state.vehicleHandle)
                {
                    const auto completedExit = std::find(state.exitIssuedHandles.begin(),
                        state.exitIssuedHandles.end(), officerHandle);
                    if (completedExit != state.exitIssuedHandles.end())
                    {
                        const size_t completedIndex = (size_t)(completedExit - state.exitIssuedHandles.begin());
                        state.exitIssuedHandles.erase(completedExit);
                        if (completedIndex < state.exitIssuedAtMs.size())
                            state.exitIssuedAtMs.erase(state.exitIssuedAtMs.begin() + completedIndex);
                        if (completedIndex < state.exitReservedSeats.size())
                            state.exitReservedSeats.erase(state.exitReservedSeats.begin() + completedIndex);
                    }
                    if (std::find(state.trackedOfficerHandles.begin(),
                        state.trackedOfficerHandles.end(), officerHandle) == state.trackedOfficerHandles.end())
                        state.trackedOfficerHandles.push_back(officerHandle);
                    g_followFootstepsIssuedHandles.erase(
                        std::remove(g_followFootstepsIssuedHandles.begin(), g_followFootstepsIssuedHandles.end(), officerHandle),
                        g_followFootstepsIssuedHandles.end());
                    ForgetFollowMovementState(officerHandle);
                    g_guardAnimated.erase(
                        std::remove(g_guardAnimated.begin(), g_guardAnimated.end(), officerHandle),
                        g_guardAnimated.end());
                    continue;
                }

                if (std::find(state.pendingHandles.begin(), state.pendingHandles.end(), officerHandle) != state.pendingHandles.end() ||
                    std::find(state.attemptedHandles.begin(), state.attemptedHandles.end(), officerHandle) != state.attemptedHandles.end())
                    continue;

                if (occupiedVehicle >= 0)
                {
                    auto exitIt = std::find(state.exitIssuedHandles.begin(),
                        state.exitIssuedHandles.end(), officerHandle);
                    if (exitIt != state.exitIssuedHandles.end())
                    {
                        const size_t exitIndex = (size_t)(exitIt - state.exitIssuedHandles.begin());
                        if (exitIndex >= state.exitIssuedAtMs.size() ||
                            policeai::HasTimedOut(now, state.exitIssuedAtMs[exitIndex], 2600))
                        {
                            ScriptCommand(0x0633).I(officerHandle).Run();
                            if (exitIndex < state.exitIssuedAtMs.size())
                                state.exitIssuedAtMs[exitIndex] = now;
                            WriteLog("INFO", "Retrying shared protection officer exit from previous vehicle. officer=%d player=%d previous_vehicle=%d target_vehicle=%d.",
                                officerHandle, state.playerHandle, occupiedVehicle, state.vehicleHandle);
                        }
                        if (std::find(state.trackedOfficerHandles.begin(),
                            state.trackedOfficerHandles.end(), officerHandle) == state.trackedOfficerHandles.end())
                            state.trackedOfficerHandles.push_back(officerHandle);
                        continue;
                    }
                    if (availablePassengerSeats <= 0)
                        continue;

                    int exitReservedSeat = -1;
                    for (int seat = 0; seat < passengerCapacity; ++seat)
                    {
                        if (!reserved[seat] && IsVehiclePassengerSeatFree(state.vehicleHandle, seat))
                        {
                            exitReservedSeat = seat;
                            reserved[seat] = true;
                            break;
                        }
                    }
                    if (exitReservedSeat < 0)
                        continue;
                    ScriptCommand(0x0633).I(officerHandle).Run();
                    state.exitIssuedHandles.push_back(officerHandle);
                    state.exitIssuedAtMs.push_back(now);
                    state.exitReservedSeats.push_back(exitReservedSeat);
                    --availablePassengerSeats;
                    if (std::find(state.trackedOfficerHandles.begin(),
                        state.trackedOfficerHandles.end(), officerHandle) == state.trackedOfficerHandles.end())
                        state.trackedOfficerHandles.push_back(officerHandle);
                    continue;
                }

                const auto staleExit = std::find(state.exitIssuedHandles.begin(),
                    state.exitIssuedHandles.end(), officerHandle);
                if (staleExit != state.exitIssuedHandles.end())
                {
                    const size_t staleIndex = (size_t)(staleExit - state.exitIssuedHandles.begin());
                    state.exitIssuedHandles.erase(staleExit);
                    if (staleIndex < state.exitIssuedAtMs.size())
                        state.exitIssuedAtMs.erase(state.exitIssuedAtMs.begin() + staleIndex);
                    if (staleIndex < state.exitReservedSeats.size())
                    {
                        const int releasedSeat = state.exitReservedSeats[staleIndex];
                        state.exitReservedSeats.erase(state.exitReservedSeats.begin() + staleIndex);
                    }
                }
                for (size_t seat = 0; seat < (size_t)passengerCapacity; ++seat)
                {
                    if (reserved[seat] || !IsVehiclePassengerSeatFree(state.vehicleHandle, (int)seat))
                        continue;

                    const uint64_t issuedAt = now;
                    ScriptCommand(0x05CA).I(officerHandle).I(state.vehicleHandle)
                        .I(policeai::kRideAlongTaskTimeoutMs).I((int)seat).Run();
                    reserved[seat] = true;
                    --availablePassengerSeats;
                    state.pendingHandles.push_back(officerHandle);
                    state.pendingSeats.push_back((int)seat);
                    state.pendingSinceMs.push_back(issuedAt);
                    state.attemptedHandles.push_back(officerHandle);
                    if (std::find(state.trackedOfficerHandles.begin(),
                        state.trackedOfficerHandles.end(), officerHandle) == state.trackedOfficerHandles.end())
                        state.trackedOfficerHandles.push_back(officerHandle);
                    g_followFootstepsIssuedHandles.erase(
                        std::remove(g_followFootstepsIssuedHandles.begin(), g_followFootstepsIssuedHandles.end(), officerHandle),
                        g_followFootstepsIssuedHandles.end());
                    ForgetFollowMovementState(officerHandle);
                    g_guardAnimated.erase(
                        std::remove(g_guardAnimated.begin(), g_guardAnimated.end(), officerHandle),
                        g_guardAnimated.end());
                    WriteLog("INFO", "Shared protection passenger entry issued. officer=%d player=%d vehicle=%d seat=%d.",
                        officerHandle, state.playerHandle, state.vehicleHandle, (int)seat);
                    break;
                }
            }

            ++stateIndex;
        }

        // States for players who disconnected, streamed out, or lost their
        // assigned squad are removed only after every tracked rider is out.
        g_sharedPlayerRideAlongStates.erase(
            std::remove_if(g_sharedPlayerRideAlongStates.begin(), g_sharedPlayerRideAlongStates.end(),
                [&](const SharedPlayerRideAlongState& state)
                {
                    const bool stillActive = std::find(activeRemotePlayers.begin(),
                        activeRemotePlayers.end(), state.playerHandle) != activeRemotePlayers.end();
                    return !stillActive && state.vehicleHandle < 0 &&
                        state.trackedOfficerHandles.empty() && state.pendingHandles.empty();
                }),
            g_sharedPlayerRideAlongStates.end());
    }

    void OrderOfficersExitVehicles(void* player)
    {
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
        int ordered = 0;
        for (int handle : localSquad)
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


    bool HasPedestrianInResponsePath(int vehicleHandle, int driverHandle)
    {
        if (vehicleHandle < 0 || driverHandle < 0 || !g_getPed || !g_getPedRef ||
            !g_pedPoolSlotAddress || !g_getVehicle)
            return false;
        void* driver = g_getPed(driverHandle);
        if (!driver || !g_getVehicle(vehicleHandle))
            return false;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return false;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return false;

        Vec3 vehiclePosition{};
        ScriptCommand(0x00AA).I(vehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z)).Run();
        float headingDegrees = 0.0f;
        ScriptCommand(0x0174).I(vehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&headingDegrees)).Run();
        const float heading = headingDegrees * 0.0174532925f;
        const float forwardX = -std::sin(heading);
        const float forwardY = std::cos(heading);
        const int8_t area = *(int8_t*)((uint8_t*)driver + kPedArea);

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int handle = (i << 8) | (uint8_t)map[i];
            if (handle == driverHandle || IsOfficerHandle(handle))
                continue;
            void* ped = g_getPed(handle);
            if (!ped || !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f || IsInVehicle(ped) ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != area)
                continue;
            const Vec3 pedPosition = PedPosition(ped);
            const float dx = pedPosition.x - vehiclePosition.x;
            const float dy = pedPosition.y - vehiclePosition.y;
            const float ahead = dx * forwardX + dy * forwardY;
            const float lateral = dx * forwardY - dy * forwardX;
            if (policeai::IsPedestrianInResponsePath(ahead, lateral))
                return true;
        }
        return false;
    }

    float GetNearestVehicleInResponsePath(int vehicleHandle, int driverHandle,
        float* leaderSpeed = nullptr)
    {
        if (leaderSpeed)
            *leaderSpeed = 0.0f;
        if (vehicleHandle < 0 || driverHandle < 0 || !g_getVehicle || !g_vehiclePoolSlotAddress)
            return -1.0f;
        void* driver = g_getPed ? g_getPed(driverHandle) : nullptr;
        if (!driver || !g_getVehicle(vehicleHandle))
            return -1.0f;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
            return -1.0f;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Vehicle))
            return -1.0f;

        Vec3 vehiclePosition{};
        ScriptCommand(0x00AA).I(vehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z)).Run();
        float headingDegrees = 0.0f;
        ScriptCommand(0x0174).I(vehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&headingDegrees)).Run();
        const float heading = headingDegrees * 0.0174532925f;
        const float forwardX = -std::sin(heading);
        const float forwardY = std::cos(heading);
        float nearestAhead = -1.0f;
        int nearestHandle = -1;

        for (int i = 0; i < size; ++i)
        {
            if (map[i] < 0)
                continue;
            const int candidateHandle = (i << 8) | (uint8_t)map[i];
            if (candidateHandle == vehicleHandle)
                continue;
            void* candidate = g_getVehicle(candidateHandle);
            if (!candidate)
                continue;
            Vec3 candidatePosition{};
            ScriptCommand(0x00AA).I(candidateHandle)
                .Out(reinterpret_cast<int32_t*>(&candidatePosition.x))
                .Out(reinterpret_cast<int32_t*>(&candidatePosition.y))
                .Out(reinterpret_cast<int32_t*>(&candidatePosition.z)).Run();
            const float dx = candidatePosition.x - vehiclePosition.x;
            const float dy = candidatePosition.y - vehiclePosition.y;
            const float ahead = dx * forwardX + dy * forwardY;
            const float lateral = dx * forwardY - dy * forwardX;
            if (candidatePosition.z - vehiclePosition.z > 4.0f ||
                vehiclePosition.z - candidatePosition.z > 4.0f ||
                ahead <= 0.0f || ahead > 26.0f ||
                std::fabs(lateral) > policeai::kVehicleCorridorHalfWidth)
                continue;
            if (nearestAhead < 0.0f || ahead < nearestAhead)
            {
                nearestAhead = ahead;
                nearestHandle = candidateHandle;
            }
        }
        if (leaderSpeed && nearestHandle >= 0)
        {
            float otherDegrees = 0.0f;
            ScriptCommand(0x0174).I(nearestHandle)
                .Out(reinterpret_cast<int32_t*>(&otherDegrees)).Run();
            if (std::cos((otherDegrees - headingDegrees) * 0.0174532925f) > 0.7f)
                ScriptCommand(0x02E3).I(nearestHandle)
                    .Out(reinterpret_cast<int32_t*>(leaderSpeed)).Run(); // GET_CAR_SPEED
        }
        return nearestAhead;
    }

    // Adjust a cruise speed for traffic flow, long blockages and sharp turns.
    float SmartDriveSpeed(int vehicleHandle, const Vec3& position, const Vec3& target,
        float speed, float wantedSpeed, float leaderSpeed, bool mayCreep,
        uint64_t& blockedSinceMs, uint64_t now)
    {
        if (leaderSpeed > 1.0f)
            speed = std::min(wantedSpeed, policeai::TrafficFlowSpeed(speed, leaderSpeed));
        const bool blocked = mayCreep && leaderSpeed <= 1.0f && speed < 1.0f && wantedSpeed > 1.0f;
        if (!blocked && !(blockedSinceMs && mayCreep && speed < wantedSpeed))
            blockedSinceMs = 0;
        else if (!blockedSinceMs || now < blockedSinceMs)
            blockedSinceMs = now;
        if (blockedSinceMs)
            speed = policeai::CreepPastSpeed(speed, now - blockedSinceMs);

        float degrees = 0.0f;
        ScriptCommand(0x0174).I(vehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&degrees)).Run();
        const float dx = target.x - position.x, dy = target.y - position.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance < 0.1f)
            return speed;
        const float dot = (-std::sin(degrees * 0.0174532925f) * dx +
            std::cos(degrees * 0.0174532925f) * dy) / distance;
        const float angle = std::acos(std::max(-1.0f, std::min(1.0f, dot))) * 57.2957795f;
        return policeai::CornerSpeed(speed, angle, distance);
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

    // Project managed escort and parking destinations onto GTA's actual
    // car-path network. A formation offset is not necessarily a drivable point.
    bool FindSafeVehicleRoadTarget(const Vec3& desiredTarget, Vec3& roadTarget,
        float* roadHeading = nullptr)
    {
        Vec3 candidate{};
        float heading = 0.0f;
        if (!FindClosestBackupRoadNode(desiredTarget, candidate, heading,
                policeai::kConvoyRoadTargetMaxHeightDifference))
            return false;
        if (!policeai::IsUsableConvoyRoadTarget(
                DistanceSquared(desiredTarget, candidate),
                std::fabs(candidate.z - desiredTarget.z)))
            return false;
        roadTarget = candidate;
        if (roadHeading)
            *roadHeading = heading;
        return true;
    }

    // Search a wider area around the moving player for a usable road node.
    // This is the fallback when the player is on a different street, has
    // turned around, or is following a road that is not close to the convoy's
    // original formation slot. The native car task still calculates the
    // connected route from the cruiser's current road network.
    bool FindFlexibleBackupRoadTarget(const Vec3& vehiclePosition,
        const Vec3& playerPosition, Vec3& routeNode)
    {
        const float radii[] = {0.0f, 8.0f, 16.0f, 24.0f, 32.0f, 44.0f, 56.0f};
        constexpr int kDirectionCount = 16;
        constexpr float kMaximumPlayerOffset = policeai::kFlexibleEscortRoadTargetMaxPlayerOffset;
        float bestScore = std::numeric_limits<float>::max();
        bool found = false;
        for (float radius : radii)
        {
            for (int direction = 0; direction < (radius == 0.0f ? 1 : kDirectionCount); ++direction)
            {
                const float angle = 6.2831853f * static_cast<float>(direction) /
                    static_cast<float>(kDirectionCount);
                const Vec3 probe{
                    playerPosition.x + std::cos(angle) * radius,
                    playerPosition.y + std::sin(angle) * radius,
                    playerPosition.z
                };
                Vec3 candidate{};
                float heading = 0.0f;
                if (!FindClosestBackupRoadNode(probe, candidate, heading, 14.0f))
                    continue;
                const float playerDistanceSquared = DistanceSquared(candidate, playerPosition);
                if (playerDistanceSquared > kMaximumPlayerOffset * kMaximumPlayerOffset)
                    continue;
                const float vehicleDistance = std::sqrt(DistanceSquared(candidate, vehiclePosition));
                const float playerDistance = std::sqrt(playerDistanceSquared);
                const float score = vehicleDistance + playerDistance * 0.8f;
                if (score < bestScore)
                {
                    bestScore = score;
                    routeNode = candidate;
                    found = true;
                }
            }
        }
        return found;
    }

    bool FindAlternateConvoyRoadNode(const Vec3& vehiclePosition,
        const Vec3& playerPosition, const Vec3& currentNode,
        Vec3& alternateNode, float& alternateHeading)
    {
        const float radii[] = {8.0f, 16.0f, 24.0f, 32.0f, 44.0f, 56.0f, 68.0f, 80.0f};
        constexpr int kDirectionCount = 16;
        constexpr float kMaximumPlayerOffset = policeai::kFlexibleEscortAlternateMaxPlayerOffset;
        float bestScore = std::numeric_limits<float>::max();
        bool found = false;
        for (float radius : radii)
        {
            for (int direction = 0; direction < kDirectionCount; ++direction)
            {
                const float angle = 6.2831853f * static_cast<float>(direction) /
                    static_cast<float>(kDirectionCount);
                const Vec3 probe{
                    playerPosition.x + std::cos(angle) * radius,
                    playerPosition.y + std::sin(angle) * radius,
                    playerPosition.z
                };
                Vec3 candidate{};
                float heading = 0.0f;
                if (!FindClosestBackupRoadNode(probe, candidate, heading, 16.0f))
                    continue;
                const float playerDistanceSquared = DistanceSquared(candidate, playerPosition);
                if (playerDistanceSquared > kMaximumPlayerOffset * kMaximumPlayerOffset ||
                    DistanceSquared(candidate, currentNode) < 8.0f * 8.0f)
                    continue;
                const float vehicleDistance = std::sqrt(DistanceSquared(candidate, vehiclePosition));
                const float playerDistance = std::sqrt(playerDistanceSquared);
                const float score = vehicleDistance + playerDistance * 0.75f;
                if (score < bestScore)
                {
                    bestScore = score;
                    alternateNode = candidate;
                    alternateHeading = heading;
                    found = true;
                }
            }
        }
        return found;
    }

    // If the nearest destination node is unreachable from the current road,
    // probe nearby road nodes around the player's position and choose a
    // different approach node. The car task still uses GTA's native road
    // network for the actual route between nodes.
    bool FindAlternateBackupRoadNode(const Vec3& vehiclePosition,
        const Vec3& playerPosition, const Vec3& currentNode,
        Vec3& alternateNode, float& alternateHeading)
    {
        const float radii[] = {8.0f, 14.0f, 20.0f, 26.0f, 32.0f};
        constexpr int kDirectionCount = 16;
        float bestScore = std::numeric_limits<float>::max();
        bool found = false;
        for (float radius : radii)
        {
            for (int direction = 0; direction < kDirectionCount; ++direction)
            {
                const float angle = 6.2831853f * static_cast<float>(direction) /
                    static_cast<float>(kDirectionCount);
                const Vec3 probe{
                    playerPosition.x + std::cos(angle) * radius,
                    playerPosition.y + std::sin(angle) * radius,
                    playerPosition.z
                };
                Vec3 candidate{};
                float heading = 0.0f;
                if (!FindClosestBackupRoadNode(probe, candidate, heading, 14.0f))
                    continue;
                const float playerDistanceSquared = DistanceSquared(candidate, playerPosition);
                if (!policeai::IsUsableAlternateResponseNode(
                        playerDistanceSquared, DistanceSquared(candidate, currentNode)))
                    continue;
                const float vehicleDistance = std::sqrt(DistanceSquared(candidate, vehiclePosition));
                const float playerDistance = std::sqrt(playerDistanceSquared);
                // Favor an approach node the current cruiser can reach without
                // selecting a node excessively far from the player's position.
                const float score = vehicleDistance + playerDistance * 0.65f;
                if (score < bestScore)
                {
                    bestScore = score;
                    alternateNode = candidate;
                    alternateHeading = heading;
                    found = true;
                }
            }
        }
        return found;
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
        g_airSupportVehicleMissingSinceMs = 0;
        g_airSupportLastKnownPosition = {};
        g_airSupportLastKnownPositionValid = false;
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
        g_airSupportLastFollowPlayerPosition = {};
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

        // Keep GTA's native HELI_FOLLOW_ENTITY task so the pilot follows the
        // live player entity rather than chasing stale coordinates. Use a wider
        // orbit when the player is driving to avoid crowding roads and rooftops.
        const int playerVehicleHandle = GetPedVehicleHandle(playerHandle);
        const float followRadius = policeai::SelectAirSupportFollowRadius(playerVehicleHandle >= 0);
        const Vec3 playerPosition = PedPosition(player);
        const bool followCondition = ScriptCommand(0x0726)
            .I(g_airSupportVehicleHandle)
            .I(playerHandle)
            .I(playerVehicleHandle)
            .F(followRadius).Run();
        const bool maxSpeed = ScriptCommand(0x00AD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();
        const bool pathSpeed = ScriptCommand(0x06FD)
            .I(g_airSupportVehicleHandle).F(300.0f).Run();

        g_airSupportFollowingPlayer = true;
        g_airSupportTargetHandle = playerHandle;
        g_airSupportTargetVehicleHandle = playerVehicleHandle;
        g_airSupportLastOrderMs = now;
        g_airSupportLastFollowPlayerPosition = playerPosition;
        WriteLog("INFO", "Maverick native HELI_FOLLOW_ENTITY order. vehicle=%d player=%d player_vehicle=%d radius=%.1f follow_condition=%d max_speed_condition=%d path_speed_condition=%d.",
            g_airSupportVehicleHandle, playerHandle, playerVehicleHandle, followRadius,
            followCondition ? 1 : 0, maxSpeed ? 1 : 0, pathSpeed ? 1 : 0);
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
        ScriptCommand(0x00AA).I(g_airSupportVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.x))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.y))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.z)).Run(); // sets no condition flag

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
            helicopterPosition.x + awayX * policeai::kAirSupportDepartureWaypointDistance,
            helicopterPosition.y + awayY * policeai::kAirSupportDepartureWaypointDistance,
            helicopterPosition.z + policeai::kAirSupportDepartureAltitudeGain
        };
        const bool heliGoto = ScriptCommand(0x04A2)
            .I(g_airSupportVehicleHandle)
            .F(g_airSupportLeaveTarget.x)
            .F(g_airSupportLeaveTarget.y)
            .F(g_airSupportLeaveTarget.z)
            .F(130.0f).F(180.0f).Run();
        const bool maxSpeed = ScriptCommand(0x00AD)
            .I(g_airSupportVehicleHandle).F(120.0f).Run();
        const bool pathSpeed = ScriptCommand(0x06FD)
            .I(g_airSupportVehicleHandle).F(120.0f).Run();
        g_airSupportTargetHandle = -1;
        g_airSupportTargetVehicleHandle = -1;
        g_airSupportFollowingPlayer = false;
        g_airSupportLeaving = true;
        g_airSupportLeaveStartedMs = now;
        g_airSupportLastPositionLogMs = 0;
        g_airSupportLastDepartureOrderMs = now;
        WriteLog("INFO", "Maverick dismissal assigned a horizontal departure waypoint from its live position. vehicle=%d start=(%.1f,%.1f,%.1f) player=(%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f) heli_goto_condition=%d max_speed_condition=%d path_speed_condition=%d altitude=+180 target, bounds=130..180.",
            g_airSupportVehicleHandle, helicopterPosition.x, helicopterPosition.y,
            helicopterPosition.z, playerPosition.x, playerPosition.y, playerPosition.z,
            g_airSupportLeaveTarget.x, g_airSupportLeaveTarget.y,
            g_airSupportLeaveTarget.z, heliGoto ? 1 : 0, maxSpeed ? 1 : 0,
            pathSpeed ? 1 : 0);
        Toast("Maverick air support dismissed. Helicopter is flying away.");
    }

    // Resolve confirmed attackers and their current vehicles for air support.
    // GTA's 051B vehicle-damage attribution catches cars hitting on-foot victims.
    int FindAirSupportThreat(void* player, int& targetVehicleHandle)
    {
        targetVehicleHandle = -1;
        if (!player) return -1;
        int targetHandle = FindNearestAttacker(player, policeai::kAirSupportThreatScanRadius);
        if (targetHandle >= 0)
        {
            targetVehicleHandle = policeai::ResolveAirSupportTargetVehicleHandle(-1, GetPedVehicleHandle(targetHandle));
            return targetHandle;
        }
        if (!IsInVehicle(player))
        {
            targetHandle = FindNearestVehicleAttacker(player, policeai::kAirSupportThreatScanRadius, targetVehicleHandle);
            if (targetHandle >= 0) return targetHandle;
        }
        for (int officerHandle : g_officers)
        {
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f) continue;
            targetHandle = FindNearestAttacker(officer, policeai::kAirSupportThreatScanRadius);
            if (targetHandle >= 0)
            {
                targetVehicleHandle = policeai::ResolveAirSupportTargetVehicleHandle(-1, GetPedVehicleHandle(targetHandle));
                return targetHandle;
            }
            if (!IsInVehicle(officer))
            {
                targetHandle = FindNearestVehicleAttacker(officer, policeai::kAirSupportThreatScanRadius, targetVehicleHandle);
                if (targetHandle >= 0) return targetHandle;
            }
        }
        return -1;
    }

    // The native police helicopter gun does not reliably engage NPCs, so fire
    // aimed shots at whoever has actually hurt the player or a managed officer.
    std::vector<int> CollectProtectedPlayerHandles(void* player);

    void FireAirSupportGun(void* player, const Vec3& helicopterPosition, uint64_t now)
    {
        static uint64_t lastShotMs = 0;
        if (lastShotMs && now >= lastShotMs && now - lastShotMs < policeai::kAirSupportManualShotIntervalMs)
            return;
        if (DistanceSquared(helicopterPosition, PedPosition(player)) > policeai::kAirSupportPlayerEngagementRadiusSquared)
            return;
        int ignoredVehicleHandle = -1;
        const int targetHandle = FindAirSupportThreat(player, ignoredVehicleHandle);
        void* target = targetHandle >= 0 ? g_getPed(targetHandle) : nullptr;
        if (!target || targetHandle == g_airSupportPilotHandle)
            return;

        const Vec3 aim = PedPosition(target);
        const float muzzleZ = helicopterPosition.z - 3.0f; // below the fuselage
        const Vec3 muzzle{helicopterPosition.x, helicopterPosition.y, muzzleZ};
        // A player in a vehicle is a much bigger thing to hit than one on foot.
        if (IsInVehicle(player) &&
            DistanceSquared(aim, PedPosition(player)) < policeai::kAirSupportMinimumPlayerClearanceSquared)
            return;
        for (int protectedHandle : CollectProtectedPlayerHandles(player))
        {
            void* protectedPed = g_getPed(protectedHandle);
            if (!protectedPed)
                continue;
            const Vec3 at = PedPosition(protectedPed);
            if (policeai::IsNearAirSupportLineOfFire(muzzle.x, muzzle.y, muzzle.z,
                    aim.x, aim.y, aim.z, at.x, at.y, at.z))
                return; // the bullet could hit a protected player
        }
        // Buildings and objects only: do not shoot through walls.
        if (!ScriptCommand(0x06BD)
            .F(helicopterPosition.x).F(helicopterPosition.y).F(muzzleZ)
            .F(aim.x).F(aim.y).F(aim.z + 0.2f)
            .I(1).I(0).I(0).I(1).I(0).Run())
            return;
        ScriptCommand(0x06BC)
            .F(helicopterPosition.x).F(helicopterPosition.y).F(muzzleZ)
            .F(aim.x).F(aim.y).F(aim.z + 0.2f)
            .I(20).Run(); // FIRE_SINGLE_BULLET
        lastShotMs = now;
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
            g_airSupportVehicleMissingSinceMs = 0;
            g_airSupportLastKnownPosition = spawn;
            g_airSupportLastKnownPositionValid = true;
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
            if (!g_airSupportVehicleMissingSinceMs)
            {
                g_airSupportVehicleMissingSinceMs = now;
                WriteLog("WARN", "Maverick vehicle handle no longer resolves. Waiting for a short streaming grace period before considering replacement.");
                return;
            }
            const bool playerNearLastPosition = player &&
                g_airSupportLastKnownPositionValid &&
                DistanceSquared(PedPosition(player), g_airSupportLastKnownPosition) <= 62500.0f;
            if (!policeai::ShouldReplaceMissingAirSupport(now,
                    g_airSupportVehicleMissingSinceMs, playerNearLastPosition,
                    g_airSupportLeaving))
            {
                if (g_airSupportLeaving &&
                    now >= g_airSupportVehicleMissingSinceMs &&
                    now - g_airSupportVehicleMissingSinceMs >=
                        policeai::kMissingResponseVehicleGraceMs)
                {
                    WriteLog("WARN", "Departing Maverick disappeared. Releasing its stale controller without dispatching a replacement.");
                    ClearAirSupportTracking();
                }
                return;
            }

            WriteLog("WARN", "Maverick appears destroyed near the active scene. Scheduling one replacement air-support helicopter.");
            ClearAirSupportTracking();
            g_airSupportPending = true;
            g_airSupportLastModelRequestMs = 0;
            Toast("Police Maverick lost. A replacement helicopter is responding.");
            return;
        }
        g_airSupportVehicleMissingSinceMs = 0;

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
        // GET_CAR_COORDINATES sets no condition flag, so do not test Run().
        ScriptCommand(0x00AA).I(g_airSupportVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.x))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.y))
            .Out(reinterpret_cast<int32_t*>(&helicopterPosition.z)).Run();
        g_airSupportLastKnownPosition = helicopterPosition;
        g_airSupportLastKnownPositionValid = true;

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
            const bool clearedDepartureOrigin = distanceFromDepartureOriginSq >= policeai::kAirSupportDepartureOriginClearDistanceSquared;
            const bool clearedCurrentPlayer = !playerOutdoors || distanceFromPlayerSq >= policeai::kAirSupportDepartureOriginClearDistanceSquared;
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
            // Keep the helicopter visible throughout its cinematic climb and
            // outbound flight. Distance alone is never enough to despawn it.
            const bool onScreen = ScriptCommand(0x00C2)
                .F(helicopterPosition.x).F(helicopterPosition.y)
                .F(helicopterPosition.z).F(8.0f).Run();
            const bool departureComplete = policeai::ShouldFinishMaverickDeparture(
                distanceFromPlayerSq, distanceFromDepartureOriginSq, onScreen) &&
                clearedDepartureOrigin && clearedCurrentPlayer;
            const bool tookTooLong = policeai::HasTimedOut(now, g_airSupportLeaveStartedMs, 60000);
            if (tookTooLong && !departureComplete &&
                (!g_airSupportLastDepartureOrderMs || now < g_airSupportLastDepartureOrderMs ||
                 now - g_airSupportLastDepartureOrderMs >= 12000))
                WriteLog("WARN", "Maverick departure is taking longer than expected. Keeping it alive until it has flown far away and left the player's view. vehicle=%d on_screen=%d player_distance=%.1f.",
                    g_airSupportVehicleHandle, onScreen ? 1 : 0, std::sqrt(distanceFromPlayerSq));
            if (departureComplete)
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
                    .F(130.0f).F(180.0f).Run();
                ScriptCommand(0x00AD).I(g_airSupportVehicleHandle).F(120.0f).Run();
                ScriptCommand(0x06FD).I(g_airSupportVehicleHandle).F(120.0f).Run();
                g_airSupportLastDepartureOrderMs = now;
                WriteLog("WARN", "Maverick has not cleared the area or camera view. Reissuing its elevated departure waypoint. player_xy_distance_sq=%.1f origin_xy_distance_sq=%.1f.",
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

        FireAirSupportGun(player, helicopterPosition, now);

        // Air support is protection-only. It may engage only a pedestrian
        // whose damage attribution confirms an attack on the player or a
        // managed backup officer. Never scan gang or criminal ped types.
        int suspectVehicleHandle = -1;
        int suspectHandle = -1;
        if (DistanceSquared(helicopterPosition, PedPosition(player)) < policeai::kAirSupportPlayerEngagementRadiusSquared)
            suspectHandle = FindAirSupportThreat(player, suspectVehicleHandle);
        if (suspectHandle >= 0)
        {
            void* suspect = g_getPed ? g_getPed(suspectHandle) : nullptr;
            if (!suspect || !policeai::IsCurrentPedHandle(suspectHandle, g_getPedRef ? g_getPedRef(suspect) : -1) ||
                *(float*)((uint8_t*)suspect + kPedHealth) <= 0.0f ||
                IsSaCoopPlayerCopy(suspect) || IsMirroredPoliceOfficerPed(suspect))
            {
                suspectHandle = -1;
                suspectVehicleHandle = -1;
            }
            else
            {
                suspectVehicleHandle = policeai::ResolveAirSupportTargetVehicleHandle(suspectVehicleHandle, GetPedVehicleHandle(suspectHandle));
                if (IsProtectedPlayerVehicle(suspectVehicleHandle))
                {
                    suspectHandle = -1;
                    suspectVehicleHandle = -1;
                }
            }
        }
        const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
        const int playerVehicleHandle = playerHandle >= 0
            ? GetPedVehicleHandle(playerHandle) : -1;
        if (suspectHandle >= 0 &&
            (g_airSupportFollowingPlayer ||
             suspectHandle != g_airSupportTargetHandle ||
             suspectVehicleHandle != g_airSupportTargetVehicleHandle) &&
            (!g_airSupportLastOrderMs || now < g_airSupportLastOrderMs ||
             now - g_airSupportLastOrderMs >= policeai::kAirSupportOrderRefreshMs))
        {
            ScriptCommand(0x0727)
                .I(g_airSupportVehicleHandle)
                .I(suspectHandle)
                .I(suspectVehicleHandle)
                .F(20.0f).Run();
            ScriptCommand(0x00AD).I(g_airSupportVehicleHandle).F(300.0f).Run();
            ScriptCommand(0x06FD).I(g_airSupportVehicleHandle).F(300.0f).Run();
            g_airSupportTargetHandle = suspectHandle;
            g_airSupportTargetVehicleHandle = suspectVehicleHandle;
            g_airSupportFollowingPlayer = false;
            g_airSupportLastOrderMs = now;
            WriteLog("INFO", "Maverick air support engaging a damage-confirmed attacker with native police-helicopter gun behavior. vehicle=%d target_ped=%d target_vehicle=%d follow_radius=20 cruise_speed=300.",
                g_airSupportVehicleHandle, suspectHandle, suspectVehicleHandle);
        }
        else if (suspectHandle < 0)
        {
            const bool followTargetChanged = !g_airSupportFollowingPlayer ||
                g_airSupportTargetHandle != playerHandle ||
                g_airSupportTargetVehicleHandle != playerVehicleHandle;
            const Vec3 currentPlayerPosition = PedPosition(player);
            const float followDx = currentPlayerPosition.x - g_airSupportLastFollowPlayerPosition.x;
            const float followDy = currentPlayerPosition.y - g_airSupportLastFollowPlayerPosition.y;
            const float followDz = currentPlayerPosition.z - g_airSupportLastFollowPlayerPosition.z;
            const float playerTravelSquared = followDx * followDx + followDy * followDy + followDz * followDz;
            const float helicopterDistanceSquared = DistanceSquared(helicopterPosition, currentPlayerPosition);
            const bool recoverStaleFollow = policeai::ShouldRecoverAirSupportFollow(
                g_airSupportFollowingPlayer, now, g_airSupportLastOrderMs,
                helicopterDistanceSquared, playerTravelSquared);
            if ((followTargetChanged || recoverStaleFollow) &&
                (!g_airSupportLastOrderMs || now < g_airSupportLastOrderMs ||
                 now - g_airSupportLastOrderMs >= policeai::kAirSupportOrderRefreshMs))
            {
                if (recoverStaleFollow)
                    WriteLog("WARN", "Maverick follow recovery reissued after losing formation. vehicle=%d player=%d helicopter_distance=%.1f player_travel=%.1f.",
                        g_airSupportVehicleHandle, playerHandle, std::sqrt(helicopterDistanceSquared), std::sqrt(playerTravelSquared));
                IssueAirSupportApproach(player, now);
            }
        }
    }

    bool FindMotorcycleBackupRoadSpawn(const Vec3& origin, float playerHeading,
        int referenceVehicleHandle, Vec3& spawn, float& spawnHeading)
    {
        Vec3 referencePosition{};
        const bool hasReferenceVehicle = referenceVehicleHandle >= 0 &&
            g_getVehicle && g_getVehicle(referenceVehicleHandle);
        if (hasReferenceVehicle)
        {
            ScriptCommand(0x00AA).I(referenceVehicleHandle)
                .Out(reinterpret_cast<int32_t*>(&referencePosition.x))
                .Out(reinterpret_cast<int32_t*>(&referencePosition.y))
                .Out(reinterpret_cast<int32_t*>(&referencePosition.z)).Run();
        }

        // When the primary LAPD cruiser has spawned, place the HPV-1000 on a
        // nearby road node beside that car rather than creating a second,
        // distant response around the player.
        const Vec3 searchOrigin = hasReferenceVehicle ? referencePosition : origin;
        const float nearbyRadii[] = {22.0f, 26.0f, 30.0f, 34.0f, 38.0f};
        const float defaultRadii[] = {30.0f, 38.0f, 46.0f, 54.0f, 62.0f, 70.0f, 78.0f};
        const float* radii = hasReferenceVehicle ? nearbyRadii : defaultRadii;
        const size_t radiusCount = hasReferenceVehicle
            ? sizeof(nearbyRadii) / sizeof(nearbyRadii[0])
            : sizeof(defaultRadii) / sizeof(defaultRadii[0]);
        constexpr int kDirectionCount = 16;
        constexpr float kTwoPi = 6.2831853f;
        float bestScore = std::numeric_limits<float>::max();
        bool foundOffScreen = false;
        bool found = false;
        int validCandidates = 0;

        for (size_t radiusIndex = 0; radiusIndex < radiusCount; ++radiusIndex)
        {
            const float radius = radii[radiusIndex];
            for (int direction = 0; direction < kDirectionCount; ++direction)
            {
                const float angle = playerHeading + kTwoPi *
                    (static_cast<float>(direction) / static_cast<float>(kDirectionCount));
                const Vec3 probe{
                    searchOrigin.x + std::cos(angle) * radius,
                    searchOrigin.y + std::sin(angle) * radius,
                    searchOrigin.z
                };
                Vec3 candidate{};
                float candidateHeading = 0.0f;
                if (!FindClosestBackupRoadNode(probe, candidate, candidateHeading,
                    policeai::kBackupRoadNodeMaxHeightDifference))
                    continue;

                const float searchDistanceSquared = DistanceSquared(searchOrigin, candidate);
                if (!policeai::IsUsableBackupRoadNode(searchDistanceSquared,
                    std::fabs(candidate.z - searchOrigin.z)))
                    continue;
                const float referenceDistanceSquared = hasReferenceVehicle
                    ? DistanceSquared(candidate, referencePosition) : 0.0f;
                if (!policeai::IsSeparatedMotorcycleBackupSpawn(
                    hasReferenceVehicle, referenceDistanceSquared))
                    continue;

                ++validCandidates;
                const bool onScreen = ScriptCommand(0x00C2)
                    .F(candidate.x).F(candidate.y).F(candidate.z).F(2.0f).Run();
                if (onScreen && foundOffScreen)
                    continue;
                const float distance = std::sqrt(searchDistanceSquared);
                const float preferredDistance = hasReferenceVehicle ? 28.0f : 55.0f;
                const float score = std::fabs(distance - preferredDistance) + (onScreen ? 1000.0f : 0.0f);
                if (!found || score < bestScore)
                {
                    found = true;
                    bestScore = score;
                    foundOffScreen = !onScreen;
                    spawn = candidate;
                    spawnHeading = candidateHeading;
                }
            }
        }

        if (!found)
        {
            WriteLog("INFO", "Motor Division spawn is waiting for a separate road node. reference_vehicle=%d valid_separated_nodes=%d origin=(%.1f,%.1f,%.1f).",
                referenceVehicleHandle, validCandidates, origin.x, origin.y, origin.z);
            return false;
        }
        WriteLog("INFO", "Motor Division selected a separate HPV-1000 road spawn. reference_vehicle=%d spawn=(%.1f,%.1f,%.1f) separation=%.1f.",
            referenceVehicleHandle, spawn.x, spawn.y, spawn.z,
            hasReferenceVehicle ? std::sqrt(DistanceSquared(spawn, referencePosition)) : -1.0f);
        return true;
    }

    bool FindBackupRoadSpawn(const Vec3& origin, float playerHeading, Vec3& spawn, float& spawnHeading)
    {
        // San Fierro and other hilly districts have sparse road nodes and
        // larger elevation changes. Sample a full ring around the player
        // instead of probing only seven points behind the player's heading.
        // The native closest-car-node query is still the authority for road
        // placement. We only widen its search and rank the returned nodes.
        // Keep newly-created response vehicles inside the nearby streamed world.
        // A distant off-screen node can exist in the path map while its collision
        // is not loaded yet, causing occupants to fall through the ground.
        constexpr float kPreferredSpawnDistance = 50.0f;
        constexpr float kRoadNodeHeightTolerance = policeai::kBackupRoadNodeMaxHeightDifference;
        const float radii[] = {25.0f, 35.0f, 45.0f, 55.0f, 65.0f, 75.0f};
        constexpr int kDirectionCount = 16;
        const float twoPi = 6.2831853f;

        bool foundOffScreenNode = false;
        float bestScore = std::numeric_limits<float>::max();
        Vec3 bestNode{};
        float bestHeading = 0.0f;
        int queried = 0;
        int valid = 0;

        for (float radius : radii)
        {
            for (int direction = 0; direction < kDirectionCount; ++direction)
            {
                const float angle = playerHeading + twoPi *
                    (static_cast<float>(direction) / static_cast<float>(kDirectionCount));
                const float probeX = origin.x + std::cos(angle) * radius;
                const float probeY = origin.y + std::sin(angle) * radius;
                Vec3 candidate{};
                float heading = 0.0f;
                ++queried;
                if (!FindClosestBackupRoadNode(
                        {probeX, probeY, origin.z}, candidate, heading,
                        kRoadNodeHeightTolerance))
                    continue;

                const float distanceSquared = DistanceSquared(origin, candidate);
                if (!policeai::IsUsableBackupRoadNode(
                        distanceSquared, std::fabs(candidate.z - origin.z)))
                    continue;

                ++valid;
                // Prefer an off-screen spawn within the nearby streaming area.
                // If every usable road node is visible, retain the best valid
                // nearby node rather than selecting a distant, unloaded road.
                const bool onScreen = ScriptCommand(0x00C2)
                    .F(candidate.x).F(candidate.y).F(candidate.z).F(2.0f).Run();
                if (onScreen && foundOffScreenNode)
                    continue;

                const float distance = std::sqrt(distanceSquared);
                const float score = std::fabs(distance - kPreferredSpawnDistance) +
                    (onScreen ? 1000.0f : 0.0f);
                if (score < bestScore)
                {
                    bestScore = score;
                    bestNode = candidate;
                    bestHeading = heading;
                    foundOffScreenNode = !onScreen;
                }
            }
        }

        if (bestScore == std::numeric_limits<float>::max())
        {
            WriteLog("WARN", "Ground backup road-node search found no usable car-path node. probes=%d valid_distance_and_height=%d origin=(%.1f,%.1f,%.1f). Falling back to on-foot backup.",
                queried, valid, origin.x, origin.y, origin.z);
            return false;
        }

        spawn = bestNode;
        spawnHeading = bestHeading;
        WriteLog("INFO", "Ground backup road-node search selected a GTA car-path node. probes=%d valid=%d off_screen=%d spawn=(%.1f,%.1f,%.1f) player_distance=%.1f.",
            queried, valid, foundOffScreenNode ? 1 : 0,
            spawn.x, spawn.y, spawn.z,
            std::sqrt(DistanceSquared(origin, spawn)));
        return true;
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

    // Officers assigned to a remote player stay with that player.
    bool IsRemoteSquadOfficer(int handle)
    {
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const int local = player && g_getPedRef ? g_getPedRef(player) : -1;
        const int owner = GetSharedSquadPlayerHandle(handle);
        return local >= 0 && owner >= 0 && owner != local;
    }

    void QueueConvoyOfficer(int handle)
    {
        if (IsDispatchCrewEnRoute(handle))
            return;
        void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const int localPlayerHandle = localPlayer && g_getPedRef ? g_getPedRef(localPlayer) : -1;
        if (handle < 0 || localPlayerHandle < 0 ||
            GetSharedSquadPlayerHandle(handle) != localPlayerHandle || IsConvoyRider(handle) ||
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

    bool IsEmptyPoliceVehicle(int vehicleHandle, int& foundModel)
    {
        if (vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(vehicleHandle) ||
            vehicleHandle == g_backupVehicleHandle || vehicleHandle == g_airSupportVehicleHandle ||
            IsManagedConvoyVehicle(vehicleHandle) ||
            std::find(g_convoyBlockedVehicleHandles.begin(), g_convoyBlockedVehicleHandles.end(),
                vehicleHandle) != g_convoyBlockedVehicleHandles.end())
            return false;

        int model = 0;
        ScriptCommand(0x0441).I(vehicleHandle).Out(&model).Run();
        // Officers only take police ground vehicles, never civilian cars.
        if (model != kLAPDCruiserModel && model != kSFPDCruiserModel &&
            model != kLVPDCruiserModel && model != kRangerVehicleModel &&
            model != kFBIRancherModel &&
            model != kSWATEnforcerModel && model != kMilitaryPatriotModel)
            return false;

        if (GetVehicleDriverHandle(vehicleHandle) >= 0)
            return false;
        const int passengerCapacity = GetVehiclePassengerCapacity(vehicleHandle);
        for (int seat = 0; seat < passengerCapacity; ++seat)
        {
            if (IsVehiclePassengerSeatFree(vehicleHandle, seat))
                continue; // 0432 is unsafe on an empty seat
            int passengerHandle = -1;
            ScriptCommand(0x0432).I(vehicleHandle).I(seat).Out(&passengerHandle).Run();
            if (passengerHandle >= 0)
                return false;
        }
        foundModel = model;
        return true;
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
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Vehicle))
            return false;

        const float maxDistanceSquared = maxDistance * maxDistance;
        float bestScore = maxDistanceSquared;
        int bestHandle = -1;
        int bestModel = 0;
        // Prefer the officer's agency vehicle, then accept either of the
        // other two supported police models if it is the nearest empty car.
        for (int pass = 0; pass < 2; ++pass)
        {
            bestScore = maxDistanceSquared;
            bestHandle = -1;
            bestModel = 0;
            for (int index = 0; index < size; ++index)
            {
                if (map[index] < 0)
                    continue;
                const int candidateHandle = (index << 8) | (uint8_t)map[index];
                int candidateModel = 0;
                if (!IsEmptyPoliceVehicle(candidateHandle, candidateModel))
                    continue;
                if ((pass == 0 && candidateModel != preferredModel) ||
                    (pass == 1 && candidateModel == preferredModel))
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
                if (IsVehiclePassengerSeatFree(vehicleHandle, seat))
                    continue; // 0432 is unsafe on an empty seat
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
        g_convoyBlockedVehicleHandles.clear();
        g_convoyDisembarkIssuedVehicleHandles.clear();
        g_convoyDisembarkPending = false;
        g_convoyDisembarkDeadlineMs = 0;
        g_convoyPlayerInVehicle = false;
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
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);

        if (!g_convoyModeActive && g_convoyPendingOfficerHandles.empty() && g_convoyCruisers.empty())
            return;

        // The action handler uses this same resolver before activating convoy
        // mode. Keep both paths identical to prevent accepted-button/frozen-team
        // mismatches after vehicle transitions.
        const bool playerWasInVehicle = g_convoyPlayerInVehicle;
        int playerHandle = -1;
        int playerVehicleHandle = -1;
        int playerVehicleModel = 0;
        int playerVehicleDriver = -1;
        bool playerIsOnBike = false;
        const bool playerInVehicle = ResolvePlayerOccupiedVehicle(player,
            playerHandle, playerVehicleHandle, playerVehicleModel,
            playerVehicleDriver, playerIsOnBike);
        // Confirm a real, sustained on-foot state before dismounting an
        // escort crew. Brief vehicle-query misses and quick vehicle swaps
        // must not start the parking and exit sequence.
        const bool playerPedOnFoot = playerHandle >= 0 &&
            GetPedVehicleHandle(playerHandle) < 0;
        if (playerPedOnFoot)
        {
            if (!g_convoyPlayerOutSinceMs)
                g_convoyPlayerOutSinceMs = now;
        }
        else
            g_convoyPlayerOutSinceMs = 0;
        const bool playerStayedOnFoot = playerPedOnFoot &&
            policeai::HasTimedOut(now, g_convoyPlayerOutSinceMs, 1800);
        // Preserve the previous in-vehicle state through transient resolver
        // misses until the ped itself has remained on foot for the full grace.
        g_convoyPlayerInVehicle = playerInVehicle || !playerStayedOnFoot;

        // Only queue officers into escort cars while the local player is inside
        // a vehicle. On foot, officers leave their cruisers and follow normally.
        if (g_convoyForceAll && playerInVehicle)
        {
            for (int handle : localSquad)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                    GetPedVehicleHandle(handle) < 0)
                    QueueConvoyOfficer(handle);
            }
        }

        // When the local player leaves a vehicle, guide each escort cruiser
        // to a staggered parking point just behind the player's on-foot
        // position. The on-foot branch below orders the crews out once they
        // arrive nearby or the short parking timeout expires.
        if (playerWasInVehicle && !playerInVehicle && playerStayedOnFoot && g_convoyModeActive)
        {
            const Vec3 onFootPosition = PedPosition(player);
            float playerHeadingDegrees = 0.0f;
            ScriptCommand(0x0173).I(playerHandle)
                .Out(reinterpret_cast<int32_t*>(&playerHeadingDegrees)).Run();
            const float heading = playerHeadingDegrees * 0.0174532925f;
            const float forwardX = -std::sin(heading);
            const float forwardY = std::cos(heading);
            int parkingIndex = 0;
            for (ConvoyCruiser& unit : g_convoyCruisers)
            {
                if (unit.vehicleHandle < 0 || !g_getVehicle || !g_getVehicle(unit.vehicleHandle))
                {
                    g_convoyDisembarkIssuedVehicleHandles.push_back(unit.vehicleHandle);
                    continue;
                }
                if (unit.boarding || GetPedVehicleHandle(unit.officerHandle) != unit.vehicleHandle)
                {
                    // An officer who has not boarded yet can simply return to
                    // on-foot Follow mode. Do not send an empty car to park.
                    g_convoyDisembarkIssuedVehicleHandles.push_back(unit.vehicleHandle);
                    continue;
                }
                const int parkingSlot = parkingIndex++;
                const float backDistance = 5.0f + (float)(parkingSlot / 2) * 4.0f;
                const float sideDistance = (parkingSlot % 2 == 0) ? -2.5f : 2.5f;
                const Vec3 parkingTarget{
                    onFootPosition.x - forwardX * backDistance + forwardY * sideDistance,
                    onFootPosition.y - forwardY * backDistance - forwardX * sideDistance,
                    onFootPosition.z
                };
                Vec3 parkingRoadTarget{};
                if (FindSafeVehicleRoadTarget(parkingTarget, parkingRoadTarget))
                {
                    ScriptCommand(0x05D1)
                        .I(unit.officerHandle).I(unit.vehicleHandle)
                        .F(parkingRoadTarget.x).F(parkingRoadTarget.y).F(parkingRoadTarget.z)
                        .F(12.0f).I(0).I(unit.vehicleModel)
                        .I(policeai::kEmergencyDrivingStyle).Run();
                    unit.lastTarget = parkingRoadTarget;
                    unit.routeTarget = parkingRoadTarget;
                    unit.routeAnchor = parkingTarget;
                    unit.routeTargetValid = true;
                    unit.taskIssued = true;
                }
                else
                {
                    ScriptCommand(0x00AD).I(unit.vehicleHandle).F(0.0f).Run();
                    WriteLog("WARN", "Escort cruiser parking target has no nearby valid GTA road node. Holding instead of cutting across buildings. vehicle=%d.", unit.vehicleHandle);
                }
            }
            g_convoyDisembarkIssuedVehicleHandles.clear();
            g_convoyDisembarkPending = !g_convoyCruisers.empty();
            g_convoyDisembarkDeadlineMs = now + 12000;
            g_convoyBlockedVehicleHandles.clear();
            g_playerTrail.clear();
            g_playerLastSampleMs = 0;
            g_playerSpeed = 0.0f;
            WriteLog("INFO", "Player exited vehicle. Escort cruisers are moving to nearby parking positions before dismounting their crews. units=%zu player_vehicle=%d.",
                g_convoyCruisers.size(), g_playerLastDrivenHandle);
        }

        // Do not continuously refresh TASK_STAND_STILL for queued officers.
        // Reissuing a 2.5-second hold every 1.8 seconds continually resets
        // their task state and can leave them frozen while waiting for a car.
        // Their normal Follow/ambient tasks are allowed to run until a vehicle
        // assignment is ready.

        const bool hasPlayerVehicle = playerVehicleHandle >= 0 &&
            g_getVehicle && g_getVehicle(playerVehicleHandle);
        static uint64_t lastPlayerVehicleDiagnosticMs = 0;
        if (!lastPlayerVehicleDiagnosticMs ||
            policeai::HasTimedOut(now, lastPlayerVehicleDiagnosticMs, 5000))
        {
            lastPlayerVehicleDiagnosticMs = now;
            WriteLog(playerInVehicle ? "INFO" : "WARN",
                "USE CRUISER vehicle-anchor diagnostic. player=%d ped_vehicle=%d selected_vehicle=%d vehicle_valid=%d model=%d driver=%d is_bike=%d occupied=%d pending=%zu assigned=%zu pool_symbol=%d.",
                playerHandle, playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1,
                playerVehicleHandle, hasPlayerVehicle ? 1 : 0, playerVehicleModel,
                playerVehicleDriver, playerIsOnBike ? 1 : 0, playerInVehicle ? 1 : 0,
                g_convoyPendingOfficerHandles.size(), g_convoyCruisers.size(),
                g_vehiclePoolSlotAddress ? 1 : 0);
        }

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
            // Issue one exit task and allow GTA to finish it. Repeatedly
            // issuing TASK_LEAVE_ANY_CAR every 2.6 seconds can interrupt the
            // current exit animation and make officers enter/exit indefinitely.
            if (state == g_convoyExitStates.end())
            {
                ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
                g_convoyExitStates.push_back({handle, now});
                WriteLog("INFO", "Escort assignment issued one exit task and is waiting for GTA to complete it. officer=%d vehicle=%d.",
                    handle, occupiedVehicle);
            }
            else if (policeai::HasTimedOut(now, state->lastIssuedAtMs, 12000))
            {
                // A failed native exit must not keep this officer trapped in
                // the pending queue forever. Cancel the stale task and return
                // the officer to the regular Follow controller.
                WriteLog("WARN", "Escort vehicle exit timed out. Releasing pending driver assignment and restoring Follow. officer=%d vehicle=%d.",
                    handle, occupiedVehicle);
                ScriptCommand(0x05E1).I(handle).Run();
                g_convoyPendingOfficerHandles.erase(
                    std::remove(g_convoyPendingOfficerHandles.begin(),
                        g_convoyPendingOfficerHandles.end(), handle),
                    g_convoyPendingOfficerHandles.end());
                g_convoyExitStates.erase(state);
                SetMode(OfficerMode::Follow);
                continue;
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
            const int occupiedVehicle = GetPedVehicleHandle(handle);
            const bool seated = occupiedVehicle == rider.vehicleHandle;
            if (seated)
            {
                rider.boarded = true;
                rider.unseatedSinceMs = 0;
            }
            else if (occupiedVehicle >= 0)
            {
                // A different non-negative vehicle handle can be reported briefly
                // while GTA changes seats or SA:COOP updates the ped. Never clear
                // a live vehicle task or queue another entry while the ped is
                // still inside any vehicle.
                rider.unseatedSinceMs = 0;
                continue;
            }
            else
            {
                if (!rider.unseatedSinceMs)
                    rider.unseatedSinceMs = now;
            }

            const uint64_t releaseDelayMs = rider.boarded ? 8000 : 20000;
            const bool remainedOnFoot = !seated && occupiedVehicle < 0 &&
                policeai::HasTimedOut(now, rider.unseatedSinceMs, releaseDelayMs);
            if ((!carHasDriver && !seated && occupiedVehicle < 0) || remainedOnFoot)
            {
                if (!seated)
                    ScriptCommand(0x05E1).I(handle).Run(); // clear the old entry task
                WriteLog("WARN", "Releasing escort passenger assignment after stable on-foot state. officer=%d vehicle=%d boarded=%d elapsed_ms=%llu car_has_driver=%d.",
                    handle, rider.vehicleHandle, rider.boarded ? 1 : 0,
                    (unsigned long long)(rider.unseatedSinceMs ? now - rider.unseatedSinceMs : 0),
                    carHasDriver ? 1 : 0);
                g_convoyRiders.erase(g_convoyRiders.begin() + i);
                QueueConvoyOfficer(handle); // find another seat or car
            }
        }

        if (!playerInVehicle)
        {
            // Do not run convoy parking or crew-exit work merely because
            // ResolvePlayerOccupiedVehicle returned false for one frame.
            // The ped itself must remain on foot for the same grace period
            // used to begin disembarking. Otherwise a transient SA:COOP/native
            // vehicle-handle miss can issue TASK_LEAVE_ANY_CAR to an entire
            // escort crew, after which the boarding scheduler reassigns them
            // and produces the observed exit/re-enter loop.
            if (!playerStayedOnFoot)
                return;

            if (g_convoyDisembarkPending)
            {
                const Vec3 onFootPosition = PedPosition(player);
                for (const ConvoyCruiser& unit : g_convoyCruisers)
                {
                    if (std::find(g_convoyDisembarkIssuedVehicleHandles.begin(),
                        g_convoyDisembarkIssuedVehicleHandles.end(), unit.vehicleHandle) !=
                        g_convoyDisembarkIssuedVehicleHandles.end())
                        continue;
                    Vec3 carPosition{};
                    if (unit.vehicleHandle >= 0 && g_getVehicle && g_getVehicle(unit.vehicleHandle))
                    {
                        ScriptCommand(0x00AA).I(unit.vehicleHandle)
                            .Out(reinterpret_cast<int32_t*>(&carPosition.x))
                            .Out(reinterpret_cast<int32_t*>(&carPosition.y))
                            .Out(reinterpret_cast<int32_t*>(&carPosition.z)).Run();
                    }
                    const bool parkedNearby = DistanceSquared(carPosition, onFootPosition) <= 144.0f;
                    const bool timedOut = now >= g_convoyDisembarkDeadlineMs;
                    if (!parkedNearby && !timedOut)
                        continue;
                    if (unit.vehicleHandle >= 0 && g_getVehicle && g_getVehicle(unit.vehicleHandle))
                        ScriptCommand(0x00A9).I(unit.vehicleHandle).Run(); // CAR_SET_IDLE
                    for (int handle : localSquad)
                        if (GetPedVehicleHandle(handle) == unit.vehicleHandle)
                            ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
                    if (unit.ownedVehicle)
                        RetireOwnedConvoyVehicle(unit.vehicleHandle);
                    g_convoyDisembarkIssuedVehicleHandles.push_back(unit.vehicleHandle);
                    WriteLog("INFO", "Escort cruiser parked near the player and its crew was ordered to exit. vehicle=%d distance=%.1f timed_out=%d.",
                        unit.vehicleHandle, std::sqrt(DistanceSquared(carPosition, onFootPosition)),
                        timedOut ? 1 : 0);
                }
                if (g_convoyDisembarkIssuedVehicleHandles.size() >= g_convoyCruisers.size())
                {
                    g_convoyCruisers.clear();
                    g_convoyRiders.clear();
                    g_convoyExitStates.clear();
                    g_convoyDisembarkIssuedVehicleHandles.clear();
                    g_convoyDisembarkPending = false;
                }
            }
            return;
        }

        // If the player enters another vehicle before escort disembark
        // finishes, cancel stale exit tasks for every crew member who is
        // still seated in their assigned cruiser before resuming the convoy.
        if (g_convoyDisembarkPending)
        {
            int cancelledExitTasks = 0;
            for (const ConvoyCruiser& unit : g_convoyCruisers)
            {
                for (int handle : localSquad)
                {
                    if (GetPedVehicleHandle(handle) != unit.vehicleHandle)
                        continue;
                    ScriptCommand(0x05E1).I(handle).Run(); // TASK_CLEAR_ALL
                    ++cancelledExitTasks;
                }
            }
            g_convoyDisembarkPending = false;
            g_convoyDisembarkDeadlineMs = 0;
            g_convoyDisembarkIssuedVehicleHandles.clear();
            for (ConvoyCruiser& unit : g_convoyCruisers)
            {
                unit.taskIssued = false;
                unit.lastOrderMs = 0;
            }
            WriteLog("INFO", "Player entered another vehicle before escort disembark completed. Cancelled stale crew exit tasks and resumed assigned cruisers. crew_tasks_cancelled=%d.",
                cancelledExitTasks);
        }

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
                    // GTA may report the officer inside the assigned cruiser
                    // before its driver-seat handle is updated. Do not issue a
                    // second enter-car task against an already occupied ped.
                    if (GetPedVehicleHandle(unit.officerHandle) == unit.vehicleHandle)
                    {
                        ++i;
                        continue;
                    }
                    if (policeai::HasTimedOut(now, unit.boardingStartedAtMs, 22000))
                    {
                        // Do not cycle the same officer through repeated
                        // enter/exit attempts. Retire this vehicle reservation,
                        // clear the expired task, and return the officer to
                        // normal follow behavior so they cannot remain frozen.
                        const int releasedOfficer = unit.officerHandle;
                        WriteLog("WARN", "Cruiser boarding timed out. Releasing the single-driver reservation and returning officer to Follow. officer=%d vehicle=%d.",
                            releasedOfficer, unit.vehicleHandle);
                        g_convoyBlockedVehicleHandles.push_back(unit.vehicleHandle);
                        if (unit.ownedVehicle)
                            RetireOwnedConvoyVehicle(unit.vehicleHandle);
                        g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                        ScriptCommand(0x05E1).I(releasedOfficer).Run();
                        SetMode(OfficerMode::Follow);
                        continue;
                    }
                    // The initial TASK_ENTER_CAR_AS_DRIVER is allowed to run
                    // to completion. Never reissue it while GTA owns the task.
                    ++i;
                    continue;
                }
            }
            else
            {
                const int occupiedVehicle = GetPedVehicleHandle(unit.officerHandle);
                const int currentDriver = GetVehicleDriverHandle(unit.vehicleHandle);
                if (occupiedVehicle != unit.vehicleHandle || currentDriver != unit.officerHandle)
                {
                    if (!unit.unseatedSinceMs)
                        unit.unseatedSinceMs = now;

                    // Never switch an officer to another nearby FBI Rancher,
                    // LSPD cruiser, or SWAT truck while GTA still reports them
                    // inside a vehicle. This can happen during seat transitions
                    // and is not proof that the assigned escort car was lost.
                    if (occupiedVehicle >= 0)
                    {
                        // The officer is still in a vehicle. Treat this as a
                        // transient seat/handle transition, not a lost driver.
                        unit.unseatedSinceMs = 0;
                        ++i;
                        continue;
                    }

                    // Require a sustained on-foot state before releasing the
                    // reservation. This prevents a one-tick native handle
                    // mismatch from triggering an exit/re-enter/reassign loop.
                    if (!policeai::HasTimedOut(now, unit.unseatedSinceMs, 8000))
                    {
                        ++i;
                        continue;
                    }

                    const int releasedOfficer = unit.officerHandle;
                    WriteLog("WARN", "Escort assignment lost after officer remained on foot. Releasing old vehicle only after stability timeout. officer=%d vehicle=%d elapsed_ms=%llu.",
                        releasedOfficer, unit.vehicleHandle,
                        (unsigned long long)(now - unit.unseatedSinceMs));
                    if (unit.ownedVehicle)
                        RetireOwnedConvoyVehicle(unit.vehicleHandle);
                    g_convoyCruisers.erase(g_convoyCruisers.begin() + i);
                    QueueConvoyOfficer(releasedOfficer);
                    continue;
                }
                unit.unseatedSinceMs = 0;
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

            // Formation offsets are desired positions, not guaranteed road
            // locations. Route only to a nearby GTA car-path node so the native
            // driver follows connected streets instead of cutting through lots.
            if (!unit.routeTargetValid && unit.lastRouteWarningMs &&
                now >= unit.lastRouteWarningMs && now - unit.lastRouteWarningMs < 1000)
            {
                ScriptCommand(0x00AD).I(unit.vehicleHandle).F(0.0f).Run();
                ++i;
                continue;
            }
            if (!unit.routeTargetValid ||
                DistanceSquared(target, unit.routeAnchor) >=
                    (g_playerSpeed < 2.0f ? policeai::kConvoyRoadTargetRefreshDistanceSquared
                        : policeai::kMovingRouteRefreshDistanceSquared))
            {
                Vec3 roadTarget{};
                const float directTargetDistanceSquared = DistanceSquared(carPosition, target);
                const float directTargetHeightDifference = std::fabs(carPosition.z - target.z);
                // At close range, let GTA's native driving task approach the
                // actual formation point. This permits usable open-ground
                // shortcuts and driveways instead of forcing every escort onto
                // a car-path node. Long approaches still use the road graph.
                if (policeai::IsUsableDirectEscortTarget(
                        directTargetDistanceSquared, directTargetHeightDifference))
                {
                    unit.routeTarget = target;
                    unit.routeAnchor = target;
                    unit.routeTargetValid = true;
                    unit.taskIssued = false;
                    unit.stalledSinceMs = 0;
                    unit.lastProgressSampleMs = 0;
                    unit.lastRouteWarningMs = 0;
                }
                else if (FindSafeVehicleRoadTarget(target, roadTarget) ||
                    FindFlexibleBackupRoadTarget(carPosition, playerPosition, roadTarget))
                {
                    unit.routeTarget = roadTarget;
                    unit.routeAnchor = target;
                    unit.routeTargetValid = true;
                    unit.taskIssued = false;
                    unit.stalledSinceMs = 0;
                    unit.lastProgressSampleMs = 0;
                    unit.lastRouteWarningMs = 0;
                    if (DistanceSquared(roadTarget, target) >
                        policeai::kConvoyRoadTargetMaxOffsetSquared)
                        WriteLog("INFO", "Escort cruiser selected a wider-area road approach to follow the player's current route. vehicle=%d player=(%.1f,%.1f,%.1f) route=(%.1f,%.1f,%.1f).",
                            unit.vehicleHandle, playerPosition.x, playerPosition.y,
                            playerPosition.z, roadTarget.x, roadTarget.y, roadTarget.z);
                }
                else
                {
                    unit.routeTargetValid = false;
                    unit.taskIssued = false;
                    ScriptCommand(0x00AD).I(unit.vehicleHandle).F(0.0f).Run();
                    if (!unit.lastRouteWarningMs ||
                        policeai::HasTimedOut(now, unit.lastRouteWarningMs, 10000))
                        WriteLog("WARN", "Escort cruiser has no safe nearby car-path node or close-range accessible target. Holding instead of driving through structures. vehicle=%d target=(%.1f,%.1f,%.1f).",
                            unit.vehicleHandle, target.x, target.y, target.z);
                    unit.lastRouteWarningMs = now;
                    ++i;
                    continue;
                }
            }

            Vec3 routeTarget = unit.routeTarget;
            // Detect a blocked route and try another nearby node on the GTA
            // road network. If no safe alternative exists, stop rather than
            // repeatedly applying throttle against the obstruction.
            if (!unit.lastProgressSampleMs || now < unit.lastProgressSampleMs ||
                now - unit.lastProgressSampleMs >= policeai::kResponseProgressSampleMs)
            {
                const float remainingSquared = DistanceSquared(carPosition, routeTarget);
                if (unit.lastProgressSampleMs &&
                    remainingSquared > policeai::kDirectEscortStallMinimumRemainingDistanceSquared)
                {
                    const float progressSquared =
                        DistanceSquared(carPosition, unit.lastProgressPosition);
                    if (progressSquared < policeai::kResponseMinimumProgressMeters *
                            policeai::kResponseMinimumProgressMeters)
                    {
                        if (!unit.stalledSinceMs)
                            unit.stalledSinceMs = now;
                    }
                    else
                    {
                        unit.stalledSinceMs = 0;
                        unit.routeRecoveryCount = 0;
                    }
                }
                else
                    unit.stalledSinceMs = 0;
                unit.lastProgressPosition = carPosition;
                unit.lastProgressSampleMs = now;
            }

            if (unit.stalledSinceMs &&
                policeai::ShouldRecoverStalledEscortVehicle(
                    now, unit.stalledSinceMs,
                    DistanceSquared(carPosition, routeTarget), 0.0f))
            {
                Vec3 alternateNode{};
                float alternateHeading = 0.0f;
                if (FindAlternateConvoyRoadNode(
                        carPosition, playerPosition, routeTarget,
                        alternateNode, alternateHeading) ||
                    FindAlternateBackupRoadNode(
                        carPosition, target, routeTarget,
                        alternateNode, alternateHeading))
                {
                    unit.routeTarget = alternateNode;
                    unit.routeAnchor = target;
                    unit.taskIssued = false;
                    unit.stalledSinceMs = 0;
                    unit.lastProgressSampleMs = 0;
                    ++unit.routeRecoveryCount;
                    routeTarget = alternateNode;
                    WriteLog("WARN", "Escort cruiser selected an alternate GTA road approach after stalling. vehicle=%d recovery=%d alternate=(%.1f,%.1f,%.1f).",
                        unit.vehicleHandle, unit.routeRecoveryCount,
                        alternateNode.x, alternateNode.y, alternateNode.z);
                }
                else
                {
                    ScriptCommand(0x00AD).I(unit.vehicleHandle).F(0.0f).Run();
                    if (!unit.lastRouteWarningMs ||
                        policeai::HasTimedOut(now, unit.lastRouteWarningMs, 10000))
                        WriteLog("WARN", "Escort cruiser is blocked and no safe alternate GTA road node was found. Holding instead of ramming the obstruction. vehicle=%d waypoint=(%.1f,%.1f,%.1f).",
                            unit.vehicleHandle, routeTarget.x, routeTarget.y, routeTarget.z);
                    unit.lastRouteWarningMs = now;
                    unit.stalledSinceMs = now;
                    ++i;
                    continue;
                }
            }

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
            const bool pedestrianAhead = HasPedestrianInResponsePath(unit.vehicleHandle, unit.officerHandle);
            float leaderSpeed = 0.0f;
            const float nearestVehicleAhead = GetNearestVehicleInResponsePath(
                unit.vehicleHandle, unit.officerHandle, &leaderSpeed);
            const float obstacleSpeed = policeai::EscortObstacleSpeed(pedestrianAhead, nearestVehicleAhead);
            const float escortSpeed = std::min(g_settings.escortMaximumSpeed, policeai::EscortCruiseSpeed(g_playerSpeed,
                std::sqrt(DistanceSquared(carPosition, routeTarget)),
                std::sqrt(DistanceSquared(carPosition, playerPosition)),
                backDistance, carAhead));
            const float recoveryLimitedSpeed = unit.routeRecoveryCount > 0
                ? std::min(escortSpeed, policeai::kEmergencyResponseRecoverySpeed)
                : escortSpeed;
            // Never creep toward the player or another escort car.
            const bool mayCreep = !carAhead && !pedestrianAhead &&
                DistanceSquared(carPosition, playerPosition) > 144.0f;
            const float speed = waitingForRiders ? 0.0f : SmartDriveSpeed(
                unit.vehicleHandle, carPosition, routeTarget,
                std::min(recoveryLimitedSpeed, obstacleSpeed), recoveryLimitedSpeed,
                leaderSpeed, mayCreep, unit.blockedSinceMs, now);

            const bool targetMoved = !unit.taskIssued ||
                DistanceSquared(routeTarget, unit.lastTarget) >= 16.0f;
            const bool orderDue = !unit.lastOrderMs || now - unit.lastOrderMs >= 1000;
            const bool orderExpired = !unit.lastOrderMs || now - unit.lastOrderMs >= 5000;
            if (!waitingForRiders && ((targetMoved && orderDue) || orderExpired))
            {
                ScriptCommand(0x05D1)
                    .I(unit.officerHandle)
                    .I(unit.vehicleHandle)
                    .F(routeTarget.x)
                    .F(routeTarget.y)
                    .F(routeTarget.z)
                    .F(speed)
                    .I(0)
                    .I(unit.vehicleModel)
                    .I(policeai::kEmergencyDrivingStyle)
                    .Run();
                unit.lastTarget = routeTarget;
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
        const int preferredVehicleModel = GetPoliceVehicleModelForPedModel(pendingPedModel);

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
                Toast("Police AI: no empty police vehicle nearby. Officers are waiting.");
                WriteLog("INFO", "No empty police vehicle within range. officer=%d pending=%zu.",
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
        Toast("Found an empty police vehicle. Officer is taking the wheel.");
    }

    // Backup passengers in the player's occupied vehicle disembark after the
    // player exits, including when another SA:COOP player was driving.
    void UpdateDismountWithPlayer(void* player, uint64_t now)
    {
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
        const int playerHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        if (playerHandle < 0)
            return;
        const int current = GetPedVehicleHandle(playerHandle);
        if (current >= 0)
        {
            // If the player briefly exits one vehicle and enters a different
            // one before the normal grace period expires, still release backup
            // passengers from the vehicle they just left.
            if (g_playerOnFootSinceMs && g_playerLastDrivenHandle >= 0 &&
                current != g_playerLastDrivenHandle)
            {
                const int previousVehicle = g_playerLastDrivenHandle;
                for (int handle : localSquad)
                {
                    if (g_getPed && g_getPed(handle) &&
                        GetPedVehicleHandle(handle) == previousVehicle)
                        ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
                }
                WriteLog("INFO", "Player entered a different vehicle before the dismount grace period ended. Releasing backup passengers from the previous vehicle. previous=%d current=%d.",
                    previousVehicle, current);
            }
            g_playerOnFootSinceMs = 0;
            g_dismountHandles.clear();
            // Track any occupied vehicle, not only one driven by the local
            // player. This lets backup passengers leave when another SA:COOP
            // player was driving the vehicle.
            g_playerLastDrivenHandle = current;
            return;
        }

        if (!g_playerOnFootSinceMs)
            g_playerOnFootSinceMs = now;
        if (!policeai::HasTimedOut(now, g_playerOnFootSinceMs, 1500))
            return;

        if (g_playerLastDrivenHandle >= 0)
        {
            // Only officers riding in the vehicle the local player just left
            // disembark here. Escort crews use the separate nearby-parking
            // sequence in UpdateBackupConvoy.
            for (int handle : localSquad)
                if (g_getPed && g_getPed(handle) &&
                    GetPedVehicleHandle(handle) == g_playerLastDrivenHandle)
                    g_dismountHandles.push_back(handle);
            g_playerLastDrivenHandle = -1;
            g_dismountNextOrderMs = 0;
            g_lastOrderMs = 0;
        }

        if (g_dismountHandles.empty() || now < g_dismountNextOrderMs)
            return;
        g_dismountNextOrderMs = now + 2600;
        for (int handle : g_dismountHandles)
            if (g_getPed && g_getPed(handle) && GetPedVehicleHandle(handle) >= 0)
                ScriptCommand(0x0633).I(handle).Run(); // TASK_LEAVE_ANY_CAR
    }

    // The player is on the road when the backup catches up: keep the crew in
    // their cruiser and escort instead of stopping and getting out.
    void EscortWithDispatchCar(uint64_t now)
    {
        SetMode(OfficerMode::Follow);
        g_convoyModeActive = true;
        g_convoyForceAll = true;
        g_backupTransportMode = BackupTransportMode::PatrolCruiser;
        g_backupChoiceDeadlineAtMs = 0;
        g_convoyCruisers.push_back({g_backupDriverHandle, g_backupVehicleHandle,
            g_backupVehicleModel, g_convoyNextFormationSlot++, 0, {}, false, false, false});
        for (size_t i = 1; i < g_backupOfficerHandles.size() && i - 1 < g_backupPassengerSeats.size(); ++i)
            g_convoyRiders.push_back({g_backupOfficerHandles[i], g_backupVehicleHandle,
                g_backupPassengerSeats[i - 1], now, true});
        ScriptCommand(0x0397).I(g_backupVehicleHandle).I(0).Run(); // siren off
        g_backupVehicleHandle = -1;
        g_backupDriverHandle = -1;
        g_backupVehicleModel = 0;
        g_backupRequestedCount = 0;
        g_backupSpawnedAtMs = 0;
        g_backupArrivalHandled = false;
        g_backupArrivalNodeValid = false;
        g_backupDriveTaskIssued = false;
        g_backupProgressSampleValid = false;
        g_backupLastProgressSampleMs = 0;
        g_backupStalledSinceMs = 0;
        g_backupStallRecoveryCount = 0;
        g_backupOfficerHandles.clear();
        g_backupPassengerSeats.clear();
        g_backupArrivalExitIssuedHandles.clear();
        g_backupArrivalLeaveAnyCarHandles.clear();
        g_backupAgency = BackupAgency::LAPD;
        Toast("Backup is following your vehicle.");
    }

    bool AdoptPatrolCruiser(void* player, uint64_t now)
    {
        if (!g_vehiclePoolSlotAddress || !g_getVehicle || !g_getPed)
            return false;
        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_vehiclePoolSlotAddress);
        if (!pool)
            return false;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Vehicle))
            return false;

        // A living, on-duty cop that the mod does not already manage.
        auto isPatrolCop = [](int handle)
        {
            void* ped = handle >= 0 ? g_getPed(handle) : nullptr;
            return ped && !IsOfficerHandle(handle) &&
                *(float*)((uint8_t*)ped + kPedHealth) > 0.0f &&
                *(int32_t*)((uint8_t*)ped + kPedType) == kCopPedType;
        };

        const Vec3 origin = PedPosition(player);
        float bestDistance = 100.0f * 100.0f;
        int car = -1;
        int driver = -1;
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int handle = (index << 8) | (uint8_t)map[index];
            if (!g_getVehicle(handle) || IsManagedConvoyVehicle(handle))
                continue;
            int model = 0;
            ScriptCommand(0x0441).I(handle).Out(&model).Run();
            if (model != g_backupVehicleModel)
                continue;
            const int candidateDriver = GetVehicleDriverHandle(handle);
            if (!isPatrolCop(candidateDriver))
                continue;
            const float distance = DistanceSquared(origin, PedPosition(g_getPed(candidateDriver)));
            if (distance < bestDistance)
            {
                bestDistance = distance;
                car = handle;
                driver = candidateDriver;
            }
        }
        if (car < 0)
            return false;

        // Patrol cops keep the game's own driving behaviour and leave again, so
        // swap them for managed officers with the same look, in the same seats.
        struct Seat { int ped; int seat; int model; };
        std::vector<Seat> crew;
        auto modelOf = [](int handle) { return (int)*(int16_t*)((uint8_t*)g_getPed(handle) + 0x32); };
        crew.push_back({driver, -1, modelOf(driver)});
        const int capacity = GetVehiclePassengerCapacity(car);
        for (int seat = 0; seat < capacity; ++seat)
        {
            if (IsVehiclePassengerSeatFree(car, seat))
                continue; // 0432 is unsafe on an empty seat
            int passenger = -1;
            ScriptCommand(0x0432).I(car).I(seat).Out(&passenger).Run();
            if (isPatrolCop(passenger))
                crew.push_back({passenger, seat, modelOf(passenger)});
        }

        if (!policeai::CanAdoptLAPDPatrolCrew((int)crew.size()))
        {
            WriteLog("INFO", "Nearby patrol cruiser is not being adopted because it has fewer than three officers. vehicle=%d crew=%zu.",
                car, crew.size());
            return false;
        }

        g_backupOfficerHandles.clear();
        g_backupPassengerSeats.clear();
        for (const Seat& member : crew)
            ScriptCommand(0x009B).I(member.ped).Run();
        ScriptCommand(0x00A9).I(car).Run(); // drop the patrol route

        driver = -1;
        for (const Seat& member : crew)
        {
            int officer = -1;
            if (member.seat < 0)
                ScriptCommand(0x0129).I(car).I(kBackupOfficerPedType).I(g_backupPedModel).Out(&officer).Run();
            else
                ScriptCommand(0x01C8).I(car).I(kBackupOfficerPedType).I(g_backupPedModel)
                    .I(member.seat).Out(&officer).Run();
            if (officer < 0 || !g_getPed(officer))
            {
                WriteLog("WARN", "Could not replace patrol officer. vehicle=%d seat=%d.", car, member.seat);
                if (member.seat < 0)
                    return false; // no driver: fall back to normal backup
                continue;
            }
            GrantBackupAgencyLoadout(officer, BackupAgency::LAPD);
            ApplyBackupCombatProfile(officer, BackupAgency::LAPD);
            g_officers.push_back(officer);
            g_backupOfficerHandles.push_back(officer);
            if (member.seat < 0)
                driver = officer;
            else
                g_backupPassengerSeats.push_back(member.seat);
        }

        ScriptCommand(0x020A).I(car).I(1).Run();
        ScriptCommand(0x0397).I(car).I(1).Run(); // siren on
        g_backupVehicleHandle = car;
        g_backupDriverHandle = driver;
        float heading = 0.0f;
        g_backupArrivalNodeValid = FindClosestBackupRoadNode(origin, g_backupArrivalNode, heading, 18.0f);
        g_backupArrivalNodePlayerPosition = origin;
        g_backupDriveTaskIssued = false;
        g_backupProgressSampleValid = false;
        g_backupLastProgressSampleMs = 0;
        g_backupStalledSinceMs = 0;
        g_backupStallRecoveryCount = 0;
        g_backupLastDriveTarget = {};
        g_backupRequestedCount = (int)g_backupOfficerHandles.size();
        g_pendingBackup = 0;
        g_backupSpawnedAtMs = now;
        g_lastBackupEntryRetryMs = 0;
        g_backupArrivalHandled = false;
        g_lastBackupOrderMs = now;
        g_poolWarning = false;
        g_lastOrderMs = 0;
        Toast("A nearby patrol cruiser is responding as your backup.");
        WriteLog("INFO", "Recruited patrol cruiser as backup. vehicle=%d officers=%d.",
            car, g_backupRequestedCount);
        return true;
    }

    // If the player is inside an interior or too far from usable roads, dispatch
    // the requested officers on foot around the player instead of cancelling.
    // GTA cannot route a ground vehicle through interiors or across every off-road area.
    bool SpawnBackupOfficersOnFoot(void* player, uint64_t now)
    {
        if (!player || !g_getPed)
            return false;

        const Vec3 origin = PedPosition(player);
        const float heading = *(float*)((uint8_t*)player + 0x6C4);
        // The player's ped position is already on the currently loaded surface.
        // Do not subtract from Z: spawning one metre below it causes floor clipping.
        const float spawnZ = origin.z;
        const float offsets[] = {0.0f, 1.5707963f, 3.1415927f, 4.7123890f,
            0.7853982f, 2.3561945f, 3.9269908f, 5.4977871f};
        const int requested = std::max(1, g_backupRequestedCount);
        int created = 0;

        for (int i = 0; i < requested && i < 8; ++i)
        {
            const float radius = i < 4 ? 3.0f : 4.5f;
            const float angle = heading + offsets[i];
            const float x = origin.x + std::cos(angle) * radius;
            const float y = origin.y + std::sin(angle) * radius;
            int handle = -1;
            ScriptCommand(0x009A)
                .I(kBackupOfficerPedType)
                .I(g_backupPedModel)
                .F(x).F(y).F(spawnZ)
                .Out(&handle).Run();

            void* officer = handle >= 0 ? g_getPed(handle) : nullptr;
            if (!officer)
            {
                if (handle >= 0)
                    ScriptCommand(0x009B).I(handle).Run();
                WriteLog("WARN", "On-foot backup officer creation failed. agency=%d slot=%d position=(%.1f,%.1f,%.1f).",
                    (int)g_backupAgency, i, x, y, origin.z);
                continue;
            }

            GrantBackupAgencyLoadout(handle, g_backupAgency);
            ApplyBackupCombatProfile(handle, g_backupAgency);
            g_officers.push_back(handle);
            g_backupOfficerHandles.push_back(handle);
            ++created;
        }

        g_pendingBackup = 0;
        g_backupSpawnedAtMs = now;
        g_backupRequestedCount = created;
        g_backupVehicleHandle = -1;
        g_backupDriverHandle = -1;
        g_backupVehicleModel = 0;
        g_backupArrivalNodeValid = false;
        g_backupArrivalHandled = true;
        g_backupArrivalHandledAtMs = now;
        g_backupDriveTaskIssued = false;
        g_backupProgressSampleValid = false;
        g_backupLastProgressSampleMs = 0;
        g_backupStalledSinceMs = 0;
        g_backupStallRecoveryCount = 0;
        g_backupIsHelicopter = false;
        g_swatDeploymentPending = false;
        g_swatTeamActive = false;
        g_backupChoiceDeadlineAtMs = 0;
        g_backupTransportMode = BackupTransportMode::AwaitingChoice;

        if (created <= 0)
        {
            g_backupRequestedCount = 0;
            g_backupOfficerHandles.clear();
            g_backupOnFootFallbackActive = false;
            g_backupAgency = BackupAgency::LAPD;
            WriteLog("ERROR", "Backup dispatch failed. No officers could be created at the player's current location.");
            Toast("Police AI could not create backup at this location.");
            return false;
        }

        g_backupOnFootFallbackActive = true;
        SetMode(OfficerMode::Follow);
        const char* agencyName = g_backupAgency == BackupAgency::SWAT ? "SWAT" :
            g_backupAgency == BackupAgency::FBI ? "FBI" :
            g_backupAgency == BackupAgency::Military ? "Military" : "LAPD";
        WriteLog("INFO", "%s backup dispatched on foot because no reachable road spawn was available. officers=%d interior=%d origin=(%.1f,%.1f,%.1f).",
            agencyName, created, *(int8_t*)((uint8_t*)player + kPedArea) != 0 ? 1 : 0,
            origin.x, origin.y, origin.z);
        Toast("Backup arrived on foot because no suitable road route was available.");
        g_backupAgency = BackupAgency::LAPD;
        return true;
    }

    void GrantBackupAgencyLoadout(int handle, BackupAgency agency);
    void ApplyBackupCombatProfile(int handle, BackupAgency agency);

    void RequestPoliceBikeBackup(void* player, bool combinedDispatch = false)
    {
        if (!player)
            return;
        if (g_policeBikeBackupPending ||
            (g_policeBikeVehicleHandle >= 0 && g_getVehicle && g_getVehicle(g_policeBikeVehicleHandle)))
        {
            Toast("A Motor Division officer is already active or responding.");
            return;
        }
        const uint64_t now = NowMs();
        if (!combinedDispatch && policeai::IsBackupRequestOnCooldown(now, g_lastBackupRequestAtMs))
        {
            Toast("Motor Division backup is on the dispatch cooldown.");
            return;
        }
        g_policeBikePedModel = kMotorOfficerPedModel;
        g_policeBikePreviousBackupVehicleHandle = g_backupVehicleHandle;
        g_policeBikeBackupPending = true;
        g_policeBikeModelRequestAtMs = 0;
        if (!combinedDispatch)
        {
            g_lastBackupRequestAtMs = now;
            PlayPlayerPhoneCallAnimation(player);
            RequestBackupVoiceLine(player);
        }
        Toast(combinedDispatch
            ? "Motor Division officer added to the backup response."
            : "Motor Division officer requested. The HPV-1000 is approaching.");
        WriteLog("INFO", "Motor Division backup request accepted. vehicle_model=%d ped_model=%d combined=%d.",
            kPoliceBikeModel, kMotorOfficerPedModel, combinedDispatch ? 1 : 0);
    }

    void UpdatePoliceBikeBackup(void* player, uint64_t now)
    {
        if (!player || !g_policeBikeBackupPending)
            return;
        // Wait only until this Call Backup request's LAPD cruiser exists.
        // The motorcycle is then created in parallel with the cruiser's drive
        // response, using that exact vehicle as its nearby spawn reference.
        if (g_backupVehicleHandle < 0 ||
            g_backupVehicleHandle == g_policeBikePreviousBackupVehicleHandle)
            return;

        const bool isLAPDCruiser = g_backupVehicleModel == kLAPDCruiserModel ||
            g_backupVehicleModel == kSFPDCruiserModel ||
            g_backupVehicleModel == kLVPDCruiserModel;
        if (!isLAPDCruiser)
        {
            if (g_backupVehicleModel == kPredatorModel || g_backupVehicleModel == kRangerVehicleModel)
            {
                WriteLog("INFO", "Motor Division companion unit skipped because this dispatch uses a Predator or Ranger rather than an LAPD cruiser. vehicle=%d model=%d.",
                    g_backupVehicleHandle, g_backupVehicleModel);
                g_policeBikeBackupPending = false;
                g_policeBikePreviousBackupVehicleHandle = -1;
            }
            return;
        }

        const int bikeOfficerPedModel = g_policeBikePedModel;
        if (!ScriptCommand(0x0248).I(kPoliceBikeModel).Run() ||
            !ScriptCommand(0x0248).I(bikeOfficerPedModel).Run())
        {
            if (!g_policeBikeModelRequestAtMs || now < g_policeBikeModelRequestAtMs ||
                now - g_policeBikeModelRequestAtMs >= 1000)
            {
                ScriptCommand(0x0247).I(kPoliceBikeModel).Run();
                ScriptCommand(0x0247).I(bikeOfficerPedModel).Run();
                g_policeBikeModelRequestAtMs = now;
            }
            return;
        }
        if (!VehiclePoolHasRoom() || PedPoolFreeSlots() <= kPedPoolKeepFree + 1)
            return;

        int referenceVehicleHandle = g_backupVehicleHandle;
        for (auto it = g_convoyCruisers.rbegin(); referenceVehicleHandle < 0 && it != g_convoyCruisers.rend(); ++it)
        {
            if (it->vehicleModel != kPoliceBikeModel && it->vehicleHandle >= 0 &&
                g_getVehicle && g_getVehicle(it->vehicleHandle))
            {
                referenceVehicleHandle = it->vehicleHandle;
                break;
            }
        }

        Vec3 spawn{};
        float heading = 0.0f;
        const Vec3 origin = PedPosition(player);
        const float playerHeading = *(float*)((uint8_t*)player + 0x6C4);
        if (!FindMotorcycleBackupRoadSpawn(origin, playerHeading,
            referenceVehicleHandle, spawn, heading))
            return;

        int bikeHandle = -1;
        ScriptCommand(0x00A5).I(kPoliceBikeModel)
            .F(spawn.x).F(spawn.y).F(spawn.z)
            .Out(&bikeHandle).Run();
        void* bike = bikeHandle >= 0 && g_getVehicle ? g_getVehicle(bikeHandle) : nullptr;
        if (!bike)
        {
            if (bikeHandle >= 0)
                ScriptCommand(0x00A6).I(bikeHandle).Run();
            WriteLog("WARN", "Motor Division HPV-1000 creation failed.");
            g_policeBikeBackupPending = false;
            g_policeBikePreviousBackupVehicleHandle = -1;
            return;
        }

        ScriptCommand(0x0175).I(bikeHandle).F(heading).Run();
        ScriptCommand(0x020A).I(bikeHandle).I(1).Run();
        ScriptCommand(0x0397).I(bikeHandle).I(1).Run();
        int officerHandle = -1;
        ScriptCommand(0x0129).I(bikeHandle).I(kBackupOfficerPedType)
            .I(bikeOfficerPedModel).Out(&officerHandle).Run();
        void* officer = officerHandle >= 0 && g_getPed ? g_getPed(officerHandle) : nullptr;
        if (!officer)
        {
            if (officerHandle >= 0)
                ScriptCommand(0x009B).I(officerHandle).Run();
            ScriptCommand(0x00A6).I(bikeHandle).Run();
            WriteLog("WARN", "Motor Division officer could not be seated on the HPV-1000. bike=%d.", bikeHandle);
            g_policeBikeBackupPending = false;
            g_policeBikePreviousBackupVehicleHandle = -1;
            return;
        }

        GrantBackupAgencyLoadout(officerHandle, BackupAgency::LAPD);
        ApplyBackupCombatProfile(officerHandle, BackupAgency::LAPD);
        g_officers.push_back(officerHandle);
        // The Motor Division rider is tracked independently from the primary
        // response vehicle crew. Adding this ped to g_backupOfficerHandles makes
        // the cruiser seat-readiness gate wait for a motorcycle rider to enter
        // the cruiser, preventing the LAPD crew from ever reaching its exit stage.
        g_policeBikeVehicleHandle = bikeHandle;
        g_policeBikeOfficerHandle = officerHandle;
        g_policeBikeLastOrderMs = 0;
        g_policeBikeLastTarget = {};
        g_policeBikeTargetValid = false;
        g_policeBikeDismountIssued = false;
        g_policeBikeDismounted = false;
        g_policeBikeDismountOrderMs = 0;
        SetMode(OfficerMode::Follow);
        g_policeBikeBackupPending = false;
        g_policeBikeModelRequestAtMs = 0;
        g_policeBikePedModel = kMotorOfficerPedModel;
        g_policeBikePreviousBackupVehicleHandle = -1;
        WriteLog("INFO", "Motor Division HPV-1000 spawned beside the active LAPD cruiser while the primary response is still approaching. officer=%d bike=%d model=%d reference_vehicle=%d.",
            officerHandle, bikeHandle, kPoliceBikeModel, referenceVehicleHandle);
        Toast("Motor Division officer arrived on an HPV-1000.");
    }

    void UpdatePoliceBikeEscort(void* player, uint64_t now)
    {
        if (!player || g_policeBikeVehicleHandle < 0 || g_policeBikeOfficerHandle < 0)
            return;
        void* bike = g_getVehicle ? g_getVehicle(g_policeBikeVehicleHandle) : nullptr;
        void* officer = g_getPed ? g_getPed(g_policeBikeOfficerHandle) : nullptr;
        if (!bike || !officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
        {
            WriteLog("WARN", "Motor Division escort entity is no longer available. officer=%d bike=%d vehicle_valid=%d ped_valid=%d.",
                g_policeBikeOfficerHandle, g_policeBikeVehicleHandle, bike ? 1 : 0, officer ? 1 : 0);
            g_policeBikeVehicleHandle = -1;
            g_policeBikeOfficerHandle = -1;
            g_policeBikeLastOrderMs = 0;
            g_policeBikeTargetValid = false;
            return;
        }

        // Once the officer has completed the arrival dismount, leave the HPV-1000
        // parked and let the officer continue as an ordinary on-foot backup ped.
        if (g_policeBikeDismounted)
            return;

        const int occupiedVehicle = GetPedVehicleHandle(g_policeBikeOfficerHandle);
        if (g_policeBikeDismountIssued)
        {
            if (occupiedVehicle != g_policeBikeVehicleHandle)
            {
                g_policeBikeDismounted = true;
                g_policeBikeDismountIssued = false;
                WriteLog("INFO", "Motor Division officer successfully dismounted after reaching the player. officer=%d bike=%d.",
                    g_policeBikeOfficerHandle, g_policeBikeVehicleHandle);
                Toast("Motor Division officer has arrived and dismounted.");
                return;
            }
            if (!policeai::HasTimedOut(now, g_policeBikeDismountOrderMs, 3500))
                return;
            g_policeBikeDismountIssued = false;
            // Registers the stuck rider; a later timeout places them beside the bike.
            IssueGuardedOfficerExit(g_policeBikeOfficerHandle, g_policeBikeVehicleHandle, now);
            WriteLog("WARN", "Motor Division arrival dismount timed out. Retrying leave-car task. officer=%d bike=%d.",
                g_policeBikeOfficerHandle, g_policeBikeVehicleHandle);
        }
        if (occupiedVehicle != g_policeBikeVehicleHandle)
        {
            if (occupiedVehicle >= 0)
                return;
            g_policeBikeDismounted = true;
            WriteLog("INFO", "Motor Division officer was already on foot at arrival. officer=%d bike=%d.",
                g_policeBikeOfficerHandle, g_policeBikeVehicleHandle);
            return;
        }

        Vec3 bikePosition{};
        ScriptCommand(0x00AA).I(g_policeBikeVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&bikePosition.x))
            .Out(reinterpret_cast<int32_t*>(&bikePosition.y))
            .Out(reinterpret_cast<int32_t*>(&bikePosition.z)).Run();
        const Vec3 playerPosition = PedPosition(player);
        const float distanceSquared = DistanceSquared(bikePosition, playerPosition);
        static uint64_t bikeStoppedSinceMs = 0;
        if (distanceSquared <= 625.0f && ReadVehicleSpeed(g_policeBikeVehicleHandle) < 1.0f)
        {
            if (!bikeStoppedSinceMs || now < bikeStoppedSinceMs)
                bikeStoppedSinceMs = now;
        }
        else
            bikeStoppedSinceMs = 0;
        if (distanceSquared <= 1225.0f)
            SlowForArrival(g_policeBikeVehicleHandle, std::sqrt(distanceSquared), 8.0f);
        if (policeai::ShouldDismountMotorcycleOfficer(distanceSquared,
            g_policeBikeDismounted) ||
            (bikeStoppedSinceMs && now - bikeStoppedSinceMs >= 1200))
        {
            if (!g_policeBikeLastOrderMs ||
                policeai::HasTimedOut(now, g_policeBikeLastOrderMs, 3000))
            {
                ScriptCommand(0x00A9).I(g_policeBikeVehicleHandle).Run();
                g_policeBikeLastOrderMs = now;
                g_policeBikeTargetValid = false;
            }

            // TASK_LEAVE_CAR is the native GTA task used by the existing
            // officer disembark controller. Only issue it after the bike has
            // reached its stop radius, and confirm the seat actually clears.
            if (!g_policeBikeDismountIssued)
            {
                ScriptCommand dismountCommand(0x05CD);
                dismountCommand.I(g_policeBikeOfficerHandle)
                    .I(g_policeBikeVehicleHandle).Run();
                if (dismountCommand.WasAccepted())
                {
                    g_policeBikeDismountIssued = true;
                    g_policeBikeDismountOrderMs = now;
                    WriteLog("INFO", "Motor Division officer reached arrival radius. Native TASK_LEAVE_CAR issued. officer=%d bike=%d distance=%.1f.",
                        g_policeBikeOfficerHandle, g_policeBikeVehicleHandle,
                        std::sqrt(distanceSquared));
                }
            }
            return;
        }

        const float playerHeading = *(float*)((uint8_t*)player + 0x6C4) * 0.0174532925f;
        const float trailingDistance = 6.0f;
        const Vec3 desiredTarget{
            playerPosition.x + std::sin(playerHeading) * trailingDistance,
            playerPosition.y - std::cos(playerHeading) * trailingDistance,
            playerPosition.z
        };
        Vec3 roadTarget{};
        if (!FindSafeVehicleRoadTarget(desiredTarget, roadTarget) &&
            !FindFlexibleBackupRoadTarget(bikePosition, playerPosition, roadTarget))
            return;

        const bool targetMoved = !g_policeBikeTargetValid ||
            DistanceSquared(roadTarget, g_policeBikeLastTarget) >= 12.0f * 12.0f;
        const bool orderDue = !g_policeBikeLastOrderMs ||
            policeai::HasTimedOut(now, g_policeBikeLastOrderMs, 4500);
        if (targetMoved || orderDue)
        {
            ScriptCommand(0x05D1)
                .I(g_policeBikeOfficerHandle).I(g_policeBikeVehicleHandle)
                .F(roadTarget.x).F(roadTarget.y).F(roadTarget.z)
                .F(20.0f).I(0).I(kPoliceBikeModel)
                .I(policeai::kEmergencyDrivingStyle).Run();
            g_policeBikeLastTarget = roadTarget;
            g_policeBikeTargetValid = true;
            g_policeBikeLastOrderMs = now;
            WriteLog("INFO", "Motor Division HPV-1000 following player on GTA road paths. officer=%d bike=%d distance=%.1f target=(%.1f,%.1f,%.1f).",
                g_policeBikeOfficerHandle, g_policeBikeVehicleHandle,
                std::sqrt(distanceSquared), roadTarget.x, roadTarget.y, roadTarget.z);
        }
    }


    bool GetWaterHeightAtCoords(float x, float y, float& waterHeight)
    {
        waterHeight = -1000.0f;
        ScriptCommand(0x092E).F(x).F(y).I(0).Out(reinterpret_cast<int32_t*>(&waterHeight)).Run();
        return std::isfinite(waterHeight) && waterHeight > -999.0f;
    }

    bool FindCoastGuardBoatSpawn(const Vec3& origin, float playerHeading,
        Vec3& spawn, float& spawnHeading)
    {
        constexpr float kPi = 3.14159265358979323846f;
        const float distances[] = {65.0f, 85.0f, 110.0f, 135.0f};
        for (float distance : distances)
        {
            for (int direction = 0; direction < 8; ++direction)
            {
                const float angle = (playerHeading + (float)(direction * 45)) * (kPi / 180.0f);
                const float x = origin.x + std::sin(angle) * distance;
                const float y = origin.y + std::cos(angle) * distance;
                float waterHeight = -1000.0f;
                if (!GetWaterHeightAtCoords(x, y, waterHeight))
                    continue;
                spawn = {x, y, waterHeight};
                const float dx = origin.x - x;
                const float dy = origin.y - y;
                spawnHeading = std::atan2(dx, dy) * (180.0f / kPi);
                if (spawnHeading < 0.0f)
                    spawnHeading += 360.0f;
                return true;
            }
        }
        return false;
    }

    void SpawnCoastGuardPredatorBackup(void* player, uint64_t now)
    {
        if (!player || g_pendingBackup <= 0 || g_backupVehicleHandle >= 0)
            return;
        if (!ScriptCommand(0x0248).I(kPredatorModel).Run())
        {
            if (!g_lastBackupModelRequestMs || now < g_lastBackupModelRequestMs ||
                now - g_lastBackupModelRequestMs >= 1000)
            {
                ScriptCommand(0x0247).I(kPredatorModel).Run();
                g_lastBackupModelRequestMs = now;
            }
            return;
        }
        if (!VehiclePoolHasRoom() || PedPoolFreeSlots() <= kPedPoolKeepFree + 2)
        {
            if (!g_poolWarning)
            {
                Toast("Coast Guard backup is waiting for free game entity slots.");
                g_poolWarning = true;
            }
            return;
        }

        const Vec3 origin = PedPosition(player);
        const float playerHeading = *(float*)((uint8_t*)player + 0x6C4);
        Vec3 spawn{};
        float spawnHeading = 0.0f;
        if (!FindCoastGuardBoatSpawn(origin, playerHeading, spawn, spawnHeading))
        {
            if (!g_poolWarning)
            {
                Toast("No safe water spawn was found for Coast Guard backup. Move farther offshore and call again.");
                WriteLog("WARN", "Coast Guard dispatch is waiting for a valid water spawn near the player.");
                g_poolWarning = true;
            }
            return;
        }

        int boatHandle = -1;
        ScriptCommand(0x00A5).I(kPredatorModel)
            .F(spawn.x).F(spawn.y).F(spawn.z)
            .Out(&boatHandle).Run();
        void* boat = boatHandle >= 0 && g_getVehicle ? g_getVehicle(boatHandle) : nullptr;
        if (!boat)
        {
            if (boatHandle >= 0)
                ScriptCommand(0x00A6).I(boatHandle).Run();
            Toast("Coast Guard Predator could not be created.");
            WriteLog("ERROR", "Coast Guard Predator creation failed. handle=%d spawn=(%.1f,%.1f,%.1f).",
                boatHandle, spawn.x, spawn.y, spawn.z);
            g_pendingBackup = 0;
            return;
        }

        ScriptCommand(0x020A).I(boatHandle).I(1).Run();
        ScriptCommand(0x0175).I(boatHandle).F(spawnHeading).Run();
        ScriptCommand(0x0397).I(boatHandle).I(1).Run();

        int driverHandle = -1;
        ScriptCommand(0x0129).I(boatHandle).I(kBackupOfficerPedType)
            .I(g_backupPedModel).Out(&driverHandle).Run();
        void* driver = driverHandle >= 0 && g_getPed ? g_getPed(driverHandle) : nullptr;
        if (!driver)
        {
            ScriptCommand(0x00A6).I(boatHandle).Run();
            Toast("Coast Guard crew could not be created. Dispatch cancelled.");
            WriteLog("ERROR", "Coast Guard Predator driver creation failed. boat=%d model=%d.",
                boatHandle, g_backupPedModel);
            g_pendingBackup = 0;
            return;
        }

        GrantBackupAgencyLoadout(driverHandle, BackupAgency::LAPD);
        ApplyBackupCombatProfile(driverHandle, BackupAgency::LAPD);
        g_officers.push_back(driverHandle);
        g_backupOfficerHandles.clear();
        g_backupPassengerSeats.clear();
        g_backupOfficerHandles.push_back(driverHandle);

        int created = 1;
        if (GetVehiclePassengerCapacity(boatHandle) > 0 &&
            PedPoolFreeSlots() > kPedPoolKeepFree + 1)
        {
            int passengerHandle = -1;
            ScriptCommand(0x01C8).I(boatHandle).I(kBackupOfficerPedType)
                .I(g_backupPedModel).I(0).Out(&passengerHandle).Run();
            void* passenger = passengerHandle >= 0 && g_getPed ? g_getPed(passengerHandle) : nullptr;
            if (passenger)
            {
                GrantBackupAgencyLoadout(passengerHandle, BackupAgency::LAPD);
                ApplyBackupCombatProfile(passengerHandle, BackupAgency::LAPD);
                g_officers.push_back(passengerHandle);
                g_backupOfficerHandles.push_back(passengerHandle);
                g_backupPassengerSeats.push_back(0);
                ++created;
            }
        }

        // UpdateBackupVehicle selects the water-navigation controller by
        // this model field. The request profile is normally a road cruiser,
        // so explicitly replace it with the actual spawned Predator model.
        g_backupVehicleHandle = boatHandle;
        g_backupVehicleModel = kPredatorModel;
        g_backupDriverHandle = driverHandle;
        g_backupRequestedCount = created;
        g_pendingBackup = 0;
        g_backupSpawnedAtMs = now;
        g_backupArrivalHandled = false;
        g_backupArrivalHandledAtMs = 0;
        g_backupArrivalNodeValid = false;
        g_backupDriveTaskIssued = false;
        g_backupProgressSampleValid = false;
        g_lastBackupOrderMs = 0;
        g_poolWarning = false;
        g_backupOnFootFallbackActive = false;
        g_swatTeamActive = false;
        SetMode(OfficerMode::Follow);
        WriteLog("INFO", "Coast Guard Predator dispatched. boat=%d crew=%d ped_model=%d vehicle_model=%d spawn=(%.1f,%.1f,%.1f).",
            boatHandle, created, g_backupPedModel, kPredatorModel, spawn.x, spawn.y, spawn.z);
        Toast(created == 2
            ? "Coast Guard Predator arrived with two officers."
            : "Coast Guard Predator arrived with its pilot.");
    }

    void UpdateCoastGuardPredatorBoat(void* player, uint64_t now)
    {
        if (!player || g_backupVehicleHandle < 0)
            return;

        const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
        const bool playerInWater = playerHandle >= 0 && ScriptCommand(0x04AD).I(playerHandle).Run();
        const bool playerInBoat = playerHandle >= 0 && ScriptCommand(0x04A7).I(playerHandle).Run();
        const Vec3 origin = PedPosition(player);
        const float heading = *(float*)((uint8_t*)player + 0x6C4) * 0.0174532925f;

        // Approach the nearest safe water point beside the player. This also
        // supports players standing on a shoreline instead of abandoning the
        // response whenever the player is not technically swimming or boating.
        Vec3 target{
            origin.x - std::sin(heading) * 14.0f,
            origin.y + std::cos(heading) * 14.0f,
            origin.z
        };
        float waterHeight = -1000.0f;
        bool targetOnWater = GetWaterHeightAtCoords(target.x, target.y, waterHeight);
        if (!targetOnWater)
        {
            constexpr float kPi = 3.14159265358979323846f;
            const float distances[] = {12.0f, 20.0f, 30.0f, 40.0f};
            for (int direction = 0; direction < 8 && !targetOnWater; ++direction)
            {
                const float angle = heading + (float)(direction * 45) * (kPi / 180.0f);
                for (float distance : distances)
                {
                    const float x = origin.x + std::sin(angle) * distance;
                    const float y = origin.y + std::cos(angle) * distance;
                    if (GetWaterHeightAtCoords(x, y, waterHeight))
                    {
                        target.x = x;
                        target.y = y;
                        targetOnWater = true;
                        break;
                    }
                }
            }
        }

        Vec3 boatPosition{};
        if (!ScriptCommand(0x00AA).I(g_backupVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&boatPosition.x))
            .Out(reinterpret_cast<int32_t*>(&boatPosition.y))
            .Out(reinterpret_cast<int32_t*>(&boatPosition.z)).Run())
            return;

        if (!targetOnWater && (playerInWater || playerInBoat))
        {
            // The player being in water is authoritative even when the SCM
            // water-height query fails for the current streamed cell. Do not
            // stop the Predator in this case. Sail directly to the player's
            // water position and use the boat's known waterline as a safe Z.
            target.x = origin.x;
            target.y = origin.y;
            waterHeight = boatPosition.z;
            target.z = waterHeight;
            targetOnWater = true;
            if (!g_lastBackupOrderMs || now < g_lastBackupOrderMs ||
                now - g_lastBackupOrderMs >= 5000)
                WriteLog("WARN", "Coast Guard water-height query missed the player's active water cell. Using live player coordinates as the Predator waypoint. boat=%d player_in_water=%d player_in_boat=%d.",
                    g_backupVehicleHandle, playerInWater ? 1 : 0, playerInBoat ? 1 : 0);
        }

        if (!targetOnWater)
        {
            // On dry land, keep the Predator at its safe water spawn until a
            // reachable shoreline waypoint is available. A swimming or boating
            // player is handled by the direct-water fallback above.
            if (!g_lastBackupOrderMs || now < g_lastBackupOrderMs ||
                now - g_lastBackupOrderMs >= 2200)
            {
                ScriptCommand(0x02DB).I(g_backupVehicleHandle).F(0.0f).Run();
                ScriptCommand(0x02D4).I(g_backupVehicleHandle).Run();
                g_lastBackupOrderMs = now;
            }
            return;
        }
        target.z = waterHeight;

        const float playerDx = boatPosition.x - origin.x;
        const float playerDy = boatPosition.y - origin.y;
        const float playerDistanceSquared = playerDx * playerDx + playerDy * playerDy;
        const float targetDx = boatPosition.x - target.x;
        const float targetDy = boatPosition.y - target.y;
        const float targetDistanceSquared = targetDx * targetDx + targetDy * targetDy;

        // Stop close to the player or the selected shoreline waypoint. Use
        // horizontal distance because the boat's waterline and the ped's
        // submerged/standing Z coordinates are not the same.
        constexpr float kBoatArrivalRadius = 24.0f;
        constexpr float kBoatTargetArrivalRadius = 12.0f;
        const bool arrived = playerDistanceSquared <= kBoatArrivalRadius * kBoatArrivalRadius ||
            targetDistanceSquared <= kBoatTargetArrivalRadius * kBoatTargetArrivalRadius;
        if (arrived && !g_backupArrivalHandled)
        {
            g_backupArrivalHandled = true;
            g_backupArrivalHandledAtMs = now;
            g_backupTransportMode = BackupTransportMode::PatrolCruiser;
            g_backupChoiceDeadlineAtMs = 0;
            g_backupNextExitTaskAtMs = 0;
            g_backupArrivalExitIssuedHandles.clear();
            g_backupArrivalLeaveAnyCarHandles.clear();
            ScriptCommand(0x02DB).I(g_backupVehicleHandle).F(0.0f).Run();
            ScriptCommand(0x02D4).I(g_backupVehicleHandle).Run();
            g_lastBackupOrderMs = now;
            Toast("Coast Guard Predator has arrived. Officers are disembarking.");
            WriteLog("INFO", "Coast Guard Predator reached its water-side arrival radius. player_distance=%.1f target_distance=%.1f player_in_water=%d player_in_boat=%d. Stopping boat and disembarking crew.",
                std::sqrt(playerDistanceSquared), std::sqrt(targetDistanceSquared),
                playerInWater ? 1 : 0, playerInBoat ? 1 : 0);
        }

        if (g_backupArrivalHandled)
        {
            // Keep the boat stationary while GTA processes the native
            // TASK_LEAVE_ANY_CAR orders. Retry only after a timeout so the
            // controller does not continually replace an active exit task.
            if (!g_lastBackupOrderMs || now < g_lastBackupOrderMs ||
                now - g_lastBackupOrderMs >= 1800)
            {
                ScriptCommand(0x02DB).I(g_backupVehicleHandle).F(0.0f).Run();
                ScriptCommand(0x02D4).I(g_backupVehicleHandle).Run();
                g_lastBackupOrderMs = now;
            }

            void* boat = g_getVehicle ? g_getVehicle(g_backupVehicleHandle) : nullptr;
            if (!boat)
                return;

            bool crewStillAboard = false;
            bool crewTemporarilyUnavailable = false;
            for (int handle : g_backupOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer)
                {
                    crewTemporarilyUnavailable = true;
                    continue;
                }
                if (*(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                    GetPedVehicleHandle(handle) == g_backupVehicleHandle)
                    crewStillAboard = true;
            }

            if (crewStillAboard &&
                (!g_backupNextExitTaskAtMs || now < g_backupNextExitTaskAtMs ||
                 now - g_backupNextExitTaskAtMs >= 4500))
            {
                g_backupArrivalExitIssuedHandles.clear();
                g_backupArrivalLeaveAnyCarHandles.clear();
                IssueBackupArrivalExitTasks(boat);
                g_backupNextExitTaskAtMs = now;
                WriteLog("WARN", "Coast Guard crew exit task refreshed after arrival timeout. boat=%d crew=%zu.",
                    g_backupVehicleHandle, g_backupOfficerHandles.size());
            }

            if (!crewStillAboard && !crewTemporarilyUnavailable)
            {
                const int oldBoatHandle = g_backupVehicleHandle;
                const bool preserveOccupiedBoat = HasExternalVehicleOccupant(oldBoatHandle);
                if (!preserveOccupiedBoat)
                    ScriptCommand(0x00A6).I(oldBoatHandle).Run();
                else
                    WriteLog("INFO", "Coast Guard Predator retained because an external occupant entered it. boat=%d.", oldBoatHandle);

                g_backupVehicleHandle = -1;
                g_backupDriverHandle = -1;
                g_backupVehicleModel = 0;
                g_backupPedModel = kLAPD1Model;
                g_backupAgency = BackupAgency::LAPD;
                g_backupRequestedCount = 0;
                g_backupSpawnedAtMs = 0;
                g_backupArrivalHandled = false;
                g_backupArrivalHandledAtMs = 0;
                g_backupArrivalExitIssuedHandles.clear();
                g_backupArrivalLeaveAnyCarHandles.clear();
                g_backupPassengerSeats.clear();
                g_backupOfficerHandles.clear();
                g_backupNextExitTaskAtMs = 0;
                g_lastBackupOrderMs = 0;
                Toast("Coast Guard officers have disembarked and are ready to assist.");
                WriteLog("INFO", "Coast Guard crew fully disembarked. boat=%d preserved=%d. Officers remain registered as on-foot backup.",
                    oldBoatHandle, preserveOccupiedBoat ? 1 : 0);
            }
            return;
        }

        if (!g_lastBackupOrderMs || now < g_lastBackupOrderMs ||
            now - g_lastBackupOrderMs >= 2600)
        {
            // Keep the tested slower cruise speed and tight water-side
            // waypoint to reduce overshoot and repeated orbiting.
            ScriptCommand(0x02DB).I(g_backupVehicleHandle).F(12.0f).Run();
            ScriptCommand(0x02D3).I(g_backupVehicleHandle)
                .F(target.x).F(target.y).F(target.z).Run();
            g_lastBackupOrderMs = now;
        }
    }

    void UpdateBackupSpawning(void* player, uint64_t now)
    {
        if (!player)
            return;
        UpdatePoliceBikeBackup(player, now);
        UpdatePoliceBikeEscort(player, now);
        if (g_backupOnFootFallbackActive)
        {
            bool livingFallbackOfficer = false;
            bool temporarilyUnavailableOfficer = false;
            for (int handle : g_backupOfficerHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer)
                {
                    temporarilyUnavailableOfficer = true;
                    continue;
                }
                if (*(float*)((uint8_t*)officer + kPedHealth) > 0.0f &&
                    !ScriptCommand(0x0118).I(handle).Run())
                {
                    livingFallbackOfficer = true;
                    break;
                }
            }
            if ((livingFallbackOfficer || temporarilyUnavailableOfficer) &&
                g_backupRequestQueue.empty())
                return;
            g_backupOnFootFallbackActive = false;
            g_backupOfficerHandles.clear();
            g_backupRequestedCount = 0;
            g_backupSpawnedAtMs = 0;
            WriteLog("INFO", "On-foot backup detail ended because no dispatched officers remain alive.");
        }
        if (g_pendingBackup <= 0 && g_backupVehicleHandle < 0 &&
            !g_backupRequestQueue.empty())
        {
            const BackupRequest request = g_backupRequestQueue.front();
            g_backupRequestQueue.pop_front();
            g_pendingBackup = request.requestedCount;
            g_backupDispatchStartedAtMs = now;
            g_backupDispatchType = request.dispatchType;
            // SWAT now uses the same ground-response path as other agencies.
            // Four model-285 officers ride in an Enforcer (model 427).
            g_backupRequestedCount = request.agency == BackupAgency::SWAT ? 4 : request.requestedCount;
            g_backupAgency = request.agency;
            g_backupIsHelicopter = false;
            g_swatDeploymentPending = false;
            const int cityId = GetCityIdAtPosition(PedPosition(player));
            const policeai::LAPDBackupDispatchProfile lapdDispatchProfile =
                policeai::GetLAPDBackupDispatchProfile(g_backupDispatchType, cityId);
            if (request.agency == BackupAgency::LAPD)
                WriteLog("INFO", "Selected LAPD response. dispatch_type=%d city_id=%d ped_model=%d vehicle_model=%d officers=%d.",
                    (int)g_backupDispatchType, cityId, lapdDispatchProfile.pedModel,
                    lapdDispatchProfile.vehicleModel, lapdDispatchProfile.officerCount);
            g_backupPedModel = request.agency == BackupAgency::SWAT ? 285 :
                request.agency == BackupAgency::FBI ? 286 :
                request.agency == BackupAgency::Military ? kMilitarySoldierModel : lapdDispatchProfile.pedModel;
            g_backupVehicleModel = request.agency == BackupAgency::SWAT ? 427 :
                request.agency == BackupAgency::FBI ? 490 :
                request.agency == BackupAgency::Military ? kMilitaryPatriotModel : lapdDispatchProfile.vehicleModel;
            g_lastBackupModelRequestMs = 0;
            g_lastBackupOrderMs = 0;
            g_backupSpawnedAtMs = 0;
            g_backupArrivalHandled = false;
            g_backupArrivalHandledAtMs = 0;
            g_backupArrivalNodeValid = false;
            g_backupAlternateRouteActive = false;
            g_backupRouteBlocked = false;
            g_backupDriveTaskIssued = false;
            g_backupProgressSampleValid = false;
            g_backupLastProgressSampleMs = 0;
            g_backupStalledSinceMs = 0;
            g_backupStallRecoveryCount = 0;
            g_backupTransportMode = BackupTransportMode::AwaitingChoice;
            g_backupChoiceDeadlineAtMs = 0;
            g_backupPatrolWanderIssued = false;
            g_backupArrivalExitIssuedHandles.clear();
            g_backupArrivalLeaveAnyCarHandles.clear();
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
            g_followMovementStates.clear();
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

        // Model streaming, pool pressure, or an unavailable spawn location must
        // not leave a queued backup request pending forever. Mission/cutscene
        // pauses do not consume this timeout because UpdatePoliceAI is suspended.
        if (policeai::ShouldTimeoutPendingBackupDispatch(
                now, g_backupDispatchStartedAtMs,
                g_pendingBackup > 0, g_backupVehicleHandle >= 0))
        {
            WriteLog("WARN", "Pending backup dispatch timed out before a response unit could be created. agency=%d dispatch_type=%d pending=%d elapsed_ms=%llu. Releasing the dispatch slot.",
                (int)g_backupAgency, (int)g_backupDispatchType, g_pendingBackup,
                (unsigned long long)(now - g_backupDispatchStartedAtMs));
            Toast("Police backup could not be dispatched. Please request again.");
            g_pendingBackup = 0;
            g_backupDispatchStartedAtMs = 0;
            g_backupReplacementQueued = false;
            g_backupIsHelicopter = false;
            g_swatDeploymentPending = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            return;
        }
        if (!PedPoolHasRoom())
        {
            if (!g_poolWarning)
            {
                Toast("Police AI: not enough pedestrian space for backup officers.");
                g_poolWarning = true;
            }
            return;
        }

        const bool playerInsideInterior = *(int8_t*)((uint8_t*)player + kPedArea) != 0;
        // LAPD backup may adopt a nearby patrol cruiser only in the exterior world.
        if (!playerInsideInterior && g_backupAgency == BackupAgency::LAPD &&
            g_backupDispatchType != policeai::LAPDBackupDispatchType::CoastGuard &&
            !g_backupIsHelicopter && AdoptPatrolCruiser(player, now))
            return;

        if (!ScriptCommand(0x0248).I(g_backupPedModel).Run())
        {
            if (now - g_lastBackupModelRequestMs >= 1000)
            {
                ScriptCommand(0x0247).I(g_backupPedModel).Run();
                g_lastBackupModelRequestMs = now;
            }
            return;
        }
        // Stream every agency's firearm before creating its officers. FBI agents
        // use MP5 weapon type 29, whose model 353 must be resident or the weapon
        // can fire invisibly when GTA has not streamed its world model yet.
        const int requiredWeaponModel = g_backupAgency == BackupAgency::FBI ? kMp5WeaponModel :
            g_backupAgency == BackupAgency::SWAT ? kMicroSmgWeaponModel :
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

        if (g_backupDispatchType == policeai::LAPDBackupDispatchType::CoastGuard)
        {
            SpawnCoastGuardPredatorBackup(player, now);
            return;
        }

        const Vec3 origin = PedPosition(player);
        const float playerHeading = *(float*)((uint8_t*)player + 0x6C4);
        // Interior coordinates do not have a usable exterior road network.
        // Spawn the team locally on foot rather than rejecting the request.
        if (!g_backupIsHelicopter && playerInsideInterior)
        {
            SpawnBackupOfficersOnFoot(player, now);
            return;
        }
        Vec3 spawn{};
        float spawnHeading = 0.0f;
        const bool spawnFound = g_backupIsHelicopter
            ? FindBackupHelicopterSpawn(origin, playerHeading, spawn, spawnHeading)
            : FindBackupRoadSpawn(origin, playerHeading, spawn, spawnHeading);
        if (!spawnFound && !g_backupIsHelicopter)
        {
            SpawnBackupOfficersOnFoot(player, now);
            return;
        }
        if (!spawnFound)
        {
            Toast("No safe off-screen air spawn was found. Move to an open area and request SWAT again.");
            g_pendingBackup = 0;
            g_swatDeploymentPending = false;
            g_backupIsHelicopter = false;
            g_backupAgency = BackupAgency::LAPD;
            g_backupRequestedCount = 0;
            WriteLog("WARN", "Backup dispatch cancelled because no valid off-screen helicopter spawn was found.");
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
        if (!VehiclePoolHasRoom())
        {
            if (!g_backupIsHelicopter)
            {
                SpawnBackupOfficersOnFoot(player, now);
                return;
            }
            if (!g_poolWarning)
            {
                Toast("Police AI: not enough vehicle space for helicopter backup.");
                g_poolWarning = true;
            }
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
        g_backupVehicleMissingSinceMs = 0;
        g_backupLastKnownVehiclePosition = spawn;
        g_backupLastKnownVehiclePositionValid = true;
        g_backupReplacementQueued = false;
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
        g_backupArrivalNodePlayerPosition = origin;
        g_backupDriveTaskIssued = false;
        g_backupProgressSampleValid = false;
        g_backupLastProgressSampleMs = 0;
        g_backupStalledSinceMs = 0;
        g_backupStallRecoveryCount = 0;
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
        else if (g_backupDispatchType == policeai::LAPDBackupDispatchType::RuralSheriff)
            Toast(created == 2 ? "Two County Sheriff deputies are responding in a Ranger."
                : created == 3 ? "Three County Sheriff deputies are responding in a Ranger."
                : "Four County Sheriff deputies are responding in a Ranger.");
        else
            Toast(created == 2
                ? "Two LAPD officers are responding in a patrol car."
                : created == 3
                    ? "Three LAPD officers are responding in a police vehicle."
                    : "Four LAPD officers are responding in a police vehicle.");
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
            if (!g_backupVehicleMissingSinceMs)
            {
                g_backupVehicleMissingSinceMs = now;
                WriteLog("WARN", "Backup vehicle handle no longer resolves. Waiting briefly to distinguish destruction from a transient pool/streaming gap. vehicle=%d model=%d arrived=%d.",
                    g_backupVehicleHandle, g_backupVehicleModel,
                    g_backupArrivalHandled ? 1 : 0);
                return;
            }

            const bool missingLongEnough = now >= g_backupVehicleMissingSinceMs &&
                now - g_backupVehicleMissingSinceMs >=
                    policeai::kMissingResponseVehicleGraceMs;
            const bool nearbyToLastPosition = g_backupLastKnownVehiclePositionValid &&
                DistanceSquared(PedPosition(player), g_backupLastKnownVehiclePosition) <= 40000.0f;
            const bool eligibleGroundReplacement =
                policeai::ShouldReplaceMissingGroundVehicle(now,
                    g_backupVehicleMissingSinceMs, nearbyToLastPosition,
                    g_backupArrivalHandled,
                    g_backupIsHelicopter || g_backupVehicleModel == kPredatorModel);
            if (!eligibleGroundReplacement)
            {
                // If the player is far from the last known vehicle position,
                // retain the handle and crew state. This is likely streaming,
                // not proof that the vehicle was destroyed.
                if (!missingLongEnough || !g_backupLastKnownVehiclePositionValid ||
                    !nearbyToLastPosition)
                    return;
            }
            else if (eligibleGroundReplacement)
            {
                g_backupOnFootFallbackActive = true;
            }
            if (eligibleGroundReplacement && !g_backupReplacementQueued &&
                g_backupRequestQueue.size() < 8)
            {
                const BackupAgency replacementAgency = g_backupAgency;
                const policeai::LAPDBackupDispatchType replacementType = g_backupDispatchType;
                const int replacementCount = replacementAgency == BackupAgency::SWAT ? 4 :
                    replacementAgency == BackupAgency::FBI ? 3 :
                    replacementAgency == BackupAgency::Military ? 8 :
                    std::max(2, g_backupRequestedCount);
                const bool alreadyQueued = std::any_of(
                    g_backupRequestQueue.begin(), g_backupRequestQueue.end(),
                    [replacementAgency, replacementType](const BackupRequest& request)
                    {
                        return request.agency == replacementAgency &&
                            request.dispatchType == replacementType;
                    });
                if (!alreadyQueued)
                {
                    g_backupRequestQueue.push_front(
                        {replacementAgency, replacementCount, replacementType});
                    g_backupReplacementQueued = true;
                    g_backupOnFootFallbackActive = true;
                    WriteLog("WARN", "Ground response vehicle appears destroyed near the active scene. Queued one replacement unit while preserving surviving officers on foot. agency=%d dispatch_type=%d survivors_tracked=%zu last_position=(%.1f,%.1f,%.1f).",
                        (int)replacementAgency, (int)replacementType,
                        g_backupOfficerHandles.size(),
                        g_backupLastKnownVehiclePosition.x,
                        g_backupLastKnownVehiclePosition.y,
                        g_backupLastKnownVehiclePosition.z);
                    Toast("Police backup vehicle destroyed. A replacement unit is responding.");
                }
            }

            if (eligibleGroundReplacement)
            {
                g_backupVehicleHandle = -1;
                g_backupDriverHandle = -1;
                g_backupVehicleModel = 0;
                g_backupPedModel = kLAPD1Model;
                g_backupAgency = BackupAgency::LAPD;
                g_backupRequestedCount = 0;
                g_backupSpawnedAtMs = 0;
                g_backupArrivalHandled = false;
                g_backupArrivalHandledAtMs = 0;
                g_backupArrivalNodeValid = false;
                g_backupDriveTaskIssued = false;
                g_backupProgressSampleValid = false;
                g_backupLastProgressSampleMs = 0;
                g_backupStalledSinceMs = 0;
                g_backupStallRecoveryCount = 0;
                g_backupPatrolWanderIssued = false;
                g_backupPassengerSeats.clear();
                g_backupArrivalExitIssuedHandles.clear();
                g_backupArrivalLeaveAnyCarHandles.clear();
                g_backupVehicleMissingSinceMs = 0;
                g_backupLastKnownVehiclePositionValid = false;
                return;
            }

            WriteLog("WARN", "Native backup vehicle became unavailable after arrival or without a safe replacement condition. Releasing vehicle tracking while preserving surviving officers.");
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
            g_backupProgressSampleValid = false;
            g_backupLastProgressSampleMs = 0;
            g_backupStalledSinceMs = 0;
            g_backupStallRecoveryCount = 0;
            g_backupPatrolWanderIssued = false;
            for (int handle : g_backupRappelHandles)
            {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (officer && *(float*)((uint8_t*)officer + kPedHealth) > 0.0f)
                    g_officers.push_back(handle);
            }
            g_backupRappelHandles.clear();
            g_backupArrivalExitIssuedHandles.clear();
            g_backupArrivalLeaveAnyCarHandles.clear();
            g_backupRappelReleaseAtMs = 0;
            g_backupOfficerHandles.clear();
            g_backupPassengerSeats.clear();
            return;
        }

        g_backupVehicleMissingSinceMs = 0;
        if (g_backupVehicleModel == kPredatorModel)
        {
            UpdateCoastGuardPredatorBoat(player, now);
            return;
        }

        // Keep a ground-response heartbeat before any route/arrival early return.
        // This reveals whether the update loop is still reaching the cruiser after spawn.
        if (!g_backupIsHelicopter)
        {
            static uint64_t lastGroundBackupHeartbeatMs = 0;
            if (!lastGroundBackupHeartbeatMs || now < lastGroundBackupHeartbeatMs ||
                now - lastGroundBackupHeartbeatMs >= 5000)
            {
                lastGroundBackupHeartbeatMs = now;
                Vec3 heartbeatPosition{};
                ScriptCommand(0x00AA).I(g_backupVehicleHandle)
                    .Out(reinterpret_cast<int32_t*>(&heartbeatPosition.x))
                    .Out(reinterpret_cast<int32_t*>(&heartbeatPosition.y))
                    .Out(reinterpret_cast<int32_t*>(&heartbeatPosition.z)).Run();
                g_backupLastKnownVehiclePosition = heartbeatPosition;
                g_backupLastKnownVehiclePositionValid = true;
                g_backupVehicleMissingSinceMs = 0;
                WriteLog("INFO", "Ground backup update heartbeat. vehicle=%d model=%d driver=%d expected_driver=%d player_area=%d position=(%.1f,%.1f,%.1f) node_valid=%d route_blocked=%d drive_task=%d arrival_handled=%d retry_due=%d.",
                    g_backupVehicleHandle, g_backupVehicleModel,
                    GetVehicleDriverHandle(g_backupVehicleHandle), g_backupDriverHandle,
                    *(int8_t*)((uint8_t*)player + kPedArea),
                    heartbeatPosition.x, heartbeatPosition.y, heartbeatPosition.z,
                    g_backupArrivalNodeValid ? 1 : 0, g_backupRouteBlocked ? 1 : 0,
                    g_backupDriveTaskIssued ? 1 : 0, g_backupArrivalHandled ? 1 : 0,
                    (!g_backupDriveCommandLastAttemptMs || now < g_backupDriveCommandLastAttemptMs ||
                        now - g_backupDriveCommandLastAttemptMs >= 1500) ? 1 : 0);
            }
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
                g_backupProgressSampleValid = false;
                g_backupLastProgressSampleMs = 0;
                g_backupStalledSinceMs = 0;
                g_backupStallRecoveryCount = 0;
                g_backupOfficerHandles.clear();
                g_backupRappelHandles.clear();
                g_backupPassengerSeats.clear();
                g_backupArrivalExitIssuedHandles.clear();
                g_backupArrivalLeaveAnyCarHandles.clear();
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
                    IssueAdaptiveFollowOrder(handle, playerHandle, now);
                    WriteLog("INFO", "Released fully landed SWAT officer %d to walk alongside the player. Micro SMG selected.", handle);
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
                g_followMovementStates.clear();
                g_protectTaskIssuedHandles.clear();
                g_protectTaskIssuedAtMs.clear();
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
                    if (IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle))
                    {
                        // Keep the vehicle stationary and let the staged native
                        // exit tasks finish. Never set a seated ped's coordinates
                        // as a substitute for a verified vehicle exit.
                        everyoneOut = false;
                    }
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
                    g_backupProgressSampleValid = false;
                    g_backupLastProgressSampleMs = 0;
                    g_backupStalledSinceMs = 0;
                    g_backupStallRecoveryCount = 0;
                    g_backupOfficerHandles.clear();
                    g_backupPassengerSeats.clear();
                    g_backupArrivalExitIssuedHandles.clear();
                    g_backupArrivalLeaveAnyCarHandles.clear();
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
            g_backupProgressSampleValid = false;
            g_backupLastProgressSampleMs = 0;
            g_backupStalledSinceMs = 0;
            g_backupStallRecoveryCount = 0;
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
        if (now - g_lastBackupEntryRetryMs >= 2500)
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
        int confirmedInsideCount = 0;
        for (int handle : g_backupOfficerHandles)
        {
            void* officer = g_getPed ? g_getPed(handle) : nullptr;
            if (!officer)
            {
                allInside = false;
                WriteLog("WARN", "Ground backup dispatch is waiting for a tracked officer entity. officer=%d vehicle=%d.",
                    handle, g_backupVehicleHandle);
                break;
            }
            if (*(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;

            // CPed's cached vehicle pointer can temporarily be null even while
            // GTA's script vehicle query still reports the officer seated.
            // Do not block the cruiser arrival controller on that transient
            // pointer state. Use GTA's own IS_CHAR_IN_ANY_CAR / GET_CAR_CHAR_IS_USING
            // query, matching the checks used by the staged dismount controller.
            const bool confirmedInResponseVehicle =
                IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle);
            if (!confirmedInResponseVehicle)
            {
                allInside = false;
                WriteLog("WARN", "Ground backup dispatch is waiting for officer seat registration. officer=%d vehicle=%d ped_vehicle_pointer=%d in_vehicle_flag=%d.",
                    handle, g_backupVehicleHandle, GetPedVehicleHandle(handle),
                    IsInVehicle(officer) ? 1 : 0);
                break;
            }
            ++confirmedInsideCount;
        }
        if (!allInside || confirmedInsideCount == 0)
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
            TrackNativeSwatRappellers(helicopterPosition, PedPosition(player), now);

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

        // Never send a response cruiser into an interior. Keep its route on
        // the nearest GTA road node and allow the crew to dismount there.
        const bool playerInInterior = *(int8_t*)((uint8_t*)player + kPedArea) != 0;
        const Vec3 currentPlayerPosition = PedPosition(player);
        if ((g_backupAlternateRouteActive || g_backupRouteBlocked) &&
            DistanceSquared(currentPlayerPosition, g_backupAlternateRoutePlayerPosition) > 400.0f)
        {
            g_backupAlternateRouteActive = false;
            g_backupRouteBlocked = false;
            WriteLog("INFO", "Player moved more than 20 metres. Releasing the previous alternate or blocked road approach.");
        }
        Vec3 arrivalNode{};
        float arrivalHeading = 0.0f;
        // Keep the arrival waypoint stable for the entire response. Re-selecting
        // the nearest road node every update can move the arrival gate away from
        // the coordinate the driver is already following. The route command is
        // only replaced for a meaningful player move, not for small node-search
        // fluctuations while the cruiser is approaching.
        const bool playerMovedFromArrivalAnchor = g_backupArrivalNodeValid &&
            DistanceSquared(currentPlayerPosition, g_backupArrivalNodePlayerPosition) > 400.0f;
        if (!g_backupAlternateRouteActive &&
            (!g_backupArrivalNodeValid || playerMovedFromArrivalAnchor) &&
            FindClosestBackupRoadNode(currentPlayerPosition, arrivalNode, arrivalHeading, 18.0f))
        {
            const bool replacingArrivalTarget = g_backupArrivalNodeValid;
            g_backupArrivalNode = arrivalNode;
            g_backupArrivalNodeValid = true;
            g_backupArrivalNodePlayerPosition = currentPlayerPosition;
            if (replacingArrivalTarget)
            {
                g_backupDriveTaskIssued = false;
                g_backupDriveCommandLastAttemptMs = 0;
                g_backupProgressSampleValid = false;
                g_backupLastProgressSampleMs = 0;
                g_backupStalledSinceMs = 0;
                WriteLog("INFO", "Backup cruiser arrival waypoint refreshed after the player moved more than 20 metres. vehicle=%d node=(%.1f,%.1f,%.1f) player=(%.1f,%.1f,%.1f).",
                    g_backupVehicleHandle, arrivalNode.x, arrivalNode.y, arrivalNode.z,
                    currentPlayerPosition.x, currentPlayerPosition.y, currentPlayerPosition.z);
            }
        }
        if (!g_backupArrivalNodeValid)
            return;

        // Keep a cruiser stopped when every nearby alternate approach failed.
        // Do not restore its cruise speed on the next 120 ms tick and resume
        // pushing into the same wall. A substantial player move unlocks routing.
        if (g_backupRouteBlocked)
        {
            ScriptCommand(0x00AD).I(g_backupVehicleHandle).F(0.0f).Run();
            return;
        }

        // Read the actual vehicle coordinates through GTA's native opcode.
        // A pedestrian memory offset is not a safe way to read CVehicle position.
        Vec3 vehiclePosition{};
        ScriptCommand(0x00AA)
            .I(g_backupVehicleHandle)
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.x))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.y))
            .Out(reinterpret_cast<int32_t*>(&vehiclePosition.z))
            .Run();
        {
            int playerHandle = -1, playerVehicle = -1, playerModel = 0, playerDriver = -1;
            bool onBike = false;
            if (g_backupTransportMode != BackupTransportMode::RideWithPlayer &&
                ResolvePlayerOccupiedVehicle(player, playerHandle, playerVehicle,
                    playerModel, playerDriver, onBike) &&
                playerVehicle != g_backupVehicleHandle &&
                DistanceSquared(vehiclePosition, PedPosition(player)) <= 1600.0f)
            {
                if (std::none_of(g_backupOfficerHandles.begin(),
                        g_backupOfficerHandles.end(), IsRemoteSquadOfficer))
                {
                    EscortWithDispatchCar(now);
                    return;
                }
                // Mixed crew: arrive normally so remote squads can get out;
                // local officers then take cruisers and follow.
                g_convoyModeActive = true;
                g_convoyForceAll = true;
            }
        }
        // The road node can be out of reach (player off road, traffic). Also
        // arrive when the cruiser is right by the player, or sits stopped near.
        const int localHandle = g_getPedRef ? g_getPedRef(player) : -1;
        const bool playerOnFoot = localHandle >= 0 && GetPedVehicleHandle(localHandle) < 0;
        Vec3 playerArrivalPosition = PedPosition(player);
        if (!playerOnFoot && localHandle >= 0)
        {
            const int playerVehicleHandle = GetPedVehicleHandle(localHandle);
            if (playerVehicleHandle >= 0 && g_getVehicle && g_getVehicle(playerVehicleHandle))
            {
                // A seated player's ped position is offset inside the vehicle.
                // Measure arrival against the actual vehicle center instead.
                ScriptCommand(0x00AA)
                    .I(playerVehicleHandle)
                    .Out(reinterpret_cast<int32_t*>(&playerArrivalPosition.x))
                    .Out(reinterpret_cast<int32_t*>(&playerArrivalPosition.y))
                    .Out(reinterpret_cast<int32_t*>(&playerArrivalPosition.z))
                    .Run();
            }
        }
        const float playerDistanceSq = DistanceSquared(vehiclePosition, playerArrivalPosition);

        // Trace every stage of the ground-car dispatch. The previous reports
        // showed vehicle creation but no arrival event, so distinguish a route
        // that never reaches its arrival gate from a failed seat-exit task.
        static uint64_t lastGroundBackupDiagnosticMs = 0;
        if (!lastGroundBackupDiagnosticMs || now < lastGroundBackupDiagnosticMs ||
            now - lastGroundBackupDiagnosticMs >= 5000)
        {
            lastGroundBackupDiagnosticMs = now;
            int occupiedByExpectedVehicle = 0;
            int inAnyCar = 0;
            int liveOfficers = 0;
            for (int handle : g_backupOfficerHandles)
            {
                if (handle < 0 || !g_getPed)
                    continue;
                void* officer = g_getPed(handle);
                if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                    continue;
                ++liveOfficers;
                if (ScriptCommand(0x00DF).I(handle).Run())
                    ++inAnyCar;
                if (IsPedInSpecificVehicleScript(handle, g_backupVehicleHandle))
                    ++occupiedByExpectedVehicle;
            }
            WriteLog("INFO", "Ground backup dispatch diagnostic. vehicle=%d model=%d player_area=%d driver=%d expected_driver=%d speed=%.2f player_distance=%.1f node_distance=%.1f arrival_handled=%d drive_task=%d node_valid=%d route_blocked=%d officers_live=%d in_any_car=%d in_response_vehicle=%d transport_mode=%d.",
                g_backupVehicleHandle, g_backupVehicleModel, playerInInterior ? 1 : 0,
                GetVehicleDriverHandle(g_backupVehicleHandle), g_backupDriverHandle,
                ReadVehicleSpeed(g_backupVehicleHandle), std::sqrt(playerDistanceSq),
                std::sqrt(DistanceSquared(vehiclePosition, g_backupArrivalNode)),
                g_backupArrivalHandled ? 1 : 0, g_backupDriveTaskIssued ? 1 : 0,
                g_backupArrivalNodeValid ? 1 : 0, g_backupRouteBlocked ? 1 : 0,
                liveOfficers, inAnyCar, occupiedByExpectedVehicle,
                (int)g_backupTransportMode);
        }

        static uint64_t stoppedNearSinceMs = 0;
        if (playerDistanceSq <= 1225.0f)
            SlowForArrival(g_backupVehicleHandle, std::sqrt(playerDistanceSq), playerOnFoot ? 8.0f : 12.0f);
        if (playerDistanceSq <= 625.0f && ScriptCommand(0x01C1).I(g_backupVehicleHandle).Run())
        {
            if (!stoppedNearSinceMs || now < stoppedNearSinceMs)
                stoppedNearSinceMs = now;
        }
        else
            stoppedNearSinceMs = 0;
        // Vehicle responses get a wider arrival radius so GTA's road task does
        // not keep circling an awkward road-node coordinate beside the player.
        const float vehicleToRoadNodeDistance =
            std::sqrt(DistanceSquared(vehiclePosition, g_backupArrivalNode));
        const bool reachedRoadNode = vehicleToRoadNodeDistance <= 12.0f;
        const float playerToRoadNodeDistance =
            std::sqrt(DistanceSquared(currentPlayerPosition, g_backupArrivalNode));
        // Keep this decision trace adjacent to the actual arrival predicate.
        // It distinguishes a stale/moving waypoint from an arrival branch that
        // is reached but whose exit tasks fail later.
        static uint64_t lastArrivalGateTraceMs = 0;
        if (!lastArrivalGateTraceMs || now < lastArrivalGateTraceMs ||
            now - lastArrivalGateTraceMs >= 2000)
        {
            lastArrivalGateTraceMs = now;
            WriteLog("INFO", "Backup cruiser arrival gate trace. vehicle=%d driver=%d expected_driver=%d driver_seated=%d player_on_foot=%d player_area=%d vehicle_to_node=%.2f player_to_node=%.2f vehicle_to_player=%.2f node=(%.1f,%.1f,%.1f) vehicle=(%.1f,%.1f,%.1f) reached_node=%d arrival_handled=%d route_blocked=%d.",
                g_backupVehicleHandle, GetVehicleDriverHandle(g_backupVehicleHandle),
                g_backupDriverHandle,
                GetVehicleDriverHandle(g_backupVehicleHandle) == g_backupDriverHandle ? 1 : 0,
                playerOnFoot ? 1 : 0, playerInInterior ? 1 : 0,
                vehicleToRoadNodeDistance, playerToRoadNodeDistance,
                std::sqrt(playerDistanceSq),
                g_backupArrivalNode.x, g_backupArrivalNode.y, g_backupArrivalNode.z,
                vehiclePosition.x, vehiclePosition.y, vehiclePosition.z,
                reachedRoadNode ? 1 : 0, g_backupArrivalHandled ? 1 : 0,
                g_backupRouteBlocked ? 1 : 0);
        }
        // FindClosestBackupRoadNode already limits the selected waypoint to a
        // safe GTA car-path node near the player. Requiring the cruiser to be
        // within a second, tighter 15m player radius can strand it permanently
        // at a valid node on the edge of that search radius. Reaching the
        // selected node is itself a valid roadside arrival and dismount point.
        if (reachedRoadNode ||
            (!playerInInterior && policeai::IsWithinBackupArrivalPlayerRadius(playerOnFoot, playerDistanceSq)) ||
            (!playerInInterior && stoppedNearSinceMs && now - stoppedNearSinceMs >= 5000))
        {
            stoppedNearSinceMs = 0;
            ScriptCommand(0x00A9).I(g_backupVehicleHandle).Run(); // end the drive
            ScriptCommand(0x00AD).I(g_backupVehicleHandle).F(0.0f).Run();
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
            WriteLog("INFO", "Backup cruiser reached arrival node. transport_mode=%s player_to_road_node=%.1f player_to_vehicle=%.1f.", transportName,
                playerToRoadNodeDistance, std::sqrt(playerDistanceSq));
            return;
        }

        // Dispatch only after every officer has completed native seat entry.
        // GTA's AVOID_CARS style steers around traffic rather than ploughing through it.
        Vec3 target = g_backupArrivalNode;
        float remainingDistanceSquared = DistanceSquared(vehiclePosition, target);
        bool stalledRecoveryDue = false;
        if (!g_backupProgressSampleValid || now < g_backupLastProgressSampleMs ||
            now - g_backupLastProgressSampleMs >= 1500)
        {
            if (g_backupProgressSampleValid && remainingDistanceSquared > 625.0f)
            {
                const float progressSquared = DistanceSquared(vehiclePosition, g_backupLastProgressPosition);
                if (progressSquared < 4.0f)
                {
                    if (!g_backupStalledSinceMs)
                        g_backupStalledSinceMs = now;
                    stalledRecoveryDue = policeai::ShouldRecoverStalledResponseVehicle(
                        now, g_backupStalledSinceMs, remainingDistanceSquared, progressSquared);
                }
                else
                {
                    g_backupStalledSinceMs = 0;
                    g_backupStallRecoveryCount = 0;
                }
            }
            else
                g_backupStalledSinceMs = 0;
            g_backupLastProgressPosition = vehiclePosition;
            g_backupLastProgressSampleMs = now;
            g_backupProgressSampleValid = true;
        }
        if (stalledRecoveryDue)
        {
            Vec3 alternateNode{};
            float alternateHeading = 0.0f;
            if (FindAlternateBackupRoadNode(vehiclePosition, currentPlayerPosition,
                    g_backupArrivalNode, alternateNode, alternateHeading))
            {
                g_backupArrivalNode = alternateNode;
                g_backupArrivalNodePlayerPosition = currentPlayerPosition;
                g_backupAlternateRouteActive = true;
                g_backupAlternateRoutePlayerPosition = currentPlayerPosition;
                ++g_backupStallRecoveryCount;
                target = alternateNode;
                remainingDistanceSquared = DistanceSquared(vehiclePosition, target);
                g_backupStalledSinceMs = 0;
                g_backupRouteBlocked = false;
                g_backupProgressSampleValid = false;
                WriteLog("WARN", "Backup cruiser stalled on its first approach. Selected a different nearby GTA road node instead of repeatedly forcing the same route. vehicle=%d old_target=(%.1f,%.1f,%.1f) alternate=(%.1f,%.1f,%.1f) player=(%.1f,%.1f,%.1f).",
                    g_backupVehicleHandle, g_backupLastDriveTarget.x, g_backupLastDriveTarget.y,
                    g_backupLastDriveTarget.z, alternateNode.x, alternateNode.y,
                    alternateNode.z, currentPlayerPosition.x, currentPlayerPosition.y,
                    currentPlayerPosition.z);
            }
            else
            {
                // No alternate approach node was found. Hold the vehicle rather
                // than reissuing the same blocked route and letting it keep
                // pushing into a wall. A meaningful player move unlocks retry.
                ScriptCommand(0x00AD).I(g_backupVehicleHandle).F(0.0f).Run();
                g_backupRouteBlocked = true;
                g_backupAlternateRoutePlayerPosition = currentPlayerPosition;
                g_backupStalledSinceMs = now;
                ++g_backupStallRecoveryCount;
                WriteLog("ERROR", "Backup cruiser cannot find an alternate nearby road approach. Holding position instead of ramming the obstruction. vehicle=%d target=(%.1f,%.1f,%.1f) player=(%.1f,%.1f,%.1f) attempts=%d.",
                    g_backupVehicleHandle, target.x, target.y, target.z,
                    currentPlayerPosition.x, currentPlayerPosition.y,
                    currentPlayerPosition.z, g_backupStallRecoveryCount);
                return;
            }
        }
        const bool routeChanged = !g_backupDriveTaskIssued ||
            DistanceSquared(target, g_backupLastDriveTarget) > 625.0f;
        const bool driveRetryDue = !g_backupDriveCommandLastAttemptMs ||
            now < g_backupDriveCommandLastAttemptMs || now - g_backupDriveCommandLastAttemptMs >= 1500;
        if (routeChanged && driveRetryDue)
        {
            const float taskSpeed = g_backupStallRecoveryCount > 0
                ? g_settings.stallRecoverySpeed : g_settings.emergencyCruiseSpeed;
            ScriptCommand driveCommand(0x05D1);
            driveCommand.I(g_backupDriverHandle)
                .I(g_backupVehicleHandle)
                .F(target.x)
                .F(target.y)
                .F(target.z)
                .F(taskSpeed)
                .I(0)
                .I(g_backupVehicleModel)
                .I(policeai::kEmergencyDrivingStyle)
                .Run(); // TASK_CAR_DRIVE_TO_COORD, model argument is required
            const bool driveCommandAccepted = driveCommand.WasAccepted();
            g_backupDriveCommandLastAttemptMs = now;
            g_backupDriveTaskIssued = driveCommandAccepted;
            g_lastBackupOrderMs = now;
            if (driveCommandAccepted)
            {
                g_backupLastDriveTarget = target;
                WriteLog("INFO", "Backup cruiser TASK_CAR_DRIVE_TO_COORD accepted. vehicle=%d driver=%d target=(%.1f,%.1f,%.1f) speed=%.1f recovery=%d.",
                    g_backupVehicleHandle, g_backupDriverHandle, target.x, target.y,
                    target.z, taskSpeed, g_backupStallRecoveryCount);
            }
            else
            {
                WriteLog("WARN", "Backup cruiser TASK_CAR_DRIVE_TO_COORD was not accepted. Will retry. vehicle=%d driver=%d target=(%.1f,%.1f,%.1f) model=%d speed=%.1f.",
                    g_backupVehicleHandle, g_backupDriverHandle, target.x, target.y,
                    target.z, g_backupVehicleModel, taskSpeed);
            }
            if (driveCommandAccepted && stalledRecoveryDue)
            {
                ++g_backupStallRecoveryCount;
                g_backupStalledSinceMs = now;
                WriteLog("WARN", "Backup response vehicle made no progress. reissued its native road route at reduced speed. vehicle=%d driver=%d recovery=%d remaining=%.1f.",
                    g_backupVehicleHandle, g_backupDriverHandle, g_backupStallRecoveryCount,
                    std::sqrt(remainingDistanceSquared));
            }
        }
        // Keep both the native route task and live cruise-speed override conservative.
        // Obstacle checks below can reduce speed further or bring the cruiser to a stop.
        const bool pedestrianAhead = HasPedestrianInResponsePath(
            g_backupVehicleHandle, g_backupDriverHandle);
        float leaderSpeed = 0.0f;
        const float nearestVehicleAhead = GetNearestVehicleInResponsePath(
            g_backupVehicleHandle, g_backupDriverHandle, &leaderSpeed);
        static uint64_t blockedSinceMs = 0;
        const float cruiseSpeed = SmartDriveSpeed(g_backupVehicleHandle, vehiclePosition, target,
            policeai::ResponseCruiseSpeed(remainingDistanceSquared, g_backupStallRecoveryCount,
                pedestrianAhead, nearestVehicleAhead),
            policeai::ResponseCruiseSpeed(remainingDistanceSquared, g_backupStallRecoveryCount,
                pedestrianAhead),
            leaderSpeed, !pedestrianAhead && playerDistanceSq > 144.0f, blockedSinceMs, now);
        ScriptCommand(0x00AD).I(g_backupVehicleHandle).F(cruiseSpeed).Run();
    }

    void SetMode(OfficerMode mode, int suspect)
    {
        if (mode != g_mode)
        {
            g_followFootstepsIssuedHandles.clear();
            g_followMovementStates.clear();
        }
        g_protectTaskIssuedHandles.clear();
        g_protectTaskIssuedAtMs.clear();
        g_sharedProtectionAssignments.clear();
        g_mode = mode;
        g_suspectHandle = suspect;
        g_protectVehicleHandle = -1;
        g_lastOrderMs = 0;
        g_actionHoldUntilMs = 0;
        g_guardAnimated.clear();
    }

    void RestoreAmbientPolicePatrols(uint64_t now)
    {
        std::vector<int> stillDismounting;
        for (int officerHandle : g_ambientPoliceRespondingHandles)
        {
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || !g_getPedRef ||
                !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;
            if (IsInVehicle(officer))
            {
                if (std::find(g_ambientPoliceDismountingHandles.begin(), g_ambientPoliceDismountingHandles.end(), officerHandle) != g_ambientPoliceDismountingHandles.end())
                    stillDismounting.push_back(officerHandle);
                continue;
            }
            ScriptCommand(0x0687).I(officerHandle).Run();
            RestoreDefaultDecisionMakerForHandle(officerHandle);
            g_ambientPoliceDismountingHandles.erase(std::remove(g_ambientPoliceDismountingHandles.begin(), g_ambientPoliceDismountingHandles.end(), officerHandle), g_ambientPoliceDismountingHandles.end());
            const auto issued = std::find(g_protectTaskIssuedHandles.begin(), g_protectTaskIssuedHandles.end(), officerHandle);
            if (issued != g_protectTaskIssuedHandles.end())
            {
                const size_t index = static_cast<size_t>(issued - g_protectTaskIssuedHandles.begin());
                g_protectTaskIssuedHandles.erase(issued);
                if (index < g_protectTaskIssuedAtMs.size())
                    g_protectTaskIssuedAtMs.erase(g_protectTaskIssuedAtMs.begin() + index);
            }
            WriteLog("INFO", "Ambient police officer restored to GTA default patrol decision maker after threat ended. officer=%d at_ms=%llu.", officerHandle, (unsigned long long)now);
        }
        g_ambientPoliceRespondingHandles.swap(stillDismounting);
    }

    void UpdateAmbientPoliceDefense(void* localPlayer, uint64_t now)
    {
        if (!localPlayer || !g_pedPoolSlotAddress || !g_getPed || !g_getPedRef)
        {
            RestoreAmbientPolicePatrols(now);
            return;
        }
        const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(localPlayer);
        if (protectedPlayers.empty())
        {
            RestoreAmbientPolicePatrols(now);
            return;
        }

        struct Threat
        {
            int playerHandle;
            int attackerHandle;
            Vec3 playerPosition;
            int8_t area;
        };
        std::vector<Threat> threats;
        threats.reserve(protectedPlayers.size());

        // Ambient patrol officers only respond after GTA confirms damage or
        // the verified task reader confirms an NPC is actively targeting a
        // protected player. Do not dispatch police against merely nearby NPCs.
        for (int playerHandle : protectedPlayers)
        {
            void* protectedPed = g_getPed(playerHandle);
            if (!protectedPed || !policeai::IsCurrentPedHandle(
                    playerHandle, g_getPedRef(protectedPed)) ||
                *(float*)((uint8_t*)protectedPed + kPedHealth) <= 0.0f)
                continue;

            int attackerHandle = FindNearestAttacker(protectedPed, 55.0f);
            if (attackerHandle < 0)
                attackerHandle = FindNearestTaskTargetingPed(protectedPed, 55.0f, {});
            if (attackerHandle < 0)
                continue;

            threats.push_back({playerHandle, attackerHandle,
                PedPosition(protectedPed),
                *(int8_t*)((uint8_t*)protectedPed + kPedArea)});
        }
        if (threats.empty())
        {
            RestoreAmbientPolicePatrols(now);
            return;
        }

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return;

        constexpr float kAmbientPoliceResponseRadiusSquared = 4900.0f; // 70 metres
        constexpr float kAmbientPoliceThreatRadiusSquared = 8100.0f; // 90 metres
        std::size_t responding = 0;
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int officerHandle = (index << 8) | (uint8_t)map[index];
            if (IsOfficerHandle(officerHandle))
                continue;

            void* officer = g_getPed(officerHandle);
            if (!officer || !policeai::IsCurrentPedHandle(
                    officerHandle, g_getPedRef(officer)) ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
                *(int32_t*)((uint8_t*)officer + kPedType) != kCopPedType ||
                IsSaCoopPlayerCopy(officer))
                continue;

            const Vec3 officerPosition = PedPosition(officer);
            const int8_t officerArea = *(int8_t*)((uint8_t*)officer + kPedArea);
            const Threat* selectedThreat = nullptr;
            float bestDistanceSquared = std::numeric_limits<float>::max();
            for (const Threat& threat : threats)
            {
                if (threat.area != officerArea)
                    continue;
                const float playerDistanceSquared =
                    DistanceSquared(officerPosition, threat.playerPosition);
                if (playerDistanceSquared > kAmbientPoliceResponseRadiusSquared)
                    continue;
                void* attacker = g_getPed(threat.attackerHandle);
                if (!attacker || !policeai::IsCurrentPedHandle(
                        threat.attackerHandle, g_getPedRef(attacker)) ||
                    *(float*)((uint8_t*)attacker + kPedHealth) <= 0.0f ||
                    *(int8_t*)((uint8_t*)attacker + kPedArea) != officerArea)
                    continue;
                const float attackerDistanceSquared =
                    DistanceSquared(officerPosition, PedPosition(attacker));
                if (attackerDistanceSquared > kAmbientPoliceThreatRadiusSquared ||
                    attackerDistanceSquared >= bestDistanceSquared)
                    continue;
                selectedThreat = &threat;
                bestDistanceSquared = attackerDistanceSquared;
            }
            if (!selectedThreat)
                continue;

            const auto dismountState = std::find(
                g_ambientPoliceDismountingHandles.begin(),
                g_ambientPoliceDismountingHandles.end(), officerHandle);
            if (!IsInVehicle(officer) && dismountState !=
                    g_ambientPoliceDismountingHandles.end())
            {
                g_ambientPoliceDismountingHandles.erase(dismountState);
                const auto issued = std::find(g_protectTaskIssuedHandles.begin(),
                    g_protectTaskIssuedHandles.end(), officerHandle);
                if (issued != g_protectTaskIssuedHandles.end())
                {
                    const size_t issuedIndex = static_cast<size_t>(
                        issued - g_protectTaskIssuedHandles.begin());
                    g_protectTaskIssuedHandles.erase(issued);
                    if (issuedIndex < g_protectTaskIssuedAtMs.size())
                        g_protectTaskIssuedAtMs.erase(
                            g_protectTaskIssuedAtMs.begin() + issuedIndex);
                }
            }

            if (!ShouldIssueProtectTaskForOfficer(officerHandle, now))
                continue;

            if (IsInVehicle(officer))
            {
                // Patrol cars and model 284 motorcycle officers dismount to
                // engage on foot instead of remaining passive in their seats.
                ScriptCommand(0x0633).I(officerHandle).Run();
                if (std::find(g_ambientPoliceDismountingHandles.begin(),
                        g_ambientPoliceDismountingHandles.end(), officerHandle) ==
                    g_ambientPoliceDismountingHandles.end())
                    g_ambientPoliceDismountingHandles.push_back(officerHandle);
                if (std::find(g_ambientPoliceRespondingHandles.begin(), g_ambientPoliceRespondingHandles.end(), officerHandle) == g_ambientPoliceRespondingHandles.end())
                    g_ambientPoliceRespondingHandles.push_back(officerHandle);
                MarkProtectTaskIssued(officerHandle, now);
                WriteLog("INFO", "Nearby ambient police officer ordered to dismount and protect an attacked player. officer=%d model=%d player=%d attacker=%d.",
                    officerHandle, *(int16_t*)((uint8_t*)officer + kPedModel),
                    selectedThreat->playerHandle, selectedThreat->attackerHandle);
                ++responding;
                continue;
            }

            void* attacker = g_getPed(selectedThreat->attackerHandle);
            officer = g_getPed(officerHandle);
            if (!attacker || !officer ||
                !policeai::IsCurrentPedHandle(selectedThreat->attackerHandle,
                    g_getPedRef(attacker)) ||
                !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
                IsInVehicle(officer))
                continue;

            ScriptCommand(0x0634).I(officerHandle).I(selectedThreat->attackerHandle)
                .I(static_cast<int>(policeai::kDefensiveShootTaskDurationMs)).Run();
            if (std::find(g_ambientPoliceRespondingHandles.begin(), g_ambientPoliceRespondingHandles.end(), officerHandle) == g_ambientPoliceRespondingHandles.end())
                g_ambientPoliceRespondingHandles.push_back(officerHandle);
            MarkProtectTaskIssued(officerHandle, now);
            WriteLog("INFO", "Nearby ambient police officer defending an attacked player. officer=%d model=%d player=%d attacker=%d.",
                officerHandle, *(int16_t*)((uint8_t*)officer + kPedModel),
                selectedThreat->playerHandle, selectedThreat->attackerHandle);
            ++responding;
        }

        if (responding > 0)
            WriteLog("INFO", "Ambient police protection update issued %zu response task(s).", responding);
    }

    void UpdateAutomaticPlayerDefense(void* player, uint64_t now)
    {
        PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_COLLISION_SUPPRESSION);
        if (!player)
        {
            g_collisionResponseClearedHandles.clear();
            return;
        }
        // Native world police patrols are independent of Police AI backup
        // squads. Let nearby ambient COP peds respond even when no backup has
        // been requested or spawned.
        if (g_lastAmbientPoliceDefenseScanMs == 0 ||
            now < g_lastAmbientPoliceDefenseScanMs ||
            now - g_lastAmbientPoliceDefenseScanMs >= 250)
        {
            g_lastAmbientPoliceDefenseScanMs = now;
            UpdateAmbientPoliceDefense(player, now);
        }

        const std::vector<int> managedOfficers = CollectManagedBackupOfficerHandles();
        if (managedOfficers.empty())
        {
            g_collisionResponseClearedHandles.clear();
            return;
        }

        // Reassert per-officer LIKE relationships at a low rate. This covers
        // existing local and remote squads after reloads and prevents GTA's
        // default damage event from treating a protected player as an enemy.
        static uint64_t lastFriendlyRelationshipRefreshMs = 0;
        if (lastFriendlyRelationshipRefreshMs == 0 || now < lastFriendlyRelationshipRefreshMs ||
            now - lastFriendlyRelationshipRefreshMs >= 5000)
        {
            for (int officerHandle : managedOfficers)
                SetBackupOfficerFriendlyPlayerRelationships(officerHandle);
            lastFriendlyRelationshipRefreshMs = now;
        }

        // Collision attribution is checked every game-thread update, but task
        // cleanup is edge-triggered. Repeating 0687 and the native decision
        // maker reset every 120 ms can continually replace an officer's tasks.
        UpdateProtectedPlayerVehicleHistory(player, now);
        const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(player);
        std::vector<int> currentlySuppressedHandles;
        currentlySuppressedHandles.reserve(g_officers.size());
        for (int officerHandle : managedOfficers)
        {
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || officer == player || !g_getPedRef ||
                !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(officer)) ||
                ScriptCommand(0x0118).I(officerHandle).Run())
                continue;

            bool targetingProtectedPlayer = false;
            for (int protectedHandle : protectedPlayers)
            {
                void* protectedPed = g_getPed ? g_getPed(protectedHandle) : nullptr;
                if (protectedPed && g_getPedRef &&
                    policeai::IsCurrentPedHandle(protectedHandle, g_getPedRef(protectedPed)) &&
                    IsPedTaskTargetingPed(officer, protectedPed))
                {
                    targetingProtectedPlayer = true;
                    break;
                }
            }
            const bool damagedByProtectedPlayer =
                SuppressProtectedPlayerDamageResponse(officerHandle, protectedPlayers);
            // Backup must never fight back against a player. GTA can create
            // the retaliation task just after the first cleanup, so check
            // again shortly after a hit and whenever an officer's task is
            // locked on to a player.
            auto provoked = std::find_if(g_provokedOfficers.begin(), g_provokedOfficers.end(),
                [officerHandle](const ProvokedOfficer& item) { return item.handle == officerHandle; });
            if (damagedByProtectedPlayer)
            {
                if (provoked == g_provokedOfficers.end())
                    provoked = g_provokedOfficers.insert(provoked, {officerHandle, now, 0});
                else
                    *provoked = {officerHandle, now, 0};
            }
            bool lockedOnPlayer = false;
            for (int protectedHandle : protectedPlayers)
            {
                void* protectedPed = g_getPed ? g_getPed(protectedHandle) : nullptr;
                void* lockedOfficer = g_getPed ? g_getPed(officerHandle) : nullptr;
                if (protectedPed && lockedOfficer &&
                    IsPedTaskTargetingPed(lockedOfficer, protectedPed, false))
                    lockedOnPlayer = true;
            }
            bool followUpDue = false;
            if (provoked != g_provokedOfficers.end() && provoked->passes < 2 &&
                now - provoked->hitAtMs >= (provoked->passes == 0 ? 400u : 1500u))
            {
                ++provoked->passes;
                followUpDue = true;
            }
            void* angryOfficer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if ((lockedOnPlayer || followUpDue) && angryOfficer && !IsInVehicle(angryOfficer))
            {
                ScriptCommand(0x0792).I(officerHandle).Run(); // CLEAR_CHAR_TASKS_IMMEDIATELY
                SetBackupOfficerFriendlyPlayerRelationships(officerHandle);
                g_followFootstepsIssuedHandles.erase(std::remove(g_followFootstepsIssuedHandles.begin(),
                    g_followFootstepsIssuedHandles.end(), officerHandle), g_followFootstepsIssuedHandles.end());
                ForgetFollowMovementState(officerHandle);
                const auto issued = std::find(g_protectTaskIssuedHandles.begin(),
                    g_protectTaskIssuedHandles.end(), officerHandle);
                if (issued != g_protectTaskIssuedHandles.end())
                {
                    const size_t index = static_cast<size_t>(issued - g_protectTaskIssuedHandles.begin());
                    if (index < g_protectTaskIssuedAtMs.size())
                        g_protectTaskIssuedAtMs.erase(g_protectTaskIssuedAtMs.begin() + index);
                    g_protectTaskIssuedHandles.erase(issued);
                }
                const int squadPlayer = GetSharedSquadPlayerHandle(officerHandle);
                if (g_mode == OfficerMode::Follow)
                    IssueAdaptiveFollowOrder(officerHandle,
                        squadPlayer >= 0 ? squadPlayer : g_getPedRef(player), now);
            }
            if (!damagedByProtectedPlayer && !targetingProtectedPlayer)
                continue;

            currentlySuppressedHandles.push_back(officerHandle);
            // Resolve the handle again after SCM commands. Never pass a
            // pointer retained across script-interpreter calls to a native
            // CPed method because callbacks may have changed the pool.
            void* currentOfficer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!currentOfficer || !g_getPedRef ||
                !policeai::IsCurrentPedHandle(officerHandle, g_getPedRef(currentOfficer)))
                continue;

            const bool alreadyCleared = std::find(
                g_collisionResponseClearedHandles.begin(),
                g_collisionResponseClearedHandles.end(),
                officerHandle) != g_collisionResponseClearedHandles.end();
            if (policeai::ShouldClearCollisionRetaliationTasks(true, alreadyCleared))
            {
                // Do not restore the default decision maker here. That can
                // immediately recreate the damage retaliation we just removed.
                // Clear the combat task and explicitly regroup with the officer's
                // assigned player, making player safety the higher-priority order.
                ScriptCommand(0x0687).I(officerHandle).Run();
                const int assignedPlayer = GetSharedSquadPlayerHandle(officerHandle);
                const int followHandle = assignedPlayer >= 0
                    ? assignedPlayer : (g_getPedRef ? g_getPedRef(player) : -1);
                currentOfficer = g_getPed ? g_getPed(officerHandle) : nullptr;
                void* followPed = followHandle >= 0 && g_getPed ? g_getPed(followHandle) : nullptr;
                if (currentOfficer && followPed && !IsInVehicle(currentOfficer))
                {
                    g_followFootstepsIssuedHandles.erase(
                        std::remove(g_followFootstepsIssuedHandles.begin(),
                            g_followFootstepsIssuedHandles.end(), officerHandle),
                        g_followFootstepsIssuedHandles.end());
                    ForgetFollowMovementState(officerHandle);
                    IssueAdaptiveFollowOrder(officerHandle, followHandle, now);
                }
                WriteLog("WARN", "Blocked a backup officer retaliation against its protected player and reassigned it to escort. officer=%d protected_player=%d damage=%d task_target=%d.",
                    officerHandle, followHandle, damagedByProtectedPlayer ? 1 : 0,
                    targetingProtectedPlayer ? 1 : 0);
            }
        }
        g_collisionResponseClearedHandles.swap(currentlySuppressedHandles);

        if (g_lastAutomaticDefenseScanMs && now >= g_lastAutomaticDefenseScanMs &&
            now - g_lastAutomaticDefenseScanMs < 200)
            return;
        g_lastAutomaticDefenseScanMs = now;

        for (int officerHandle : managedOfficers)
        {
            void* officer = g_getPed ? g_getPed(officerHandle) : nullptr;
            if (!officer || officer == player || ScriptCommand(0x0118).I(officerHandle).Run())
                continue;
            int attackingVehicleHandle = -1;
            const int vehicleDriverHandle = FindNearestVehicleAttacker(officer, 55.0f, attackingVehicleHandle);
            if (vehicleDriverHandle >= 0)
            {
                const int ownerHandle = GetSharedSquadPlayerHandle(officerHandle);
                const int protectedHandle = ownerHandle >= 0 ? ownerHandle : (g_getPedRef ? g_getPedRef(player) : -1);
                const bool alreadyAssigned = g_mode == OfficerMode::Protect &&
                    std::any_of(g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                        [&](const SharedProtectionAssignment& assignment)
                        {
                            return assignment.playerHandle == protectedHandle &&
                                assignment.suspectHandle == vehicleDriverHandle &&
                                assignment.victimHandle == officerHandle;
                        });
                g_lastConfirmedThreatAtMs = now;
                if (alreadyAssigned)
                    return;
                std::vector<SharedProtectionAssignment> others = g_sharedProtectionAssignments;
                others.erase(std::remove_if(others.begin(), others.end(),
                    [protectedHandle](const SharedProtectionAssignment& item)
                    { return item.playerHandle == protectedHandle; }), others.end());
                SetMode(OfficerMode::Protect, vehicleDriverHandle);
                g_sharedProtectionAssignments = others;
                if (protectedHandle >= 0)
                    g_sharedProtectionAssignments.push_back({protectedHandle, vehicleDriverHandle, officerHandle, now});
                g_protectVehicleHandle = attackingVehicleHandle;
                WriteLog("INFO", "Backup officer run-over confirmed by GTA damage attribution. victim_officer=%d vehicle=%d driver=%d. Nearby managed officers are engaging the driver.", officerHandle, attackingVehicleHandle, vehicleDriverHandle);
                Toast("Police AI: officers firing at a vehicle that struck a teammate.");
                return;
            }
            int attackerHandle = FindNearestAttacker(officer, 55.0f);
            if (attackerHandle < 0)
                attackerHandle = FindNearestTaskTargetingPed(officer, 55.0f, {});
            if (attackerHandle < 0) continue;
            std::vector<int> officerThreats{attackerHandle};
            for (int threatSlot = 1; threatSlot < policeai::kMaxCoordinatedCombatTargets; ++threatSlot)
            {
                int nextThreat = FindNearestAttacker(officer, 55.0f, &officerThreats);
                if (nextThreat < 0)
                    nextThreat = FindNearestTaskTargetingPed(officer, 55.0f, officerThreats);
                if (nextThreat < 0)
                    break;
                officerThreats.push_back(nextThreat);
            }
            const int ownerHandle = GetSharedSquadPlayerHandle(officerHandle);
            const int protectedHandle = ownerHandle >= 0 ? ownerHandle : (g_getPedRef ? g_getPedRef(player) : -1);
            const bool alreadyAssigned = g_mode == OfficerMode::Protect &&
                std::any_of(g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                    [&](const SharedProtectionAssignment& assignment)
                    {
                        return assignment.playerHandle == protectedHandle &&
                            assignment.suspectHandle == attackerHandle &&
                            assignment.victimHandle == officerHandle;
                    });
            g_lastConfirmedThreatAtMs = now;
            if (alreadyAssigned)
                return;
            std::vector<SharedProtectionAssignment> others = g_sharedProtectionAssignments;
            others.erase(std::remove_if(others.begin(), others.end(),
                [protectedHandle](const SharedProtectionAssignment& item)
                { return item.playerHandle == protectedHandle; }), others.end());
            SetMode(OfficerMode::Protect, attackerHandle);
            g_sharedProtectionAssignments = others;
            if (protectedHandle >= 0)
                g_sharedProtectionAssignments.push_back({protectedHandle, attackerHandle, officerHandle, now, officerThreats});
            WriteLog("INFO", "Officer self-defense activated. victim_officer=%d attacker=%d. Assigned squad owner=%d.", officerHandle, attackerHandle, protectedHandle);
            Toast("Police AI: officers assisting a teammate under attack.");
            return;
        }

        if (!policeai::ShouldAutoDefend(g_mode == OfficerMode::Follow,
                g_mode == OfficerMode::Guard, g_mode == OfficerMode::Hold))
            return;

        // Keep independent protection for every connected player. GTA
        // damage attribution confirms completed attacks, while the verified
        // ARM64 task reader catches active melee, gun, and gang-driveby
        // targeting before damage is applied. Never call SCM 07E8 here because
        // it changes relationships instead of reading them.
        std::vector<int> claimedTargets;
        std::vector<SharedProtectionAssignment> assignments;
        assignments.reserve(protectedPlayers.size());
        int firstThreatHandle = -1;
        for (int playerHandle : protectedPlayers)
        {
            void* protectedPed = g_getPed ? g_getPed(playerHandle) : nullptr;
            if (!protectedPed || !g_getPedRef ||
                !policeai::IsCurrentPedHandle(playerHandle, g_getPedRef(protectedPed)))
                continue;
            std::vector<int> playerThreats;
            for (int threatSlot = 0; threatSlot < policeai::kMaxCoordinatedCombatTargets; ++threatSlot)
            {
                int threatHandle = FindNearestAttacker(protectedPed, 55.0f, &claimedTargets);
                if (threatHandle < 0)
                    threatHandle = FindNearestTaskTargetingPed(protectedPed, 55.0f, claimedTargets);
                // Police are excluded from generic attacker selection to avoid
                // friendly-fire. Re-admit only wanted-level cops that are
                // actually hurting or aiming at this specific protected player.
                if (threatHandle < 0)
                    threatHandle = FindNearestPoliceOfficerTargetingPed(
                        protectedPed, 60.0f, claimedTargets);
                if (threatHandle < 0)
                    threatHandle = FindNearestRivalGangMember(protectedPed, 45.0f, claimedTargets);
                if (threatHandle < 0 ||
                    !policeai::IsUnclaimedSharedThreatTarget(
                        threatHandle, claimedTargets.data(), claimedTargets.size()))
                    break;
                playerThreats.push_back(threatHandle);
                claimedTargets.push_back(threatHandle);
                void* selectedThreat = g_getPed ? g_getPed(threatHandle) : nullptr;
                if (selectedThreat &&
                    *(int32_t*)((uint8_t*)selectedThreat + kPedType) == kCopPedType)
                    WriteLog("INFO", "Wanted-level police threat acquired for protected player. player=%d police=%d distance=%.1f.",
                        playerHandle, threatHandle,
                        std::sqrt(DistanceSquared(PedPosition(protectedPed), PedPosition(selectedThreat))));
                if (firstThreatHandle < 0)
                    firstThreatHandle = threatHandle;
            }
            const int primaryThreat = playerThreats.empty() ? -1 : playerThreats.front();
            assignments.push_back({playerHandle, primaryThreat, playerHandle, now, playerThreats});
        }
        if (firstThreatHandle >= 0)
        {
            g_lastConfirmedThreatAtMs = now;
            // Player damage attribution can remain set for multiple scans.
            // Do not call SetMode again for an unchanged assignment because it
            // clears task timestamps and would restart the shooting task every
            // 200 ms. Reset tasks only when the roster, target, or victim changes.
            bool assignmentsMatch = g_mode == OfficerMode::Protect &&
                g_sharedProtectionAssignments.size() == assignments.size();
            if (assignmentsMatch)
            {
                for (size_t index = 0; index < assignments.size(); ++index)
                {
                    const SharedProtectionAssignment& current = g_sharedProtectionAssignments[index];
                    const SharedProtectionAssignment& next = assignments[index];
                    if (current.playerHandle != next.playerHandle ||
                        current.suspectHandle != next.suspectHandle ||
                        current.victimHandle != next.victimHandle ||
                        current.suspectHandles != next.suspectHandles)
                    {
                        assignmentsMatch = false;
                        break;
                    }
                }
            }
            if (!assignmentsMatch)
            {
                SetMode(OfficerMode::Protect, firstThreatHandle);
                g_sharedProtectionAssignments = assignments;
                WriteLog("INFO", "Shared hostile-threat protection activated or updated for %zu connected player(s). %zu distinct attacker(s) assigned across backup squads. First target=%d.",
                    assignments.size(), claimedTargets.size(), firstThreatHandle);
                Toast("Police AI: backup squads are responding to confirmed attacks.");
            }

            const int localPlayerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            const bool localPlayerThreatened = localPlayerHandle >= 0 &&
                std::any_of(assignments.begin(), assignments.end(),
                    [localPlayerHandle](const SharedProtectionAssignment& assignment)
                    {
                        return assignment.playerHandle == localPlayerHandle &&
                            assignment.suspectHandle >= 0;
                    });
            const std::vector<int> localSquad = GetLocalPlayerSquad(player);
            const bool squadAlreadyResponding = localSquad.size() >= 2 ||
                g_pendingBackup > 0 || g_backupVehicleHandle >= 0 ||
                g_backupOnFootFallbackActive || !g_backupRequestQueue.empty() ||
                g_airSupportPending || g_airSupportVehicleHandle >= 0;
            const bool reinforcementAlreadyQueued = std::any_of(
                g_backupRequestQueue.begin(), g_backupRequestQueue.end(),
                [](const BackupRequest& request)
                {
                    return request.agency == BackupAgency::LAPD;
                });
            if (g_enabled && g_mode != OfficerMode::Off &&
                localPlayerThreatened &&
                policeai::ShouldRequestNearbySquadReinforcement(
                    true, squadAlreadyResponding, reinforcementAlreadyQueued,
                    now, g_lastAutomaticReinforcementAtMs, 30000) &&
                g_backupRequestQueue.size() < 8)
            {
                const bool playerInWater = ScriptCommand(0x04AD)
                    .I(localPlayerHandle).Run();
                const bool playerInBoat = ScriptCommand(0x04A7)
                    .I(localPlayerHandle).Run();
                const int cityId = GetCityIdAtPosition(PedPosition(player));
                const policeai::LAPDBackupDispatchType dispatchType =
                    policeai::SelectLAPDBackupDispatchType(
                        playerInWater, playerInBoat, cityId);
                const int requested =
                    policeai::GetLAPDBackupDispatchProfile(dispatchType, cityId).officerCount;
                g_backupRequestQueue.push_back(
                    {BackupAgency::LAPD, requested, dispatchType});
                g_lastAutomaticReinforcementAtMs = now;
                WriteLog("INFO", "Automatic nearby police reinforcement queued for the local player after a confirmed threat. player=%d dispatch_type=%d requested_officers=%d local_squad=%zu cooldown_ms=30000.",
                    localPlayerHandle, (int)dispatchType, requested,
                    localSquad.size());
                Toast("Nearby police reinforcements are responding.");
            }
        }
        else if (g_mode == OfficerMode::Protect &&
            policeai::ShouldMarkAreaSecured(false, now,
                g_lastConfirmedThreatAtMs))
        {
            // The hostile scan found no current damage attribution or active
            // attack task for the full quiet period. Drop stale suspect handles
            // so ApplyMode can release the squad back to its assigned player.
            g_sharedProtectionAssignments.clear();
            WriteLog("INFO", "No current hostile target remains after the secured-area quiet period. Clearing stale suspect assignments.");
        }
    }

    bool EnsureAnimationLoaded(const char* block)
    {
        if (ScriptCommand(0x04EE).S(block).Run())
            return true;
        ScriptCommand(0x04ED).S(block).Run();
        return false;
    }

    struct NativeTaskBaseLayout
    {
        void* vtable;
        void* parent;
    };

    struct NativeTaskComplexLayout
    {
        NativeTaskBaseLayout base;
        void* subTask;
    };

    struct NativeAccidentRecordLayout
    {
        void* injuredPed;
        uint8_t beingDealtWith;
        uint8_t healed;
        uint8_t padding[6];
    };

    struct NativeTreatAccidentTaskLayout
    {
        NativeTaskComplexLayout base;
        void* accident;
    };

#if defined(__aarch64__)
    static_assert(sizeof(NativeAccidentRecordLayout) == 0x10,
        "GTA SA Android 2.11.311 ARM64 CAccident layout mismatch");
    static_assert(sizeof(NativeTreatAccidentTaskLayout) == 0x20,
        "GTA SA Android 2.11.311 ARM64 CTaskComplexTreatAccident layout mismatch");
#endif

    void ResetNpcReviveState(bool releaseAccident)
    {
        if (releaseAccident && g_npcReviveAccident && g_getPed)
        {
            void* target = g_npcReviveTargetHandle >= 0
                ? g_getPed(g_npcReviveTargetHandle) : nullptr;
            void* accidentTarget = *reinterpret_cast<void**>(g_npcReviveAccident);
            if (target && target == accidentTarget)
            {
                // CAccident::m_bBeingDealtWith is the byte immediately after the
                // victim pointer. Release the treatment reservation after both
                // interrupted and successful CPR. Keep m_bHealed intact until
                // the same ped dies again, when candidate scanning clears it.
                *((uint8_t*)g_npcReviveAccident + sizeof(void*)) = 0;
            }
        }

        g_npcRevivePhase = NpcRevivePhase::Idle;
        g_npcReviveTargetHandle = -1;
        g_npcReviveAccident = nullptr;
        g_npcReviveTask = nullptr;
        g_npcReviveStartedAtMs = 0;
        g_npcReviveNextAnimationCheckAtMs = 0;
        g_npcReviveTaskIssuedAtMs = 0;
        g_npcReviveLastTaskSeenAtMs = 0;
    }

#if defined(__aarch64__)
    void* FindNearestNpcReviveAccident(void* player, int& targetHandle)
    {
        targetHandle = -1;
        if (!player || !g_pedPoolSlotAddress || !g_getPed || !g_getPedRef ||
            !g_accidentManagerGetInstance || !g_accidentManagerReportAccident)
            return nullptr;

        void* manager = g_accidentManagerGetInstance();
        if (!manager)
            return nullptr;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return nullptr;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return nullptr;

        // AML PSDK verifies 0x10-byte ARM64 CAccident records and 16 manager slots.
        auto* accidents = reinterpret_cast<NativeAccidentRecordLayout*>(manager);
        const int playerHandle = g_getPedRef(player);
        const Vec3 origin = PedPosition(player);
        const int8_t area = *(int8_t*)((uint8_t*)player + kPedArea);
        struct Candidate
        {
            int handle;
            void* ped;
            float distanceSquared;
            bool managedOfficer;
            uint8_t createdBy;
        };
        std::vector<Candidate> candidates;
        candidates.reserve(16);
        size_t nearbyDeadPedCount = 0;
        size_t rejectedNonLocalPedCount = 0;

        // SA:COOP represents another game's NPC as a local CREATE_CHAR copy.
        // Its owner runs the real ped and the other clients only keep a mirror.
        // The mirror must never receive our local GTA CPR task or it will
        // desynchronize. The exact 2.11.311 SA:COOP source documents
        // m_nCreatedBy at 0x548 and uses value 1 for game-created passers-by.
        // Mission/script-created peds (value 2), including network mirrors,
        // are not safe local CPR targets. Managed backup officers are the
        // exception because this mod temporarily changes their creator type
        // while registering the native accident.
        //
        // Collect first and sort by distance. Registering every corpse in pool
        // order can consume the manager's 16 slots on distant/older bodies
        // before the nearest victim is considered.
        for (int index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int handle = (index << 8) | (uint8_t)map[index];
            if (handle == playerHandle)
                continue;

            void* ped = g_getPed(handle);
            if (!ped || ped == player || IsSaCoopPlayerCopy(ped) ||
                policeai::IsProtectedPlayerPedType(*(int32_t*)((uint8_t*)ped + kPedType)))
                continue;

            const bool managedOfficer = IsOfficerHandle(handle);
            if (managedOfficer && !g_pedSetCharCreatedBy)
                continue;

            const float health = *(float*)((uint8_t*)ped + kPedHealth);
            const float distanceSquared = DistanceSquared(origin, PedPosition(ped));
            const bool sameArea = *(int8_t*)((uint8_t*)ped + kPedArea) == area;
            const bool deadAndNearby = health <= 0.0f && sameArea &&
                distanceSquared <= policeai::kNpcReviveMaximumDistance *
                    policeai::kNpcReviveMaximumDistance;
            if (deadAndNearby)
                ++nearbyDeadPedCount;

            const uint8_t createdBy = *(uint8_t*)((uint8_t*)ped + kPedCreatedBy);
            if (!policeai::IsLocallyReviveablePed(createdBy, managedOfficer))
            {
                if (deadAndNearby)
                    ++rejectedNonLocalPedCount;
                continue;
            }

            if (!policeai::IsNpcReviveCandidate(
                distanceSquared,
                sameArea,
                health <= 0.0f,
                false,
                false, // Managed backup officers are intentionally CPR-eligible.
                IsInVehicle(ped)))
                continue;

            candidates.push_back({handle, ped, distanceSquared, managedOfficer, createdBy});
        }

        std::sort(candidates.begin(), candidates.end(),
            [](const Candidate& left, const Candidate& right)
            {
                return left.distanceSquared < right.distanceSquared;
            });

        for (const Candidate& candidate : candidates)
        {
            void* ped = candidate.ped;
            // A revived ped's accident record stays healed. Make it eligible
            // again only after that exact ped has died for a second time.
            for (int slot = 0; slot < 16; ++slot)
                if (accidents[slot].injuredPed == ped)
                    accidents[slot].healed = 0;

            // Register only the nearest candidate currently being tested.
            // This avoids filling the limited native array with every nearby
            // body before the player has a chance to treat the closest one.
            if (candidate.managedOfficer)
                g_pedSetCharCreatedBy(ped, 1);
            g_accidentManagerReportAccident(manager, ped);
            if (candidate.managedOfficer)
                g_pedSetCharCreatedBy(ped, candidate.createdBy);

            for (int slot = 0; slot < 16; ++slot)
            {
                NativeAccidentRecordLayout& accident = accidents[slot];
                if (accident.injuredPed != ped || accident.beingDealtWith ||
                    accident.healed)
                    continue;

                targetHandle = candidate.handle;
                WriteLog("INFO", "Native CPR selected nearest registered accident. target=%d distance=%.2f manager=%p record=%p candidates=%zu.",
                    targetHandle, std::sqrt(candidate.distanceSquared), manager,
                    &accident, candidates.size());
                return &accident;
            }
        }

        WriteLog("WARN", "Native CPR found no usable local accident record. dead_nearby=%zu rejected_script_or_mirror=%zu locally_eligible=%zu native_slots=16 range=%.1f.",
            nearbyDeadPedCount, rejectedNonLocalPedCount, candidates.size(),
            policeai::kNpcReviveMaximumDistance);
        return nullptr;
    }

    bool StartNativeNpcReviveTask(void* player, uint64_t now)
    {
        if (!player || !g_taskOperatorNew || !g_taskManagerSetTask ||
            !g_treatAccidentTaskConstructor || !g_taskManagerFindTaskByType ||
            !g_npcReviveAccident || g_npcReviveTargetHandle < 0)
            return false;

        void* target = g_getPed ? g_getPed(g_npcReviveTargetHandle) : nullptr;
        if (!target || !g_getPedRef || g_getPedRef(target) != g_npcReviveTargetHandle ||
            *reinterpret_cast<void**>(g_npcReviveAccident) != target ||
            *(float*)((uint8_t*)target + kPedHealth) > 0.0f)
            return false;

        constexpr int kPedIntelligenceOffset = 0x538;
        constexpr int kTaskManagerOffsetInIntelligence = 8;
        constexpr int kPrimaryTaskSlot = 3; // TASK_PRIMARY_PRIMARY
        void* intelligence = *reinterpret_cast<void**>(
            (uint8_t*)player + kPedIntelligenceOffset);
        if (!intelligence)
            return false;
        void* taskManager = (uint8_t*)intelligence + kTaskManagerOffsetInIntelligence;

        if (g_taskManagerFindTaskByType(taskManager, 3,
                policeai::kTaskComplexTreatAccidentType) ||
            g_taskManagerFindTaskByType(taskManager, 3,
                policeai::kTaskSimpleGiveCprType))
        {
            Toast("You are already performing CPR.");
            return false;
        }

        void* task = g_taskOperatorNew(sizeof(NativeTreatAccidentTaskLayout));
        if (!task)
            return false;

        // C++ constructors return void under the Itanium ABI. Do not inspect
        // the return register as a success pointer. The resolved symbol and
        // allocated task are validated before invoking the constructor.
        g_treatAccidentTaskConstructor(task, g_npcReviveAccident);

        *((uint8_t*)g_npcReviveAccident + sizeof(void*)) = 1;
        g_taskManagerSetTask(taskManager, task, kPrimaryTaskSlot, false);

        g_npcReviveTask = task;
        g_npcRevivePhase = NpcRevivePhase::PerformingCpr;
        g_npcReviveTaskIssuedAtMs = now;
        g_npcReviveLastTaskSeenAtMs = now;
        WriteLog("INFO", "Started GTA native CTaskComplexTreatAccident for nearby NPC. player=%d target=%d task=%p accident=%p.",
            g_getPedRef(player), g_npcReviveTargetHandle, task, g_npcReviveAccident);
        Toast("CPR started. Stay still until the treatment finishes.");
        return true;
    }
#endif

    void RequestNpcRevive(void* player)
    {
#if defined(__aarch64__)
        if (!player || !g_getPedRef)
        {
            Toast("The player is not ready for CPR.");
            return;
        }
        if (g_npcRevivePhase != NpcRevivePhase::Idle)
        {
            Toast("CPR is already in progress.");
            return;
        }
        if (!g_taskOperatorNew || !g_taskManagerSetTask ||
            !g_taskManagerFindTaskByType || !g_accidentManagerGetInstance ||
            !g_accidentManagerReportAccident ||
            !g_treatAccidentTaskConstructor)
        {
            WriteLog("WARN", "Revive NPC rejected because one or more verified native CPR symbols are unavailable.");
            Toast("Native GTA CPR support is unavailable on this build.");
            return;
        }
        if (IsInVehicle(player))
        {
            Toast("Exit your vehicle before performing CPR.");
            return;
        }

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0 ||
            *(float*)((uint8_t*)player + kPedHealth) <= 0.0f ||
            ScriptCommand(0x04AD).I(playerHandle).Run())
        {
            Toast("You must be alive and out of the water to perform CPR.");
            return;
        }

        constexpr int kPedIntelligenceOffset = 0x538;
        void* intelligence = *reinterpret_cast<void**>(
            (uint8_t*)player + kPedIntelligenceOffset);
        if (!intelligence)
        {
            Toast("The player task system is not ready.");
            return;
        }
        void* taskManager = (uint8_t*)intelligence + 8;
        if (g_taskManagerFindTaskByType(taskManager, 3,
                policeai::kTaskComplexTreatAccidentType) ||
            g_taskManagerFindTaskByType(taskManager, 3,
                policeai::kTaskSimpleGiveCprType))
        {
            Toast("You are already performing CPR.");
            return;
        }

        int targetHandle = -1;
        void* accident = FindNearestNpcReviveAccident(player, targetHandle);
        if (!accident || targetHandle < 0)
        {
            Toast("No eligible locally controlled dead NPC is within 3 metres.");
            return;
        }

        g_npcReviveTargetHandle = targetHandle;
        g_npcReviveAccident = accident;
        g_npcReviveTask = nullptr;
        g_npcReviveStartedAtMs = NowMs();
        g_npcReviveNextAnimationCheckAtMs = 0;
        g_npcReviveTaskIssuedAtMs = 0;
        g_npcReviveLastTaskSeenAtMs = 0;
        g_npcRevivePhase = NpcRevivePhase::LoadingAnimation;
        *((uint8_t*)accident + sizeof(void*)) = 1;

        ScriptCommand(0x04ED).S("MEDIC").Run();
        WriteLog("INFO", "Reserved eligible nearby NPC for native CPR. player=%d target=%d accident=%p.",
            playerHandle, targetHandle, accident);
        Toast("Preparing the original GTA CPR animation.");
#else
        (void)player;
        Toast("Native GTA CPR is supported on the verified ARM64 build only.");
#endif
    }

    void UpdateNpcRevive(void* player, uint64_t now)
    {
        if (g_npcRevivePhase == NpcRevivePhase::Idle)
            return;

        void* target = g_npcReviveTargetHandle >= 0 && g_getPed
            ? g_getPed(g_npcReviveTargetHandle) : nullptr;
        if (!target || !g_getPedRef ||
            g_getPedRef(target) != g_npcReviveTargetHandle ||
            !g_npcReviveAccident ||
            *reinterpret_cast<void**>(g_npcReviveAccident) != target)
        {
            WriteLog("WARN", "NPC CPR reservation ended because the target ped or native accident record is no longer valid. target=%d.",
                g_npcReviveTargetHandle);
            ResetNpcReviveState(false);
            return;
        }

        if (*(float*)((uint8_t*)target + kPedHealth) > 0.0f)
        {
            WriteLog("INFO", "Native GTA CPR revived the nearby NPC. Releasing its accident reservation for future CPR requests. target=%d.", g_npcReviveTargetHandle);
            ResetNpcReviveState(true);
            Toast("NPC revived successfully.");
            return;
        }

        if (g_npcRevivePhase == NpcRevivePhase::LoadingAnimation)
        {
#if defined(__aarch64__)
            if (policeai::HasTimedOut(now, g_npcReviveStartedAtMs,
                policeai::kNpcReviveAnimationLoadTimeoutMs))
            {
                ResetNpcReviveState(true);
                Toast("CPR animation did not load. Try again.");
                return;
            }

            if (player && now >= g_npcReviveNextAnimationCheckAtMs)
            {
                g_npcReviveNextAnimationCheckAtMs = now + 500;
                const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
                const int8_t playerArea = *(int8_t*)((uint8_t*)player + kPedArea);
                const int8_t targetArea = *(int8_t*)((uint8_t*)target + kPedArea);
                const float distanceSquared = DistanceSquared(
                    PedPosition(player), PedPosition(target));
                if (playerHandle < 0 ||
                    *(float*)((uint8_t*)player + kPedHealth) <= 0.0f ||
                    IsInVehicle(player) || playerArea != targetArea ||
                    distanceSquared > policeai::kNpcReviveMaximumDistance *
                        policeai::kNpcReviveMaximumDistance ||
                    ScriptCommand(0x04AD).I(playerHandle).Run())
                {
                    ResetNpcReviveState(true);
                    Toast("Stay within three metres of the NPC and remain on foot to perform CPR.");
                    return;
                }
                if (EnsureAnimationLoaded("MEDIC"))
                {
                    if (!StartNativeNpcReviveTask(player, now))
                    {
                        ResetNpcReviveState(true);
                        Toast("Could not start the native CPR task.");
                    }
                }
            }
#else
            ResetNpcReviveState(true);
#endif
            return;
        }

#if defined(__aarch64__)
        if (!player || !g_taskManagerFindTaskByType)
            return;

        constexpr int kPedIntelligenceOffset = 0x538;
        void* intelligence = *reinterpret_cast<void**>(
            (uint8_t*)player + kPedIntelligenceOffset);
        if (!intelligence)
            return;
        void* taskManager = (uint8_t*)intelligence + 8;
        void* activeTreatmentTask = g_taskManagerFindTaskByType(
            taskManager, 3, policeai::kTaskComplexTreatAccidentType);
        const bool treatmentActive = activeTreatmentTask == g_npcReviveTask;
        const bool cprActive = g_taskManagerFindTaskByType(
            taskManager, 3, policeai::kTaskSimpleGiveCprType) != nullptr;
        if (treatmentActive || cprActive)
        {
            g_npcReviveLastTaskSeenAtMs = now;
            return;
        }

        const uint64_t lastTaskTime = g_npcReviveLastTaskSeenAtMs
            ? g_npcReviveLastTaskSeenAtMs : g_npcReviveTaskIssuedAtMs;
        if (policeai::HasTimedOut(now, lastTaskTime,
            policeai::kNpcReviveTaskStartGraceMs))
        {
            ResetNpcReviveState(true);
            Toast("CPR was interrupted. You can try again.");
        }
#endif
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


    bool IsLAPD1Player(void* player);
    bool InitialiseLAPD1PlayerSpeech(void* player);
    bool SayLAPD1PoliceContext(void* player, uint16_t context);

    void RequestBackupVoiceLine(void* player)
    {
        if (!player)
            return;

        // Alternate the dedicated Bank_171 backup recording with a second
        // original LAPD1 voice-context response. Both use native speech APIs,
        // so SA:COOP can replicate the resulting G_PED_SPEECH event.
        static bool nextUsesSoloCallout = false;
        const bool isLAPD1 = IsLAPD1Player(player);
        if (isLAPD1 && nextUsesSoloCallout &&
            InitialiseLAPD1PlayerSpeech(player) &&
            SayLAPD1PoliceContext(player, 199)) // CTX_GLOBAL_SOLO
        {
            nextUsesSoloCallout = false;
            WriteLog("INFO", "Backup request used the alternate original LAPD1 solo voice response.");
            return;
        }

        if (!g_pedSayScript)
        {
            // Do not fall back to mission-audio opcodes here. Those play only
            // on this client and bypass SA:COOP's G_PED_SPEECH event.
            WriteLog("WARN", "Skipped the backup request voice line because native CPed::SayScript is unavailable. Local-only mission-audio fallback is disabled to preserve multiplayer voice synchronization.");
            return;
        }

        // AE_SCRIPT_SLOT_SOLO_AA (36000) maps to SCRIPT Bank_171, sound 0.
        // CPed::SayScript enters CAEPedSpeechAudioEntity::LoadAndPlaySpeech,
        // which SA:COOP hooks to broadcast the exact bank and sound to peers.
        g_pedSayScript(player, 36000, true, true, false);
        nextUsesSoloCallout = isLAPD1;
        WriteLog("INFO", "Issued native CPed::SayScript for AE_SCRIPT_SLOT_SOLO_AA (Bank_171, sound 0) through the SA:COOP-compatible speech path.");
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
        void* localPlayer = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        const std::vector<int> localSquad = GetLocalPlayerSquad(localPlayer);
        int played = 0;
        for (int handle : localSquad)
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

    bool FindSafeSharedSquadTeleportPosition(void* targetPlayer, size_t squadSlot,
        size_t squadSize, const std::vector<Vec3>& reservedPositions, Vec3& destination)
    {
        // Outdoor players use separated road nodes. Remote-player squads in
        // interiors use nearby collision-ground probes within the same GTA area.
        if (!targetPlayer || IsInVehicle(targetPlayer))
            return false;
        const Vec3 origin = PedPosition(targetPlayer);
        const int area = *(int8_t*)((uint8_t*)targetPlayer + kPedArea);
        const float twoPi = 6.2831853f;
        if (area == 0)
        {
            const float radii[] = {14.0f, 18.0f, 22.0f, 26.0f, 28.0f};
            for (size_t attempt = 0; attempt < 8; ++attempt)
            {
                const float angle = twoPi * static_cast<float>(squadSlot + attempt * std::max<size_t>(1, squadSize)) /
                    static_cast<float>(std::max<size_t>(1, squadSize) * 8);
                for (float radius : radii)
                {
                    const Vec3 probe{origin.x + std::cos(angle) * radius,
                        origin.y + std::sin(angle) * radius, origin.z};
                    Vec3 roadNode{};
                    float heading = 0.0f;
                    if (!FindClosestBackupRoadNode(probe, roadNode, heading, 3.5f))
                        continue;
                    const float playerDistanceSquared = DistanceSquared(origin, roadNode);
                    if (std::fabs(roadNode.z - origin.z) > 3.5f)
                        continue;
                    bool separatedFromSquad = true;
                    for (const Vec3& reserved : reservedPositions)
                    {
                        if (DistanceSquared(roadNode, reserved) <
                            policeai::kSafeTeleportSquadSpacingSquared)
                        {
                            separatedFromSquad = false;
                            break;
                        }
                    }
                    if (!policeai::IsSafeSquadTeleportLanding(playerDistanceSquared, separatedFromSquad))
                        continue;
                    destination = roadNode;
                    return true;
                }
            }
            return false;
        }

        const float interiorRadii[] = {5.0f, 6.5f, 8.0f, 9.5f};
        for (size_t attempt = 0; attempt < 8; ++attempt)
        {
            const float angle = twoPi * static_cast<float>(squadSlot + attempt * std::max<size_t>(1, squadSize)) /
                static_cast<float>(std::max<size_t>(1, squadSize) * 8);
            for (float radius : interiorRadii)
            {
                const float x = origin.x + std::cos(angle) * radius;
                const float y = origin.y + std::sin(angle) * radius;
                int32_t groundBits = 0;
                if (!ScriptCommand(0x02CE).F(x).F(y).F(origin.z + 4.0f).Out(&groundBits).Run())
                    continue;
                float groundZ = 0.0f;
                std::memcpy(&groundZ, &groundBits, sizeof(groundZ));
                if (!std::isfinite(groundZ) || std::fabs(groundZ - origin.z) > 3.5f)
                    continue;
                const Vec3 landing{x, y, groundZ};
                const float playerDistanceSquared = DistanceSquared(origin, landing);
                bool separatedFromSquad = true;
                for (const Vec3& reserved : reservedPositions)
                {
                    if (DistanceSquared(landing, reserved) <
                        policeai::kSafeInteriorTeleportSquadSpacingSquared)
                    {
                        separatedFromSquad = false;
                        break;
                    }
                }
                if (!policeai::IsSafeInteriorSquadTeleportLanding(
                        playerDistanceSquared, separatedFromSquad))
                    continue;
                destination = landing;
                return true;
            }
        }
        return false;
    }

    void RecoverDistantSharedSquadOfficers(void* localPlayer, uint64_t now)
    {
        if (!localPlayer || g_mode == OfficerMode::Off ||
            !g_getPed || !g_getPedRef)
            return;
        const std::vector<int> connectedPlayers = CollectProtectedPlayerHandles(localPlayer);
        for (SharedOfficerSquad& squad : g_sharedOfficerSquads)
        {
            if (squad.playerHandle < 0 ||
                std::find(connectedPlayers.begin(), connectedPlayers.end(), squad.playerHandle) == connectedPlayers.end())
                continue;
            const bool assignedPlayerHasActiveThreat = g_mode == OfficerMode::Protect &&
                std::any_of(g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                    [&](const SharedProtectionAssignment& assignment)
                    {
                        return assignment.playerHandle == squad.playerHandle &&
                            assignment.suspectHandle >= 0;
                    });
            if (assignedPlayerHasActiveThreat)
                continue; // Keep a squad with an active suspect close to its player.
            if (!policeai::ShouldRunDistantSquadRecoveryScan(
                    now, squad.lastRecoveryScanAtMs))
                continue;
            squad.lastRecoveryScanAtMs = now;
            void* targetPlayer = g_getPed(squad.playerHandle);
            if (!targetPlayer || !policeai::IsCurrentPedHandle(squad.playerHandle, g_getPedRef(targetPlayer)) ||
                IsInVehicle(targetPlayer))
                continue;
            if (squad.lastTeleportAtMs &&
                (now < squad.lastTeleportAtMs ||
                    now - squad.lastTeleportAtMs < policeai::kDistantOfficerTeleportCooldownMs))
                continue;

            bool recoveredAny = false;
            bool checkedDistantOfficer = false;
            std::vector<Vec3> reservedTeleportPositions;
            const size_t squadSize = squad.officerHandles.size();
            for (size_t slot = 0; slot < squadSize; ++slot)
            {
                const int handle = squad.officerHandles[slot];
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer || officer == targetPlayer ||
                    !policeai::IsCurrentPedHandle(handle, g_getPedRef(officer)) ||
                    *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f ||
                    ScriptCommand(0x0118).I(handle).Run() || IsDispatchCrewEnRoute(handle) ||
                    *(int8_t*)((uint8_t*)officer + kPedArea) != *(int8_t*)((uint8_t*)targetPlayer + kPedArea) ||
                    (g_convoyModeActive && IsAssignedConvoyOfficer(handle)) ||
                    std::find(g_rideAlongPendingHandles.begin(), g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end())
                    continue;
                const Vec3 officerPosition = PedPosition(officer);
                const float distanceSquared = DistanceSquared(officerPosition, PedPosition(targetPlayer));
                if (!policeai::ShouldTeleportDistantOfficer(distanceSquared))
                {
                    // Reserve every officer's live position, not only officers
                    // already within the landing ring. Otherwise a recovery can
                    // place a distant squad member on top of a teammate who is
                    // still approaching on foot.
                    reservedTeleportPositions.push_back(officerPosition);
                    continue;
                }
                checkedDistantOfficer = true;
                const int officerVehicleHandle = GetPedVehicleHandle(handle);
                if (officerVehicleHandle >= 0)
                {
                    const int assignedPlayerVehicle = GetPedVehicleHandle(squad.playerHandle);
                    if (officerVehicleHandle == assignedPlayerVehicle || officerVehicleHandle == g_backupVehicleHandle)
                        continue; // Keep assigned-player passengers and officers in the arriving backup vehicle seated.
                    IssueGuardedOfficerExit(handle, officerVehicleHandle, now);
                    continue; // Exit a separate transport before recovering the officer on foot.
                }
                if (IsInVehicle(officer))
                    continue;
                bool sharedRideAlongPending = false;
                for (const SharedPlayerRideAlongState& rideState : g_sharedPlayerRideAlongStates)
                    if (std::find(rideState.pendingHandles.begin(), rideState.pendingHandles.end(), handle) != rideState.pendingHandles.end())
                    {
                        sharedRideAlongPending = true;
                        break;
                    }
                if (sharedRideAlongPending)
                    continue;
                Vec3 destination{};
                if (!FindSafeSharedSquadTeleportPosition(
                        targetPlayer, slot, squadSize, reservedTeleportPositions, destination))
                    continue;
                ScriptCommand teleportCommand(0x00A1);
                teleportCommand.I(handle).F(destination.x).F(destination.y).F(destination.z).Run();
                if (teleportCommand.WasAccepted())
                {
                    recoveredAny = true;
                    reservedTeleportPositions.push_back(destination);
                    WriteLog("INFO", "Recovered very distant officer %d to separated road position near assigned player %d. distance=%.1f landing_distance=%.1f.",
                        handle, squad.playerHandle, std::sqrt(distanceSquared),
                        std::sqrt(DistanceSquared(destination, PedPosition(targetPlayer))));
                }
            }
            if (recoveredAny || checkedDistantOfficer)
                squad.lastTeleportAtMs = now;
        }
    }

    bool IsCoastGuardCrewInBoat(int officerHandle)
    {
        if (g_backupVehicleModel != kPredatorModel ||
            std::find(g_backupOfficerHandles.begin(), g_backupOfficerHandles.end(), officerHandle) == g_backupOfficerHandles.end())
            return false;
        // SCM's boat occupancy query remains reliable during brief CPed vehicle-pointer transitions.
        return ScriptCommand(0x04A7).I(officerHandle).Run();
    }

    void ApplyMode(void* player, uint64_t now)
    {
        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
        if (!player || g_officers.empty() || now < g_actionHoldUntilMs)
            return;

        // Seated officers are skipped one by one in every mode below, so one
        // officer stuck in the response cruiser never freezes the rest.

        // Combat responds to confirmed attackers, active native targeting, and
        // explicitly classified rival gang models. It never hunts generic
        // criminals or selects mission-friendly story characters.
        const uint64_t interval =
            g_mode == OfficerMode::Protect ? 1800 :
            g_mode == OfficerMode::Hold ? 2600 :
            g_mode == OfficerMode::Guard ? 2200 :
            g_mode == OfficerMode::Follow ? 900 : 1800;
        if (g_lastOrderMs != 0 && now - g_lastOrderMs < interval)
            return;

        if (g_mode == OfficerMode::Follow)
        {
            const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(player);
            for (int targetHandle : protectedPlayers)
            {
                void* targetPlayer = g_getPed ? g_getPed(targetHandle) : nullptr;
                const std::vector<int> squadOfficers = GetSharedSquadOfficerHandles(targetHandle);
                for (int handle : squadOfficers)
                {
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                bool sharedRideAlongPending = false;
                for (const SharedPlayerRideAlongState& rideState : g_sharedPlayerRideAlongStates)
                    if (std::find(rideState.pendingHandles.begin(), rideState.pendingHandles.end(), handle) != rideState.pendingHandles.end())
                    {
                        sharedRideAlongPending = true;
                        break;
                    }
                // Never issue an AI task to a connected player ped. In SA:COOP,
                // player handles can appear in shared squad data during ownership
                // transitions, so explicitly exclude every protected player handle.
                if (!officer || !targetPlayer || officer == targetPlayer ||
                    std::find(protectedPlayers.begin(), protectedPlayers.end(), handle) != protectedPlayers.end() ||
                    IsSaCoopPlayerCopy(officer) || IsInVehicle(officer) ||
                    IsCoastGuardCrewInBoat(handle) || sharedRideAlongPending ||
                    (g_convoyModeActive && (IsAssignedConvoyOfficer(handle) ||
                    (g_convoyPlayerInVehicle && std::find(g_convoyPendingOfficerHandles.begin(),
                        g_convoyPendingOfficerHandles.end(), handle) != g_convoyPendingOfficerHandles.end()))) ||
                    (g_backupTransportMode == BackupTransportMode::RideWithPlayer &&
                        targetHandle == (g_getPedRef ? g_getPedRef(player) : -1)) ||
                    std::find(g_rideAlongPendingHandles.begin(), g_rideAlongPendingHandles.end(), handle) != g_rideAlongPendingHandles.end())
                    continue;
                // Military backup officers use the same ordinary adaptive
                // follow behavior as other backup officers. Do not arrange
                // soldiers into tactical formations around the player.
                if (g_swatTeamActive)
                    ScriptCommand(0x01B9).I(handle).I(kMicroSmgWeaponType).Run();
                IssueAdaptiveFollowOrder(handle, targetHandle, now);
                }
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
            const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(player);
            for (int targetHandle : protectedPlayers)
            {
                void* targetPlayer = g_getPed ? g_getPed(targetHandle) : nullptr;
                const std::vector<int> squadOfficers = GetSharedSquadOfficerHandles(targetHandle);
                for (size_t squadSlot = 0; targetPlayer && squadSlot < squadOfficers.size(); ++squadSlot)
                {
                    const int handle = squadOfficers[squadSlot];
                    if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                        continue;
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    bool sharedRideAlongPending = false;
                    for (const SharedPlayerRideAlongState& rideState : g_sharedPlayerRideAlongStates)
                        if (std::find(rideState.pendingHandles.begin(), rideState.pendingHandles.end(), handle) != rideState.pendingHandles.end())
                        {
                            sharedRideAlongPending = true;
                            break;
                        }
                    if (!officer || IsInVehicle(officer) || sharedRideAlongPending)
                        continue;
                    const Vec3 anchor = PedPosition(targetPlayer);
                    const float angle = (static_cast<float>(squadSlot) /
                        static_cast<float>(std::max<size_t>(1, squadOfficers.size()))) * 6.2831853f;
                    const Vec3 target{anchor.x + std::cos(angle) * 4.5f,
                        anchor.y + std::sin(angle) * 4.5f, anchor.z};
                    if (DistanceSquared(PedPosition(officer), target) > 2.25f)
                    {
                        GoTo(handle, target, 4);
                        g_guardAnimated.erase(std::remove(g_guardAnimated.begin(), g_guardAnimated.end(), handle), g_guardAnimated.end());
                    }
                    else if (std::find(g_guardAnimated.begin(), g_guardAnimated.end(), handle) == g_guardAnimated.end())
                    {
                        if (PlayAnimation(handle, "Coplook_loop", "COP_AMBIENT", true, -1))
                            g_guardAnimated.push_back(handle);
                    }
                    if (std::find(g_guardAnimated.begin(), g_guardAnimated.end(), handle) == g_guardAnimated.end())
                        LookAt(handle, targetHandle);
                }
            }
        }
        else if (g_mode == OfficerMode::Protect)
        {
            if (!g_sharedProtectionAssignments.empty())
            {
                // Reconcile the protected-player roster while combat is active.
                // A disconnect or stream-out removes that assignment, while a
                // newly visible player receives a squad slot without restarting
                // the entire defensive response.
                const std::vector<int> currentPlayers = CollectProtectedPlayerHandles(player);
                bool sharedAssignmentsChanged = false;
                g_sharedProtectionAssignments.erase(
                    std::remove_if(g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                        [&](const SharedProtectionAssignment& assignment)
                        {
                            const bool disconnectedOrStreamedOut =
                                std::find(currentPlayers.begin(), currentPlayers.end(), assignment.playerHandle) == currentPlayers.end();
                            sharedAssignmentsChanged = sharedAssignmentsChanged || disconnectedOrStreamedOut;
                            return disconnectedOrStreamedOut;
                        }),
                    g_sharedProtectionAssignments.end());

                // Keep only live, still-hostile targets and reserve them so
                // another player's squad cannot claim the same NPC.
                std::vector<int> claimedThreats;
                for (SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
                {
                    void* protectedPed = g_getPed ? g_getPed(assignment.playerHandle) : nullptr;
                    if (!protectedPed || !g_getPedRef ||
                        !policeai::IsCurrentPedHandle(assignment.playerHandle, g_getPedRef(protectedPed)))
                    {
                        assignment.suspectHandle = -1;
                        assignment.suspectHandles.clear();
                        sharedAssignmentsChanged = true;
                        continue;
                    }

                    int victimHandle = assignment.victimHandle >= 0
                        ? assignment.victimHandle : assignment.playerHandle;
                    void* victimPed = g_getPed ? g_getPed(victimHandle) : nullptr;
                    if (!victimPed || !g_getPedRef ||
                        !policeai::IsCurrentPedHandle(victimHandle, g_getPedRef(victimPed)) ||
                        *(float*)((uint8_t*)victimPed + kPedHealth) <= 0.0f)
                    {
                        victimHandle = assignment.playerHandle;
                        victimPed = protectedPed;
                        assignment.victimHandle = victimHandle;
                        sharedAssignmentsChanged = true;
                    }
                    if (assignment.suspectHandles.empty() && assignment.suspectHandle >= 0)
                        assignment.suspectHandles.push_back(assignment.suspectHandle);

                    std::vector<int> retainedThreats;
                    retainedThreats.reserve(assignment.suspectHandles.size());
                    for (int suspectHandle : assignment.suspectHandles)
                    {
                        void* rawAttacker = g_getPed ? g_getPed(suspectHandle) : nullptr;
                        const bool allowVehicleAttacker = rawAttacker && IsInVehicle(rawAttacker);
                        void* attacker = GetAttackerByHandle(suspectHandle, victimPed, allowVehicleAttacker);
                        // The generic attacker validator excludes cops. Re-admit
                        // only a live GTA cop actively targeting or damaging this player.
                        const bool rawCopTaskTargetingProtectedPed =
                            rawAttacker && IsPedTaskTargetingPed(rawAttacker, protectedPed);
                        if (!attacker && rawAttacker && g_getPedRef &&
                            policeai::IsCurrentPedHandle(suspectHandle, g_getPedRef(rawAttacker)) &&
                            (rawCopTaskTargetingProtectedPed ||
                                IsConfirmedPoliceThreat(
                                    suspectHandle, victimHandle, rawAttacker, protectedPed)))
                            attacker = rawAttacker;
                        bool damageStillAttributed = attacker &&
                            ScriptCommand(0x051A).I(victimHandle).I(suspectHandle).Run();
                        if (allowVehicleAttacker && attacker && g_protectVehicleHandle >= 0)
                            damageStillAttributed = damageStillAttributed ||
                                ScriptCommand(0x051B).I(victimHandle).I(g_protectVehicleHandle).Run();
                        damageStillAttributed = damageStillAttributed ||
                            IsPedTaskTargetingPed(attacker, victimPed) ||
                            IsPedTaskTargetingPed(attacker, protectedPed) ||
                            IsPedAttackingToward(attacker, protectedPed);
                        const int modelId = attacker
                            ? *(int16_t*)((uint8_t*)attacker + kPedModel) : -1;
                        const bool nearbyRivalGangThreat = attacker &&
                            policeai::IsRivalGangModel(modelId) &&
                            DistanceSquared(PedPosition(protectedPed), PedPosition(attacker)) <= 2025.0f;
                        if (damageStillAttributed)
                            assignment.lastConfirmedAtMs = now;
                        const bool recentConfirmedAttack = policeai::ShouldRetainConfirmedThreat(
                            now, assignment.lastConfirmedAtMs, policeai::kConfirmedThreatRetentionMs);
                        if (attacker && g_getPedRef &&
                            policeai::IsCurrentPedHandle(suspectHandle, g_getPedRef(attacker)) &&
                            DistanceSquared(PedPosition(protectedPed), PedPosition(attacker)) <= 8100.0f &&
                            (damageStillAttributed || recentConfirmedAttack || nearbyRivalGangThreat))
                        {
                            retainedThreats.push_back(suspectHandle);
                            claimedThreats.push_back(suspectHandle);
                        }
                    }
                    if (retainedThreats != assignment.suspectHandles)
                        sharedAssignmentsChanged = true;
                    assignment.suspectHandles.swap(retainedThreats);
                    assignment.suspectHandle = assignment.suspectHandles.empty()
                        ? -1 : assignment.suspectHandles.front();
                }

                // Add newly streamed players and continually look for a fresh
                // hostile around any player whose previous target was cleared.
                for (int playerHandle : currentPlayers)
                {
                    const auto existing = std::find_if(
                        g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
                        [playerHandle](const SharedProtectionAssignment& assignment)
                        {
                            return assignment.playerHandle == playerHandle;
                        });
                    if (existing != g_sharedProtectionAssignments.end())
                        continue;
                    g_sharedProtectionAssignments.push_back({playerHandle, -1, playerHandle, now});
                    sharedAssignmentsChanged = true;
                }

                for (SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
                {
                    if (assignment.suspectHandles.size() >= policeai::kMaxCoordinatedCombatTargets)
                        continue;
                    void* protectedPed = g_getPed ? g_getPed(assignment.playerHandle) : nullptr;
                    if (!protectedPed || !g_getPedRef ||
                        !policeai::IsCurrentPedHandle(assignment.playerHandle, g_getPedRef(protectedPed)))
                        continue;
                    int victimHandle = assignment.victimHandle >= 0
                        ? assignment.victimHandle : assignment.playerHandle;
                    void* victimPed = g_getPed ? g_getPed(victimHandle) : nullptr;
                    if (!victimPed || !g_getPedRef || !policeai::IsCurrentPedHandle(victimHandle, g_getPedRef(victimPed)))
                    {
                        victimHandle = assignment.playerHandle;
                        victimPed = protectedPed;
                        assignment.victimHandle = victimHandle;
                    }
                    // Fill the squad's target board with distinct, currently hostile
                    // NPCs. Each accepted target is reserved so another player squad
                    // does not steal it during this scan.
                    for (int threatSlot = static_cast<int>(assignment.suspectHandles.size());
                         threatSlot < policeai::kMaxCoordinatedCombatTargets; ++threatSlot)
                    {
                        int threatHandle = FindNearestAttacker(victimPed, 60.0f, &claimedThreats);
                        if (threatHandle < 0)
                            threatHandle = FindNearestTaskTargetingPed(victimPed, 60.0f, claimedThreats);
                        if (threatHandle < 0)
                            threatHandle = FindNearestPoliceOfficerTargetingPed(
                                protectedPed, 60.0f, claimedThreats);
                        if (threatHandle < 0 && assignment.suspectHandles.empty())
                            threatHandle = FindNearestRivalGangMember(victimPed, 45.0f, claimedThreats);
                        if (threatHandle < 0 ||
                            !policeai::IsUnclaimedSharedThreatTarget(
                                threatHandle, claimedThreats.data(), claimedThreats.size()))
                            break;
                        assignment.suspectHandles.push_back(threatHandle);
                        claimedThreats.push_back(threatHandle);
                        assignment.victimHandle = victimHandle;
                        assignment.lastConfirmedAtMs = now;
                        sharedAssignmentsChanged = true;
                    }
                    assignment.suspectHandle = assignment.suspectHandles.empty()
                        ? -1 : assignment.suspectHandles.front();
                }

                if (sharedAssignmentsChanged)
                {
                    // A player roster or suspect change can alter the squad
                    // allocation. Clear old on-foot combat tasks before the
                    // controller issues the new per-player assignments.
                    for (int handle : g_protectTaskIssuedHandles)
                    {
                        void* officer = g_getPed ? g_getPed(handle) : nullptr;
                        if (officer && !IsInVehicle(officer))
                            ScriptCommand(0x0687).I(handle).Run();
                    }
                    g_protectTaskIssuedHandles.clear();
        g_protectTaskIssuedAtMs.clear();
                }

                bool hasActiveThreat = false;
                for (const SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
                    hasActiveThreat = hasActiveThreat || assignment.suspectHandle >= 0;
                if (!hasActiveThreat)
                {
                    const bool areaSecured = policeai::ShouldMarkAreaSecured(
                        false, now, g_lastConfirmedThreatAtMs);
                    if (policeai::ShouldResumeSquadFollowDuringQuietPeriod(
                            false, areaSecured))
                    {
                        // A dead/removed hostile can end TASK_SHOOT_AT_CHAR
                        // before the 10-second security scan window expires.
                        // Resume normal movement immediately instead of leaving
                        // the squad idle while retaining the full threat re-scan
                        // window. A newly detected attacker will replace these
                        // follow tasks with the normal defensive combat task.
                        for (const SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
                        {
                            void* protectedPed = g_getPed
                                ? g_getPed(assignment.playerHandle) : nullptr;
                            if (!protectedPed || !g_getPedRef ||
                                !policeai::IsCurrentPedHandle(
                                    assignment.playerHandle, g_getPedRef(protectedPed)) ||
                                *(float*)((uint8_t*)protectedPed + kPedHealth) <= 0.0f)
                                continue;
                            const std::vector<int> squadOfficers =
                                GetSharedSquadOfficerHandles(assignment.playerHandle);
                            for (int handle : squadOfficers)
                            {
                                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                                if (!officer || officer == protectedPed ||
                                    !g_getPedRef ||
                                    !policeai::IsCurrentPedHandle(handle, g_getPedRef(officer)) ||
                                    IsSaCoopPlayerCopy(officer) ||
                                    ScriptCommand(0x0118).I(handle).Run() ||
                                    IsInVehicle(officer))
                                    continue;
                                IssueAdaptiveFollowOrder(
                                    handle, assignment.playerHandle, now);
                            }
                        }
                        g_protectTaskIssuedHandles.clear();
                        g_protectTaskIssuedAtMs.clear();
                        g_lastOrderMs = now;
                        return;
                    }
                    WriteLog("INFO", "Police AI marked the engagement area secure after the threat-free quiet period. Returning squads to their assigned connected players.");
                    g_lastConfirmedThreatAtMs = 0;
                    SetMode(OfficerMode::Follow);
                    return;
                }
                for (const SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
                {
                    void* protectedPed = g_getPed ? g_getPed(assignment.playerHandle) : nullptr;
                    const std::vector<int> squadOfficers = GetSharedSquadOfficerHandles(assignment.playerHandle);
                    for (int handle : squadOfficers)
                    {
                        void* officer = g_getPed ? g_getPed(handle) : nullptr;
                        const bool sharedRideAlongPending =
                            std::any_of(g_sharedPlayerRideAlongStates.begin(), g_sharedPlayerRideAlongStates.end(),
                                [handle](const SharedPlayerRideAlongState& rideState)
                                {
                                    return std::find(rideState.pendingHandles.begin(),
                                        rideState.pendingHandles.end(), handle) != rideState.pendingHandles.end();
                                });
                        if (!officer || !protectedPed || officer == protectedPed || !g_getPedRef ||
                            !policeai::IsCurrentPedHandle(handle, g_getPedRef(officer)) ||
                            ScriptCommand(0x0118).I(handle).Run() || IsInVehicle(officer) || sharedRideAlongPending ||
                            (g_convoyModeActive && IsAssignedConvoyOfficer(handle)))
                            continue;
                        const std::vector<int>& threatBoard = assignment.suspectHandles;
                        const int threatCount = threatBoard.empty()
                            ? (assignment.suspectHandle >= 0 ? 1 : 0)
                            : static_cast<int>(threatBoard.size());
                        const size_t officerIndex = static_cast<size_t>(
                            std::distance(squadOfficers.begin(),
                                std::find(squadOfficers.begin(), squadOfficers.end(), handle)));
                        const size_t targetIndex = policeai::SelectCoordinatedCombatTargetIndex(
                            officerIndex, static_cast<size_t>(threatCount));
                        const int assignedThreatHandle = threatCount > 0
                            ? (threatBoard.empty() ? assignment.suspectHandle : threatBoard[targetIndex])
                            : -1;
                        int victimHandle = assignment.victimHandle >= 0
                            ? assignment.victimHandle : assignment.playerHandle;
                        void* victimPed = g_getPed ? g_getPed(victimHandle) : nullptr;
                        if (!victimPed || !g_getPedRef ||
                            !policeai::IsCurrentPedHandle(victimHandle, g_getPedRef(victimPed)) ||
                            *(float*)((uint8_t*)victimPed + kPedHealth) <= 0.0f)
                        {
                            victimHandle = assignment.playerHandle;
                            victimPed = protectedPed;
                        }
                        void* rawAttacker = assignedThreatHandle >= 0 && g_getPed
                            ? g_getPed(assignedThreatHandle) : nullptr;
                        const bool allowVehicleAttacker = rawAttacker && IsInVehicle(rawAttacker);
                        void* attacker = assignedThreatHandle >= 0
                            ? GetAttackerByHandle(assignedThreatHandle, victimPed, allowVehicleAttacker) : nullptr;
                        if (!attacker && assignedThreatHandle >= 0 && rawAttacker && g_getPedRef &&
                            policeai::IsCurrentPedHandle(assignedThreatHandle, g_getPedRef(rawAttacker)) &&
                            IsConfirmedPoliceThreat(
                                assignedThreatHandle, victimHandle, rawAttacker, protectedPed))
                            attacker = rawAttacker;
                        const bool validAssignedThreat = attacker && g_getPedRef &&
                            policeai::IsCurrentPedHandle(assignedThreatHandle, g_getPedRef(attacker)) &&
                            DistanceSquared(PedPosition(protectedPed), PedPosition(attacker)) <= 8100.0f;
                        if (!validAssignedThreat)
                        {
                            IssueAdaptiveFollowOrder(handle, assignment.playerHandle, now);
                            continue;
                        }

                        const policeai::TacticalOfficerRole role =
                            policeai::SelectTacticalOfficerRole(officerIndex, false);
                        if (role == policeai::TacticalOfficerRole::Flank ||
                            role == policeai::TacticalOfficerRole::Perimeter)
                        {
                            const Vec3 playerPosition = PedPosition(protectedPed);
                            const Vec3 threatPosition = PedPosition(attacker);
                            float dx = playerPosition.x - threatPosition.x;
                            float dy = playerPosition.y - threatPosition.y;
                            const float length = std::sqrt(dx * dx + dy * dy);
                            if (length > 0.01f)
                            {
                                dx /= length;
                                dy /= length;
                            }
                            else
                            {
                                dx = 1.0f;
                                dy = 0.0f;
                            }
                            const float side = (officerIndex & 1u) ? -1.0f : 1.0f;
                            const float px = -dy * side;
                            const float py = dx * side;
                            Vec3 tacticalPoint{};
                            if (role == policeai::TacticalOfficerRole::Flank)
                            {
                                tacticalPoint = {
                                    threatPosition.x - dx * 4.0f + px * 8.0f,
                                    threatPosition.y - dy * 4.0f + py * 8.0f,
                                    threatPosition.z
                                };
                            }
                            else
                            {
                                tacticalPoint = {
                                    playerPosition.x + dx * 7.0f + px * 4.0f,
                                    playerPosition.y + dy * 7.0f + py * 4.0f,
                                    playerPosition.z
                                };
                            }
                            const bool reachedTacticalPosition =
                                DistanceSquared(PedPosition(officer), tacticalPoint) <= 6.25f;
                            if (!reachedTacticalPosition)
                            {
                                IssueTacticalPositionOrder(handle, assignment.playerHandle,
                                    tacticalPoint, role, now);
                                continue;
                            }
                            // Once in position, the flank and perimeter roles
                            // join the same bounded native defensive fire task.
                        }
                        if (!ShouldIssueProtectTaskForOfficer(handle, now))
                            continue;
                        if (g_swatTeamActive)
                            ApplyBackupCombatProfile(handle, BackupAgency::SWAT);
                        // Native bounded shooting tasks are distributed across
                        // the active hostile board. Officers reinforce evenly
                        // when the squad outnumbers attackers.
                        ScriptCommand(0x0634).I(handle).I(assignedThreatHandle)
                            .I(static_cast<int>(policeai::kDefensiveShootTaskDurationMs)).Run();
                        MarkProtectTaskIssued(handle, now);
                        WriteLog("INFO", "Backup officer %d issued native TASK_SHOOT_AT_CHAR against coordinated hostile %d of %d for connected player %d. duration_ms=%llu.",
                            handle, assignedThreatHandle, threatCount, assignment.playerHandle,
                            static_cast<unsigned long long>(policeai::kDefensiveShootTaskDurationMs));
                    }
                }
                g_lastOrderMs = now;
                return;
            }

            // Legacy single-suspect response remains for confirmed local-player
            // damage and damage to managed backup officers.
            const int suspectHandle = g_suspectHandle;
            void* attacker = GetAttackerByHandle(suspectHandle, player,
                g_protectVehicleHandle >= 0);
            const bool targetHandleStillMatches = attacker && g_getPedRef &&
                policeai::IsCurrentPedHandle(suspectHandle, g_getPedRef(attacker));
            bool attackerNearTeam = targetHandleStillMatches &&
                DistanceSquared(PedPosition(player), PedPosition(attacker)) <= 8100.0f;
            if (targetHandleStillMatches && !attackerNearTeam)
                for (int handle : localSquad)
                {
                    void* officer = g_getPed ? g_getPed(handle) : nullptr;
                    if (officer && g_getPedRef && g_getPedRef(officer) == handle &&
                        !ScriptCommand(0x0118).I(handle).Run() &&
                        DistanceSquared(PedPosition(officer), PedPosition(attacker)) <= 3600.0f)
                    {
                        attackerNearTeam = true;
                        break;
                    }
                }
            if (!targetHandleStillMatches || !attackerNearTeam)
            {
                WriteLog("INFO", "Defensive combat cancelled because the suspect handle is no longer valid or the attacker left the team area. suspect=%d.", suspectHandle);
                SetMode(OfficerMode::Follow);
                return;
            }

            for (int handle : localSquad)
            {
                if (g_convoyModeActive && IsAssignedConvoyOfficer(handle))
                    continue;
                void* officer = g_getPed ? g_getPed(handle) : nullptr;
                if (!officer || !g_getPedRef || !policeai::IsCurrentPedHandle(handle, g_getPedRef(officer)) ||
                    ScriptCommand(0x0118).I(handle).Run() || IsInVehicle(officer) ||
                    !ShouldIssueProtectTaskForOfficer(handle, now))
                    continue;

                attacker = GetAttackerByHandle(suspectHandle, player,
                    g_protectVehicleHandle >= 0);
                officer = g_getPed(handle);
                if (!attacker || !officer || !policeai::IsCurrentPedHandle(suspectHandle, g_getPedRef(attacker)) ||
                    g_getPedRef(officer) != handle || IsInVehicle(officer))
                    continue;

                if (g_swatTeamActive)
                    ApplyBackupCombatProfile(handle, BackupAgency::SWAT);
                // Use GTA's standard bounded shooting task instead of the
                // crash-prone complex kill-on-foot task.
                ScriptCommand(0x0634).I(handle).I(suspectHandle)
                    .I(static_cast<int>(policeai::kDefensiveShootTaskDurationMs)).Run();
                MarkProtectTaskIssued(handle, now);
                WriteLog("INFO", "Backup officer %d issued native TASK_SHOOT_AT_CHAR against confirmed attacker %d. duration_ms=%llu.",
                    handle, suspectHandle,
                    static_cast<unsigned long long>(policeai::kDefensiveShootTaskDurationMs));
            }
        }
        g_lastOrderMs = now;
    }

    bool IsKnownSirenVehicleModel(int model)
    {
        return model == kFiretruckModel || model == kAmbulanceModel ||
            model == kFbiTruckModel || model == kLosSantosFiretruckModel ||
            model == kPredatorModel || model == kFBIRancherModel ||
            model == kSWATEnforcerModel || model == kPoliceMaverickModel ||
            model == kPoliceBikeModel || model == kLAPDCruiserModel ||
            model == kSFPDCruiserModel || model == kLVPDCruiserModel ||
            model == kRangerVehicleModel || model == kMrWhoopModel;
    }

    void ResetPlayerServiceSirenCycle()
    {
        g_serviceSirenVehicleHandle = -1;
        g_serviceSirenStartedAtMs = 0;
        g_serviceSirenCycleIndex = 0;
        g_serviceSirenFastPulseStartedThisCycle = false;
    }

    void UpdatePlayerServiceVehicleSiren(void* player, uint64_t now, bool applyFastTone)
    {
        if (!player || !g_getPedRef || !g_getVehicle)
        {
            ResetPlayerServiceSirenCycle();
            return;
        }
        const int playerHandle = g_getPedRef(player);
        const int vehicleHandle = playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1;
        if (vehicleHandle < 0 || GetVehicleDriverHandle(vehicleHandle) != playerHandle)
        {
            ResetPlayerServiceSirenCycle();
            return;
        }
        void* vehicle = g_getVehicle(vehicleHandle);
        if (!vehicle)
        {
            ResetPlayerServiceSirenCycle();
            return;
        }

        const int model = *(int16_t*)((uint8_t*)vehicle + kPedModel);
        const bool usesSiren = g_vehicleUsesSiren
            ? g_vehicleUsesSiren(vehicle)
            : IsKnownSirenVehicleModel(model);
        const bool sirenOn = (((uint8_t*)vehicle)[kVehicleSirenFlagByteOffset] &
            kVehicleSirenFlagMask) != 0;
        // Mr. Whoop has a special native siren sound and GTA intentionally
        // disables the short/yelp tone for this model.
        if (!usesSiren || !sirenOn || model == kMrWhoopModel)
        {
            ResetPlayerServiceSirenCycle();
            return;
        }

        if (g_serviceSirenVehicleHandle != vehicleHandle)
        {
            ResetPlayerServiceSirenCycle();
            g_serviceSirenVehicleHandle = vehicleHandle;
            g_serviceSirenStartedAtMs = now;
            WriteLog("INFO", "Automatic native siren tone cycling started. vehicle=%d model=%d UsesSiren=%d hook=%d.",
                vehicleHandle, model, usesSiren ? 1 : 0, g_serviceSirenHookInstalled ? 1 : 0);
        }

        const uint64_t elapsed = now - g_serviceSirenStartedAtMs;
        const policeai::ServiceSirenPhase sirenPhase = policeai::GetServiceSirenPhase(elapsed);
        if (sirenPhase.cycleIndex != g_serviceSirenCycleIndex)
        {
            g_serviceSirenCycleIndex = sirenPhase.cycleIndex;
            g_serviceSirenFastPulseStartedThisCycle = false;
        }

        if (applyFastTone && sirenPhase.fastTone)
        {
            uint32_t& hornCounter = *reinterpret_cast<uint32_t*>(
                (uint8_t*)vehicle + kVehicleHornCounterOffset);
            // CVehicle::ProcessSirenAndHorn clears this counter every frame
            // unless the player presses the horn. Reassert it after the native
            // input handler so CAEVehicleAudioEntity selects its short/yelp tone.
            // A real horn input already leaves it nonzero and is preserved.
            if (hornCounter == 0)
                hornCounter = kPoliceAiFastSirenCounter;
            if (!g_serviceSirenFastPulseStartedThisCycle)
            {
                g_serviceSirenFastPulseStartedThisCycle = true;
                WriteLog("INFO", "Native fast/yelp siren tone enabled for automatic cycle. vehicle=%d phase_ms=%llu.",
                    vehicleHandle, (unsigned long long)sirenPhase.phaseMs);
            }
        }
    }

    void HookProcessSirenAndHorn(void* vehicle, bool updateHornCounter)
    {
        if (g_originalProcessSirenAndHorn)
            g_originalProcessSirenAndHorn(vehicle, updateHornCounter);
        if (g_unloading || !vehicle || !g_findPlayerPed || !g_getPedRef || !g_getVehicleRef)
            return;

        void* player = g_findPlayerPed(-1);
        if (!player)
            return;
        const int playerHandle = g_getPedRef(player);
        const int vehicleHandle = g_getVehicleRef(vehicle);
        if (playerHandle < 0 || vehicleHandle < 0 ||
            GetPedVehicleHandle(playerHandle) != vehicleHandle ||
            GetVehicleDriverHandle(vehicleHandle) != playerHandle)
            return;

        UpdatePlayerServiceVehicleSiren(player, NowMs(), true);
    }

    bool IsLAPD1Player(void* player)
    {
        return player && *(int16_t*)((uint8_t*)player + kPedModel) == kLAPD1Model;
    }

    // Model 280 (LAPD1) carries the SWAT walk group in peds.ide. A playable
    // ped snaps when starting to walk or run with it, so keep GTA's own player
    // group and refresh the movement associations once per LAPD1 player ped.
    void EnsureLAPD1WalkStyle(void* player, uint64_t now)
    {
        if (!player || !IsLAPD1Player(player) || !g_getPedRef)
        {
            g_lapd1WalkStylePed = nullptr;
            g_lapd1WalkStyleHandle = -1;
            g_lapd1WalkStyleApplied = false;
            g_lapd1NextWalkStyleCheckMs = 0;
            return;
        }

        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0)
            return;
        if (g_lapd1WalkStyleApplied &&
            g_lapd1WalkStylePed == player &&
            g_lapd1WalkStyleHandle == playerHandle)
            return;
        if (now < g_lapd1NextWalkStyleCheckMs)
            return;

        if (!EnsureAnimationLoaded("PED"))
        {
            g_lapd1NextWalkStyleCheckMs = now + 500;
            return;
        }

        ScriptCommand(0x0245).I(playerHandle).S("player").Run();
        if (g_reApplyMoveAnims)
        {
            g_reApplyMoveAnims(player);
            WriteLog("INFO", "Applied player walk-cycle group and refreshed LAPD1 movement associations through CPlayerPed::ReApplyMoveAnims.");
        }
        else
        {
            WriteLog("WARN", "Applied player walk-cycle group, but CPlayerPed::ReApplyMoveAnims is unavailable. Existing movement associations could not be refreshed.");
        }
        g_lapd1WalkStylePed = player;
        g_lapd1WalkStyleHandle = playerHandle;
        g_lapd1WalkStyleApplied = true;
        g_lapd1NextWalkStyleCheckMs = 0;
    }

    void UpdateLAPD1VehiclePresentation(void* player, uint64_t now)
    {
        EnsureLAPD1WalkStyle(player, now);
        if (!player || !g_getPedRef)
            return;
        const int playerHandle = g_getPedRef(player);
        if (playerHandle < 0) return;
        // Weapon hiding applies to every local player skin. The previous
        // implementation only covered LAPD1, leaving SMGs visible for other
        // player models even though the driver animation freeze was skin-gated.
        const int currentVehicleHandle = GetPedVehicleHandle(playerHandle);
        const int currentDriverHandle = currentVehicleHandle >= 0
            ? GetVehicleDriverHandle(currentVehicleHandle) : -1;
        const bool isDriving = currentVehicleHandle >= 0 && currentDriverHandle == playerHandle;
        if (isDriving)
        {
            if (!g_lapd1DrivingWeaponSuppressed ||
                g_lapd1DrivingWeaponPedHandle != playerHandle)
            {
                g_lapd1SavedDrivingWeapon = GetPedCurrentWeaponType(playerHandle);
                g_lapd1DrivingWeaponPedHandle = playerHandle;
                g_lapd1DrivingWeaponVehicleHandle = currentVehicleHandle;
                g_lapd1DrivingWeaponSuppressed = true;
                WriteLog("INFO", "Player driving weapon state saved. vehicle=%d weapon=%d.",
                    currentVehicleHandle, g_lapd1SavedDrivingWeapon);
            }
            else if (g_lapd1DrivingWeaponVehicleHandle != currentVehicleHandle)
            {
                // Keep the original saved weapon if a seat/vehicle transition
                // occurs without an intervening game-thread update.
                g_lapd1DrivingWeaponVehicleHandle = currentVehicleHandle;
            }
            if (GetPedCurrentWeaponType(playerHandle) != 0)
            {
                ScriptCommand(0x01B9).I(playerHandle).I(0).Run();
                WriteLog("INFO", "Player driver weapon temporarily set to unarmed. vehicle=%d.",
                    currentVehicleHandle);
            }
            if (g_lapd1LastDrivenVehicleHandle != currentVehicleHandle)
            {
                g_lapd1LastDrivenVehicleHandle = currentVehicleHandle;
                WriteLog("INFO", "Player entered driver seat. Keeping the selected weapon hidden while driving. vehicle=%d.",
                    currentVehicleHandle);
            }
            return;
        }
        if (g_lapd1DrivingWeaponSuppressed)
        {
            if (g_lapd1DrivingWeaponPedHandle == playerHandle &&
                g_lapd1SavedDrivingWeapon >= 0 && g_lapd1SavedDrivingWeapon <= 46 &&
                GetPedCurrentWeaponType(playerHandle) != g_lapd1SavedDrivingWeapon)
            {
                ScriptCommand(0x01B9).I(playerHandle).I(g_lapd1SavedDrivingWeapon).Run();
                WriteLog("INFO", "Player restored the previously selected weapon after leaving the driver seat. weapon=%d.",
                    g_lapd1SavedDrivingWeapon);
            }
            g_lapd1DrivingWeaponSuppressed = false;
            g_lapd1DrivingWeaponPedHandle = -1;
            g_lapd1DrivingWeaponVehicleHandle = -1;
            g_lapd1SavedDrivingWeapon = -1;
        }
        if (currentVehicleHandle >= 0 && currentVehicleHandle == g_lapd1LastDrivenVehicleHandle)
        {
            g_lapd1LastDrivenVehicleHandle = -1;
        }
        else if (g_lapd1LastDrivenVehicleHandle >= 0)
        {
            const int previousVehicle = g_lapd1LastDrivenVehicleHandle;
            void* vehicle = g_getVehicle ? g_getVehicle(previousVehicle) : nullptr;
            if (vehicle)
            {
                const int driverAfterExit = GetVehicleDriverHandle(previousVehicle);
                if (driverAfterExit == playerHandle) return;
                if (driverAfterExit < 0)
                {
                    ScriptCommand(0x0918).I(previousVehicle).I(0).Run();
                    WriteLog("INFO", "LAPD1 exited the driver seat. Vehicle engine switched off. vehicle=%d.",
                        previousVehicle);
                }
                else
                {
                    WriteLog("INFO", "LAPD1 left the vehicle but another driver took the seat. Engine state preserved. vehicle=%d driver=%d.",
                        previousVehicle, driverAfterExit);
                }
            }
            g_lapd1LastDrivenVehicleHandle = -1;
        }
    }

    // GTA updates the driver's arm/hand steering associations from this
    // per-vehicle routine. Skip those updates only for the local LAPD1 player
    // while they are actually driving, leaving the current seated pose fixed.
    // Passenger peds and every other skin continue through the native routine.
    void HookProcessDrivingAnims(void* vehicle, void* driver, uint8_t blend)
    {
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!g_unloading && player && driver == player && IsLAPD1Player(player))
        {
            const int playerHandle = g_getPedRef ? g_getPedRef(player) : -1;
            const int vehicleHandle = playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1;
            if (vehicleHandle >= 0 && GetVehicleDriverHandle(vehicleHandle) == playerHandle)
                return;
        }

        if (g_originalProcessDrivingAnims)
            g_originalProcessDrivingAnims(vehicle, driver, blend);
    }

    void HookObjectRender(void* object)
    {
        if (!object)
            return;
        PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_OBJECT_RENDER);
        void* rwObject = *reinterpret_cast<void**>((uint8_t*)object + 0x20);
        if (!policeai::ShouldRenderObjectWithRwInstance(true, rwObject != nullptr))
        {
            static std::atomic_flag warningLogged = ATOMIC_FLAG_INIT;
            if (!warningLogged.test_and_set(std::memory_order_relaxed))
            {
                WriteLog("WARN", "Skipped CObject::Render because the object's RenderWare instance is null. object=%p.",
                    object);
            }
            return;
        }
        if (g_originalObjectRender)
            g_originalObjectRender(object);
    }

    void* HookCreateUpgradeAtomic(void* vehicle, void* modelInfo, const void* upgradePosn,
        void* parentComponent, bool isDamaged)
    {
        PoliceCrashContextScope crashContext(POLICE_CRASH_STAGE_VEHICLE_UPGRADE);
        if (!vehicle || !modelInfo)
            return nullptr;

        // The exact 2.11.311 CreateUpgradeAtomic implementation calls the
        // model-info virtual CreateInstance() and immediately dereferences its
        // result at +0x08 without checking for null. Atomic model info stores
        // its source RenderWare object at +0x40. Damage-atomic model info uses
        // +0x40 normally and +0x48 while the damaged-version flag is active.
        void** vtable = *reinterpret_cast<void***>(modelInfo);
        void* createInstanceMethod = vtable ? vtable[11] : nullptr;
        void* sourceRwObject = nullptr;
        bool recognizedModelInfo = false;
        if ((uintptr_t)createInstanceMethod == g_atomicModelInfoCreateInstance)
        {
            recognizedModelInfo = true;
            sourceRwObject = *reinterpret_cast<void**>((uint8_t*)modelInfo + 0x40);
        }
        else if ((uintptr_t)createInstanceMethod == g_damageAtomicModelInfoCreateInstance)
        {
            recognizedModelInfo = true;
            const bool createDamagedVersion = g_damageAtomicCreateDamagedVersion &&
                *g_damageAtomicCreateDamagedVersion != 0;
            const size_t sourceOffset = createDamagedVersion ? 0x48 : 0x40;
            sourceRwObject = *reinterpret_cast<void**>((uint8_t*)modelInfo + sourceOffset);
        }

        if (recognizedModelInfo &&
            !policeai::ShouldCreateVehicleUpgradeAtomic(true, true, sourceRwObject != nullptr))
        {
            static std::atomic_flag warningLogged = ATOMIC_FLAG_INIT;
            if (!warningLogged.test_and_set(std::memory_order_relaxed))
            {
                WriteLog("WARN", "Skipped CVehicle::CreateUpgradeAtomic because the upgrade model's source RenderWare instance is not loaded. vehicle=%p model_info=%p damaged=%d.",
                    vehicle, modelInfo, isDamaged ? 1 : 0);
            }
            return nullptr;
        }

        return g_originalCreateUpgradeAtomic
            ? g_originalCreateUpgradeAtomic(vehicle, modelInfo, upgradePosn, parentComponent, isDamaged)
            : nullptr;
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

        // Native COP weapon skill selects GTA's colt_cop aiming and firing
        // associations. Apply it to the LAPD1 player, precinct officers, and
        // managed County Sheriff deputies carrying the Colt .45.
        const int pedModel = ped ? *(int16_t*)((uint8_t*)ped + kPedModel) : -1;
        const int pedHandle = ped && g_getPedRef ? g_getPedRef(ped) : -1;
        const bool isManagedLAPDOfficer = pedHandle >= 0 && IsOfficerHandle(pedHandle) &&
            (policeai::IsLAPDBackupPedModel(pedModel) || policeai::IsRuralSheriffPedModel(pedModel));
        const bool isLAPD1Player = ped && ped == (g_findPlayerPed ? g_findPlayerPed(-1) : nullptr) &&
            IsLAPD1Player(ped);
        if (g_enabled && g_colt45AnimationLoaded && weaponType == kColt45WeaponType &&
            (isLAPD1Player || isManagedLAPDOfficer))
        {
            if (!g_coltCopSkillUseLogged)
            {
                WriteLog("INFO", "LAPD1 player, precinct officer, or County Sheriff deputy requested native COP Colt .45 skill 3 for default aiming and shooting animations.");
                g_coltCopSkillUseLogged = true;
            }
            return kColt45CopWeaponSkill;
        }

        return originalSkill;
    }

    // GTA's global speech contexts are translated through the active ped speech
    // entity. Model 280 is configured as VOICE_EMG_LAPD1 in the game's ped data.
    constexpr uint16_t kSpeechContextWander = 45; // CTX_GLOBAL_CHAT is the native walking chatter context used by CTaskComplexWander.
    constexpr uint16_t kSpeechContextSolo = 199; // CTX_GLOBAL_SOLO provides additional original LAPD1 patrol phrases.
    constexpr uint16_t kSpeechContextSearch = 180; // CTX_GLOBAL_SEARCH provides an original nearby-suspect callout.
    constexpr uint16_t kSpeechContextChaseFoot = 43;
    constexpr uint16_t kSpeechContextTarget = 220; // CTX_GLOBAL_TARGET maps to EMG_TARGET, which has LAPD1 recordings
    constexpr size_t kPedSpeechOffset = 0x340; // Verified CPed::m_pedSpeech in SA:COOP Android 2.11.311.
    constexpr size_t kPedSpeechInitializedOffset = 0xB8;
    constexpr size_t kPedSpeechAudioPedTypeOffset = 0xBA;
    constexpr size_t kPedSpeechVoiceIdOffset = 0xBC;
    constexpr size_t kPedSpeechPlayingOffset = 0xC0;
    constexpr size_t kPedSpeechDisabledOffset = 0xC1;
    constexpr size_t kPedSpeechScriptsDisabledOffset = 0xC2;
    constexpr size_t kPedSpeechSoundIdOffset = 0xD0;
    constexpr size_t kPedSpeechBankIdOffset = 0xD2;
    constexpr size_t kPedSpeechSlotOffset = 0xD4;
    constexpr size_t kPedSpeechContextOffset = 0xDC;
    constexpr int16_t kLAPD1AudioPedType = 1; // PED_TYPE_EMG, not the voice enum.
    constexpr int16_t kLAPD1VoiceId = 13; // VOICE_EMG_LAPD1 within PED_TYPE_EMG.

#if defined(__aarch64__)
    bool IsLAPD1SpeechContextSupported(uint16_t context)
    {
        // Verified in the native EMG speech lookup table for VOICE_EMG_LAPD1.
        // CanPedSayGlobalContext is a reverse-engineering helper, not an
        // exported Android game symbol, so validate the supported contexts
        // against the exact context mappings instead of resolving a fake API.
        return context == kSpeechContextWander ||
            context == kSpeechContextSolo ||
            context == kSpeechContextSearch ||
            context == kSpeechContextChaseFoot ||
            context == kSpeechContextTarget;
    }
#endif

    bool InitialiseLAPD1PlayerSpeech(void* player)
    {
        if (!player || !IsLAPD1Player(player))
            return false;
#if !defined(__aarch64__)
        // The 0x340 speech-member offset is verified for the 2.11.311 ARM64
        // build only. Do not apply that layout to ARMv7.
        return false;
#else
        if (g_lapd1SpeechPed != player)
        {
            g_lapd1SpeechPed = player;
            g_lapd1SpeechReady = false;
            g_lapd1SpeechInitWarningLogged = false;
            g_lapd1SpeechInitRetryAtMs = 0;
            g_lapd1SpeechSampleValid = false;
            g_lapd1SpeechLastSampleMs = 0;
            g_lapd1LastWalkVoiceMs = 0;
            g_lapd1NextPatrolVoiceUsesSolo = false;
            g_lapd1LastSearchVoiceMs = 0;
            g_lapd1LastChaseVoiceMs = 0;
            g_lapd1ChaseCandidateHandle = -1;
            g_lapd1ChaseLastDistance = 0.0f;
            g_lapd1ChaseLastSampleMs = 0;
            g_lapd1ChaseStartedMs = 0;
            g_lapd1ChaseClosingSamples = 0;
            g_lapd1ChaseActive = false;
            g_lapd1ChaseLastActiveMs = 0;
            g_lapd1LastKillVoiceMs = 0;
            g_lapd1NextVoiceAttemptMs = 0;
            g_lapd1LastDiagnosticMs = 0;
            g_lapd1PendingKillVoice = false;
            g_lapd1ReportedKillHandles.clear();
        }
        if (g_lapd1SpeechReady)
            return true;

        const uint64_t now = NowMs();
        if (now < g_lapd1SpeechInitRetryAtMs)
            return false;
        g_lapd1SpeechInitRetryAtMs = now + 2000;

        if (!g_pedSpeechStop || !g_pedSpeechInitialise || !g_pedSpeechEnableScriptSpeech || !g_pedSayContext)
        {
            if (!g_lapd1SpeechInitWarningLogged)
            {
                WriteLog("WARN", "LAPD1 voice setup waiting for Android CPed::Say, speech stop, speech initialize, or EnablePedSpeechForScriptSpeech symbols.");
                g_lapd1SpeechInitWarningLogged = true;
            }
            return false;
        }

        // Changing the local player's model does not reliably rebuild the
        // embedded speech entity. Recreate it from model 280's native
        // CPedModelInfo, exactly as SA:COOP does when applying a player skin.
        // Initialise(entity, player) sets the emergency audio type and the
        // LAPD1 voice ID. Keep a byte-for-byte backup so a model without a
        // usable voice cannot destroy the previous working speech entity.
        uint8_t* speech = (uint8_t*)player + kPedSpeechOffset;
        uint8_t previousSpeech[0x130];
        std::memcpy(previousSpeech, speech, sizeof(previousSpeech));
        const bool wasInitialized = speech[kPedSpeechInitializedOffset] != 0;
        // Match SA:COOP's verified player-skin path: stop the entity before
        // rebuilding it, even if its playing flag is stale or inconsistent.
        g_pedSpeechStop(speech);

        g_pedSpeechInitialise(speech, player);

        const bool initialized = speech[kPedSpeechInitializedOffset] != 0;
        const int audioPedType = initialized
            ? *(const int16_t*)(speech + kPedSpeechAudioPedTypeOffset) : -1;
        const int voiceId = initialized
            ? *(const int16_t*)(speech + kPedSpeechVoiceIdOffset) : -1;
        if (!initialized || audioPedType != kLAPD1AudioPedType || voiceId != kLAPD1VoiceId)
        {
            // SA:COOP's player-skin path preserves the prior entity when a
            // model has no voice. Do the same if native LAPD1 initialization
            // unexpectedly fails or resolves a different voice mapping.
            std::memcpy(speech, previousSpeech, sizeof(previousSpeech));
            if (!g_lapd1SpeechInitWarningLogged)
            {
                WriteLog("WARN", "Native LAPD1 speech reinitialization did not produce the expected voice. initialized=%u audio_ped_type=%d expected_type=%d voice_id=%d expected_voice=%d. Previous speech entity restored.",
                    initialized ? 1u : 0u, audioPedType, (int)kLAPD1AudioPedType,
                    voiceId, (int)kLAPD1VoiceId);
                g_lapd1SpeechInitWarningLogged = true;
            }
            return false;
        }

        g_lapd1SpeechReady = true;
        g_lapd1SpeechInitWarningLogged = false;
        WriteLog("INFO", "Native LAPD1 speech entity initialized from model 280. initialized=%u audio_ped_type=%d voice_id=%d previous_initialized=%u coop_add_say_event=%d coop_load_play=%d.",
            (unsigned)speech[kPedSpeechInitializedOffset], audioPedType, voiceId,
            wasInitialized ? 1u : 0u,
            g_pedSpeechAddSayEventSymbol ? 1 : 0, g_pedSpeechLoadAndPlaySymbol ? 1 : 0);
        return true;
#endif
    }

    bool SayLAPD1PoliceContext(void* player, uint16_t context)
    {
        if (!player || !g_lapd1SpeechReady || !g_pedSayContext)
            return false;
        const uint64_t now = NowMs();
        if (now < g_lapd1NextVoiceAttemptMs)
            return false;
#if defined(__aarch64__)
        uint8_t* speechEntity = (uint8_t*)player + kPedSpeechOffset;
        // CPed::Say routes through AddSayEvent, whose native guard rejects all
        // requests while m_IsSpeechForScriptsDisabled is set. overrideSilence
        // only bypasses m_IsSpeechDisabled, not this separate flag. SA:COOP can
        // leave this flag set across player model changes, so explicitly restore
        // normal speech eligibility before asking the native context lookup.
        if (g_pedSpeechEnableScriptSpeech)
            g_pedSpeechEnableScriptSpeech(speechEntity);
        const bool supportedContext = IsLAPD1SpeechContextSupported(context);
        if (!supportedContext)
        {
            WriteLog("WARN", "LAPD1 context is not present in the verified EMG/LAPD1 lookup table. context=%u audio_ped_type=%d voice_id=%d.",
                (unsigned)context, *(int16_t*)(speechEntity + kPedSpeechAudioPedTypeOffset),
                *(int16_t*)(speechEntity + kPedSpeechVoiceIdOffset));
            return false;
        }
#endif
        // Do not gate requests on GetPedTalking(). The player speech entity can
        // retain a stale "playing" flag after a model/audio-entity transition,
        // which would suppress every later LAPD1 line indefinitely. CPed::Say
        // and CAEPedSpeechAudioEntity::AddSayEvent already arbitrate occupied
        // speech slots and return -1 when the native audio system cannot play.
        // Let that native result decide whether this request succeeded.

        // This is the locally controlled player ped, not an ambient NPC.
        // Explicitly bypass the ambient-silence gate so LAPD1 player lines
        // remain audible while retaining the calm native speech contexts.
        const int16_t soundId = g_pedSayContext(player, context, 0, 1.0f, true, true, false);
#if defined(__aarch64__)
        const uint8_t* speech = (const uint8_t*)player + kPedSpeechOffset;
        const int audioPedType = *(const int16_t*)(speech + kPedSpeechAudioPedTypeOffset);
        const int voiceId = *(const int16_t*)(speech + kPedSpeechVoiceIdOffset);
        const int playing = speech[kPedSpeechPlayingOffset];
        const int speechDisabled = speech[kPedSpeechDisabledOffset];
        const int scriptsDisabled = speech[kPedSpeechScriptsDisabledOffset];
        const int allSpeechDisabled = g_pedSpeechAllDisabledSymbol ? *(const bool*)g_pedSpeechAllDisabledSymbol : -1;
        const int contextUsable = IsLAPD1SpeechContextSupported(context) ? 1 : 0;
        const int wideScreen = g_pedSpeechCameraSymbol ? *((const uint8_t*)g_pedSpeechCameraSymbol + 0x43) : -1;
        const int actualSound = *(const int16_t*)(speech + kPedSpeechSoundIdOffset);
        const int actualBank = *(const int16_t*)(speech + kPedSpeechBankIdOffset);
        const int actualSlot = *(const int16_t*)(speech + kPedSpeechSlotOffset);
        const int actualContext = *(const int16_t*)(speech + kPedSpeechContextOffset);
#else
        const int audioPedType = -1, voiceId = -1, playing = -1, speechDisabled = -1, scriptsDisabled = -1, allSpeechDisabled = -1, contextUsable = -1, wideScreen = -1, actualSound = -1, actualBank = -1, actualSlot = -1, actualContext = -1;
#endif
        if (soundId < 0)
        {
            // A missing/temporarily unavailable phrase must not consume the
            // 25-second patrol or 10-second pursuit cooldown.
            g_lapd1NextVoiceAttemptMs = now + (context == kSpeechContextWander ? 80 : 1800);
            WriteLog("WARN", "LAPD1 speech request rejected. context=%u usable=%d audio_ped_type=%d voice_id=%d playing=%d speech_disabled=%d scripts_disabled=%d all_disabled=%d widescreen=%d sound=%d bank=%d slot=%d entity_context=%d.",
                (unsigned)context, contextUsable, audioPedType,
                voiceId,
                playing, speechDisabled, scriptsDisabled, allSpeechDisabled, wideScreen,
                actualSound, actualBank, actualSlot, actualContext);
            return false;
        }

        g_lapd1NextVoiceAttemptMs = now + 1200;
        WriteLog("INFO", "LAPD1 speech request accepted through native CPed::Say. SA:COOP G_PED_SPEECH bridge symbols=%d context=%u returned_sound=%d audio_ped_type=%d playing=%d sound=%d bank=%d slot=%d entity_context=%d.",
            g_pedSpeechAddSayEventSymbol && g_pedSpeechLoadAndPlaySymbol ? 1 : 0,
            (unsigned)context, (int)soundId, audioPedType, playing, actualSound, actualBank, actualSlot, actualContext);
        return true;
    }

    void UpdateLAPD1Voice(void* player, uint64_t now)
    {
        if (!player || !IsLAPD1Player(player))
        {
            if (g_lapd1SpeechPed)
            {
                g_lapd1SpeechPed = nullptr;
                g_lapd1SpeechReady = false;
                g_lapd1SpeechSampleValid = false;
                g_lapd1LastDiagnosticMs = 0;
                g_lapd1ChaseCandidateHandle = -1;
                g_lapd1ChaseLastSampleMs = 0;
                g_lapd1ChaseStartedMs = 0;
                g_lapd1ChaseClosingSamples = 0;
                g_lapd1ChaseActive = false;
                g_lapd1ChaseLastActiveMs = 0;
                g_lapd1PendingKillVoice = false;
                g_lapd1ReportedKillHandles.clear();
            }
            return;
        }

        if (!InitialiseLAPD1PlayerSpeech(player))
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
                if (map && IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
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
                        if (!victim || IsSaCoopPlayerCopy(victim) || IsMirroredPoliceOfficerPed(victim) ||
                            *(float*)((uint8_t*)victim + kPedHealth) > 0.0f)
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
            // CTX_GLOBAL_TARGET (220) maps to EMG_TARGET and has LAPD1 phrases.
            if (SayLAPD1PoliceContext(player, kSpeechContextTarget))
            {
                g_lapd1LastKillVoiceMs = now;
                g_lapd1PendingKillVoice = false;
                WriteLog("INFO", "Played LAPD1 EMG_TARGET response after confirmed player-attributed pedestrian kill.");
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

        const bool inVehicle = IsInVehicle(player);
        const int nearbyCriminal = inVehicle ? -1 : FindNearestPoliceVoiceSuspect(player, 18.0f);
        const bool talking = g_pedGetTalking ? g_pedGetTalking(player) : false;
        if (now >= g_lapd1LastDiagnosticMs + 10000)
        {
#if defined(__aarch64__)
            const uint8_t* speech = (const uint8_t*)player + kPedSpeechOffset;
            const int audioType = *(const int16_t*)(speech + kPedSpeechAudioPedTypeOffset);
            const int voiceId = *(const int16_t*)(speech + kPedSpeechVoiceIdOffset);
            WriteLog("INFO", "LAPD1 voice diagnostic: model=%d ready=%d audio_ped_type=%d voice_id=%d expected_type=%d expected_voice=%d initialized=%u playing=%u say_context=%d get_talking=%d talking=%d in_vehicle=%d speed=%.2f suspect=%d pending_kill=%d.",
                (int)*(int16_t*)((uint8_t*)player + kPedModel), g_lapd1SpeechReady ? 1 : 0,
                audioType, voiceId, (int)kLAPD1AudioPedType, (int)kLAPD1VoiceId,
                speech[kPedSpeechInitializedOffset], speech[kPedSpeechPlayingOffset],
                g_pedSayContext ? 1 : 0, g_pedGetTalking ? 1 : 0,
                talking ? 1 : 0, inVehicle ? 1 : 0, speed, nearbyCriminal,
                g_lapd1PendingKillVoice ? 1 : 0);
#else
            WriteLog("WARN", "LAPD1 native speech is disabled on ARMv7 because the speech entity layout is not verified for that ABI.");
#endif
            g_lapd1LastDiagnosticMs = now;
        }

        if (inVehicle)
        {
            g_lapd1ChaseCandidateHandle = -1;
            g_lapd1ChaseLastSampleMs = 0;
            g_lapd1ChaseStartedMs = 0;
            g_lapd1ChaseClosingSamples = 0;
            g_lapd1ChaseActive = false;
            g_lapd1ChaseLastActiveMs = 0;
            return;
        }

        // A nearby criminal or gang member is not automatically a pursuit target.
        // Confirm a chase from a sustained closing sprint, then keep the same
        // suspect locked while the officer continues running after them. Do not
        // clear the chase just because the suspect briefly gains distance or
        // another nearby ped becomes the nearest candidate.
        bool activelyChasing = false;
        int chaseSuspectHandle = -1;
        if (!inVehicle && g_getPed)
        {
            int candidateHandle = g_lapd1ChaseCandidateHandle >= 0
                ? g_lapd1ChaseCandidateHandle : nearbyCriminal;
            void* suspect = candidateHandle >= 0 ? g_getPed(candidateHandle) : nullptr;
            bool suspectValid = false;
            float suspectDistance = 0.0f;
            if (suspect && suspect != player && !IsSaCoopPlayerCopy(suspect) &&
                !IsMirroredPoliceOfficerPed(suspect) &&
                *(float*)((uint8_t*)suspect + kPedHealth) > 0.0f &&
                !IsInVehicle(suspect) &&
                *(int8_t*)((uint8_t*)suspect + kPedArea) == *(int8_t*)((uint8_t*)player + kPedArea))
            {
                const int suspectType = *(int32_t*)((uint8_t*)suspect + kPedType);
                const bool criminalOrGang = suspectType == kCriminalPedType ||
                    (suspectType >= kFirstGangPedType && suspectType <= kLastGangPedType);
                const bool engagedWithPlayer = IsLAPD1PedEngagedWithPlayer(
                    player, playerHandle, candidateHandle, suspect);
                suspectDistance = std::sqrt(DistanceSquared(position, PedPosition(suspect)));
                suspectValid = (criminalOrGang || engagedWithPlayer) && suspectDistance <=
                    (g_lapd1ChaseActive ? 30.0f : 18.0f);
            }

            const bool engagedWithPlayer = suspectValid &&
                IsLAPD1PedEngagedWithPlayer(player, playerHandle, candidateHandle, suspect);
            if (suspectValid && speed >= 1.5f)
            {
                if (g_lapd1ChaseCandidateHandle != candidateHandle)
                {
                    g_lapd1ChaseCandidateHandle = candidateHandle;
                    g_lapd1ChaseLastDistance = suspectDistance;
                    g_lapd1ChaseLastSampleMs = now;
                    g_lapd1ChaseStartedMs = 0;
                    g_lapd1ChaseClosingSamples = 0;
                    g_lapd1ChaseActive = false;
                    g_lapd1ChaseLastActiveMs = 0;
                }
                else if (!g_lapd1ChaseActive)
                {
                    if (engagedWithPlayer)
                    {
                        // A live player lock or confirmed damage event is
                        // stronger evidence than distance samples. Require a
                        // short continuous run, but do not demand that the
                        // suspect move closer while fleeing at a similar pace.
                        if (g_lapd1ChaseClosingSamples == 0)
                            g_lapd1ChaseStartedMs = now;
                        g_lapd1ChaseClosingSamples = 2;
                    }
                    else if (g_lapd1ChaseLastSampleMs && now > g_lapd1ChaseLastSampleMs)
                    {
                        const float elapsed = (float)(now - g_lapd1ChaseLastSampleMs) / 1000.0f;
                        const float closingSpeed = elapsed > 0.0f ?
                            (g_lapd1ChaseLastDistance - suspectDistance) / elapsed : 0.0f;
                        if (closingSpeed >= 0.10f)
                        {
                            if (g_lapd1ChaseClosingSamples == 0)
                                g_lapd1ChaseStartedMs = now;
                            ++g_lapd1ChaseClosingSamples;
                        }
                        else
                        {
                            g_lapd1ChaseStartedMs = 0;
                            g_lapd1ChaseClosingSamples = 0;
                        }
                    }
                    if (g_lapd1ChaseClosingSamples >= 2 && g_lapd1ChaseStartedMs &&
                        now - g_lapd1ChaseStartedMs >= 400)
                    {
                        g_lapd1ChaseActive = true;
                        g_lapd1ChaseLastActiveMs = now;
                        WriteLog("INFO", "LAPD1 foot pursuit confirmed and target locked. suspect=%d distance=%.1f speed=%.2f.",
                            candidateHandle, suspectDistance, speed);
                    }
                }

                if (g_lapd1ChaseActive)
                {
                    // A running officer remains in pursuit even if the suspect
                    // changes pace or briefly opens the gap. The short grace
                    // period only applies when the officer stops sprinting.
                    if (speed >= 1.5f)
                        g_lapd1ChaseLastActiveMs = now;
                    activelyChasing = true;
                    chaseSuspectHandle = candidateHandle;
                }
                g_lapd1ChaseLastDistance = suspectDistance;
                g_lapd1ChaseLastSampleMs = now;
            }
            else if (g_lapd1ChaseActive)
            {
                const bool stillWithinGrace = g_lapd1ChaseLastActiveMs &&
                    now >= g_lapd1ChaseLastActiveMs &&
                    now - g_lapd1ChaseLastActiveMs <= 2500;
                if (suspectValid && stillWithinGrace && speed >= 1.0f)
                {
                    activelyChasing = true;
                    chaseSuspectHandle = g_lapd1ChaseCandidateHandle;
                }
                else if (!stillWithinGrace || !suspectValid)
                {
                    g_lapd1ChaseCandidateHandle = -1;
                    g_lapd1ChaseLastSampleMs = 0;
                    g_lapd1ChaseStartedMs = 0;
                    g_lapd1ChaseClosingSamples = 0;
                    g_lapd1ChaseActive = false;
                    g_lapd1ChaseLastActiveMs = 0;
                }
            }
            else if (g_lapd1ChaseCandidateHandle >= 0)
            {
                // Keep an unconfirmed candidate only while it remains valid.
                if (!suspectValid)
                {
                    g_lapd1ChaseCandidateHandle = -1;
                    g_lapd1ChaseLastSampleMs = 0;
                    g_lapd1ChaseStartedMs = 0;
                    g_lapd1ChaseClosingSamples = 0;
                }
                else
                {
                    // A walking or stationary interval breaks the initial
                    // closing-sprint confirmation. It must not accumulate
                    // samples across separate attempts to start a chase.
                    g_lapd1ChaseStartedMs = 0;
                    g_lapd1ChaseClosingSamples = 0;
                    g_lapd1ChaseLastDistance = suspectDistance;
                    g_lapd1ChaseLastSampleMs = now;
                }
            }
        }

        if (activelyChasing)
        {
            if (now - g_lapd1LastChaseVoiceMs >= 8000 &&
                SayLAPD1PoliceContext(player, kSpeechContextChaseFoot))
            {
                g_lapd1LastChaseVoiceMs = now;
                WriteLog("INFO", "Played LAPD1 EMG_CHASE_FOOT voice context during sustained pursuit. suspect=%d speed=%.2f closing_samples=%d.",
                    chaseSuspectHandle, speed, g_lapd1ChaseClosingSamples);
            }
            return;
        }

        // A nearby criminal who is not yet being chased can trigger the
        // original LAPD1 SEARCH line. Keep this separate from the normal patrol
        // loop so the tactical phrase is only used when a suspect is nearby.
        if (nearbyCriminal >= 0 && speed >= 0.15f &&
            now - g_lapd1LastSearchVoiceMs >= 24000)
        {
            void* nearbyPed = g_getPed ? g_getPed(nearbyCriminal) : nullptr;
            if (nearbyPed)
            {
                const int nearbyType = *(int32_t*)((uint8_t*)nearbyPed + kPedType);
                const bool criminalOrGang = nearbyType == kCriminalPedType ||
                    (nearbyType >= kFirstGangPedType && nearbyType <= kLastGangPedType);
                if (criminalOrGang && SayLAPD1PoliceContext(player, kSpeechContextSearch))
                {
                    g_lapd1LastSearchVoiceMs = now;
                    g_lapd1LastWalkVoiceMs = now;
                    WriteLog("INFO", "Played LAPD1 native EMG_SEARCH callout near a criminal or gang suspect. suspect=%d speed=%.2f.",
                        nearbyCriminal, speed);
                    return;
                }
            }
        }

        // The original LAPD1 voice bank has more patrol dialogue than the
        // three-line EMG_CHAT pool. Alternate native CHAT and SOLO contexts
        // while walking, wandering, or running so the same short pool does not
        // exhaust after the first few lines. Both contexts use original game audio.
        if (speed >= 0.15f && speed < 7.0f && now - g_lapd1LastWalkVoiceMs >= 16000)
        {
            const uint16_t patrolContext = g_lapd1NextPatrolVoiceUsesSolo
                ? kSpeechContextSolo : kSpeechContextWander;
            if (SayLAPD1PoliceContext(player, patrolContext))
            {
                g_lapd1LastWalkVoiceMs = now;
                g_lapd1NextPatrolVoiceUsesSolo = !g_lapd1NextPatrolVoiceUsesSolo;
                WriteLog("INFO", "Played LAPD1 native %s on-foot patrol chatter. speed=%.2f suspect_nearby=%d.",
                    patrolContext == kSpeechContextSolo ? "EMG_SOLO" : "EMG_CHAT",
                    speed, nearbyCriminal);
            }
        }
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

        if (!policeai::ShouldAutoDispatchSwat(wantedLevel, g_swatWantedDispatchTriggered))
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
            DeleteCruiser();        }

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
            float spawnHeadingDegrees = 0.0f;
            Vec3 roadSpawn{};
            if (!FindSafeVehicleRoadTarget(spawn, roadSpawn, &spawnHeadingDegrees))
            {
                WriteLog("WARN", "Patrol cruiser spawn has no nearby valid GTA car-path node. Skipping unsafe off-road spawn.");
                Toast("No safe nearby road position is available for the patrol cruiser.");
                g_pendingCruiserSpawn = false;
                return;
            }
            spawn = roadSpawn;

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

            ScriptCommand(0x0175).I(carHandle).F(spawnHeadingDegrees).Run(); // Align the cruiser with the selected GTA road node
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

        if (g_cruiserSirenActive)
        {
            ScriptCommand(0x0397).I(g_cruiserHandle).I(0).Run();
            g_cruiserSirenActive = false;
        }
        if (g_lastCruiserOrderMs && now - g_lastCruiserOrderMs < 5000)
            return;

        const Vec3 playerPosition = PedPosition(player);
        const float heading = *(float*)((uint8_t*)player + 0x6C4);
        const float sideAngle = heading + 1.5707963f;
        const Vec3 target{
            playerPosition.x + std::cos(sideAngle) * 7.0f,
            playerPosition.y + std::sin(sideAngle) * 7.0f,
            playerPosition.z
        };
        const float speed = 12.0f;
        Vec3 roadTarget{};
        if (!FindSafeVehicleRoadTarget(target, roadTarget))
        {
            ScriptCommand(0x00AD).I(g_cruiserHandle).F(0.0f).Run();
            WriteLog("WARN", "Patrol cruiser has no safe nearby GTA car-path node for its escort position. Holding rather than cutting across structures. vehicle=%d.", g_cruiserHandle);
            g_lastCruiserOrderMs = now;
            return;
        }

        ScriptCommand(0x05D1)
            .I(g_cruiserDriverHandle)
            .I(g_cruiserHandle)
            .F(roadTarget.x)
            .F(roadTarget.y)
            .F(roadTarget.z)
            .F(speed)
            .I(0)
            .I(kLAPDCruiserModel)
            .I(policeai::kEmergencyDrivingStyle)
            .Run(); // Native GTA pathfinding to a validated car-path node
        g_lastCruiserOrderMs = now;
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

    void HandleAction(int action, void* player)
    {
        if (action == 30)
        {
            RequestNpcRevive(player);
            return;
        }

        const std::vector<int> localSquad = GetLocalPlayerSquad(player);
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

        if (action != 2 && action != 3 && action != 11 && action != 20 && action != 21 && action != 22 && action != 30 &&
            action != 25 && action != 26 && action != 27 && action != 28 && action != 29 && g_officers.empty() && g_pendingBackup <= 0)
        {
            WriteLog("WARN", "Action %d rejected because no officers are assigned.", action);
            Toast("Call backup first to assign officers to your team.");
            return;
        }

        WriteLog("INFO", "Executing Police AI action %d.", action);
        switch (action)
        {
            case 2:
            {
                const size_t queuedBefore = g_backupRequestQueue.size();
                RequestBackup(player);
                if (g_backupRequestQueue.size() > queuedBefore)
                    RequestPoliceBikeBackup(player, true);
                break;
            }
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
            case 6:
                SetMode(OfficerMode::Follow);
                Toast("Officers following your position.");
                break;
            case 7:
                SetMode(OfficerMode::Hold);
                Toast("Officers holding position.");
                break;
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
                    const bool playerInVehicle = ResolvePlayerOccupiedVehicle(player,
                        playerHandle, playerVehicleHandle, playerVehicleModel,
                        playerVehicleDriver, playerIsOnBike);
                    WriteLog(playerInVehicle ? "INFO" : "WARN",
                        "USE CRUISER button vehicle check. player=%d selected_vehicle=%d model=%d driver=%d is_bike=%d occupied=%d.",
                        playerHandle, playerVehicleHandle, playerVehicleModel,
                        playerVehicleDriver, playerIsOnBike ? 1 : 0,
                        playerInVehicle ? 1 : 0);
                    if (!playerInVehicle)
                    {
                        Toast("Police AI could not confirm that you are inside a vehicle. Check policeai.log for vehicle details.");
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
                // Cancel a dispatch drive still under way. Otherwise its seat
                // retries and the escort exit orders fight each other.
                if (g_backupVehicleHandle >= 0 && !g_backupArrivalHandled && !g_backupIsHelicopter)
                {
                    g_backupArrivalHandled = true;
                    g_backupArrivalHandledAtMs = NowMs();
                    g_backupNextExitTaskAtMs = NowMs();
                    ScriptCommand(0x00A9).I(g_backupVehicleHandle).Run();
                }
                for (int handle : localSquad)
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
                for (int handle : localSquad)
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
                DispatchCruiser(player);
                break;
            case 21:
                DeleteCruiser();
                Toast("Patrol cruiser AI dismissed. Occupied vehicles are preserved.");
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

    void PruneOfficers(uint64_t now)
    {
        std::vector<int> removedHandles;
        auto shouldRemove = [&](int handle)
        {
            if (handle < 0)
                return true;
            void* ped = g_getPed ? g_getPed(handle) : nullptr;
            const bool current = ped && (!g_getPedRef ||
                policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)));
            if (!current)
            {
                auto missing = std::find_if(g_missingOfficerStates.begin(),
                    g_missingOfficerStates.end(),
                    [handle](const MissingOfficerState& item) { return item.handle == handle; });
                if (missing == g_missingOfficerStates.end())
                {
                    g_missingOfficerStates.push_back({handle, now});
                    WriteLog("WARN", "Managed officer temporarily unavailable. Keeping its squad and task references during the SA:COOP streaming grace period. officer=%d grace_ms=%llu.",
                        handle, (unsigned long long)policeai::kMissingOfficerGraceMs);
                    return false;
                }
                if (policeai::ShouldRetainTemporarilyMissingOfficer(
                        now, missing->firstMissingAtMs))
                    return false;
                removedHandles.push_back(handle);
                return true;
            }

            g_missingOfficerStates.erase(std::remove_if(g_missingOfficerStates.begin(),
                g_missingOfficerStates.end(),
                [handle](const MissingOfficerState& item) { return item.handle == handle; }),
                g_missingOfficerStates.end());
            const float health = *(float*)((uint8_t*)ped + kPedHealth);
            if (health <= 0.0f || ScriptCommand(0x0118).I(handle).Run())
            {
                removedHandles.push_back(handle);
                return true;
            }

            const bool injured = health <= 35.0f;
            const bool alreadyReported = std::find(
                g_injuredOfficerReportedHandles.begin(),
                g_injuredOfficerReportedHandles.end(), handle) !=
                g_injuredOfficerReportedHandles.end();
            if (injured && !alreadyReported)
            {
                g_injuredOfficerReportedHandles.push_back(handle);
                WriteLog("WARN", "Managed police officer is critically injured and signaling for assistance. officer=%d health=%.1f owner=%d.",
                    handle, health, GetSharedSquadPlayerHandle(handle));
                if (!g_lastInjuredOfficerReportAtMs ||
                    now < g_lastInjuredOfficerReportAtMs ||
                    now - g_lastInjuredOfficerReportAtMs >= 10000)
                {
                    Toast("Police AI: an injured officer needs assistance.");
                    g_lastInjuredOfficerReportAtMs = now;
                }
                const int ownerHandle = GetSharedSquadPlayerHandle(handle);
                void* owner = ownerHandle >= 0 && g_getPed
                    ? g_getPed(ownerHandle) : (g_findPlayerPed ? g_findPlayerPed(-1) : nullptr);
                const int ownerRef = owner && g_getPedRef ? g_getPedRef(owner) : -1;
                if (ownerRef >= 0 && g_mode != OfficerMode::Protect && !IsInVehicle(ped))
                    LookAt(handle, ownerRef);
            }
            else if (!injured && alreadyReported)
            {
                g_injuredOfficerReportedHandles.erase(std::remove(
                    g_injuredOfficerReportedHandles.begin(),
                    g_injuredOfficerReportedHandles.end(), handle),
                    g_injuredOfficerReportedHandles.end());
                WriteLog("INFO", "Managed police officer recovered above the assistance threshold. officer=%d health=%.1f.",
                    handle, health);
            }
            return false;
        };

        g_officers.erase(std::remove_if(g_officers.begin(), g_officers.end(),
            shouldRemove), g_officers.end());
        if (removedHandles.empty())
            return;

        const auto wasRemoved = [&removedHandles](int handle)
        {
            return std::find(removedHandles.begin(), removedHandles.end(), handle) !=
                removedHandles.end();
        };
        auto eraseRemoved = [&](std::vector<int>& handles)
        {
            handles.erase(std::remove_if(handles.begin(), handles.end(), wasRemoved),
                handles.end());
        };
        g_missingOfficerStates.erase(std::remove_if(g_missingOfficerStates.begin(),
            g_missingOfficerStates.end(),
            [&](const MissingOfficerState& state) { return wasRemoved(state.handle); }),
            g_missingOfficerStates.end());
        eraseRemoved(g_backupOfficerHandles);
        eraseRemoved(g_backupRappelHandles);
        eraseRemoved(g_swatKnownPedHandles);
        eraseRemoved(g_backupArrivalExitIssuedHandles);
        eraseRemoved(g_backupArrivalImmediateExitHandles);
        eraseRemoved(g_backupArrivalLeaveAnyCarHandles);
        eraseRemoved(g_followFootstepsIssuedHandles);
        eraseRemoved(g_ambientPoliceDismountingHandles);
        eraseRemoved(g_ambientPoliceRespondingHandles);
        eraseRemoved(g_injuredOfficerReportedHandles);
        eraseRemoved(g_rideAlongBoardedHandles);
        eraseRemoved(g_rideAlongAttemptedHandles);
        eraseRemoved(g_guardAnimated);
        eraseRemoved(g_convoyPendingOfficerHandles);
        eraseRemoved(g_dismountHandles);
        eraseRemoved(g_collisionResponseClearedHandles);
        g_provokedOfficers.erase(std::remove_if(g_provokedOfficers.begin(),
            g_provokedOfficers.end(),
            [&](const ProvokedOfficer& state) { return wasRemoved(state.handle); }),
            g_provokedOfficers.end());
        g_passengerDriveByStates.erase(std::remove_if(g_passengerDriveByStates.begin(),
            g_passengerDriveByStates.end(),
            [&](const PassengerDriveByState& state)
            {
                return wasRemoved(state.officerHandle) || wasRemoved(state.targetHandle);
            }), g_passengerDriveByStates.end());

        auto eraseAlignedTimes = [&](std::vector<int>& handles, std::vector<uint64_t>& values)
        {
            for (size_t i = handles.size(); i > 0; --i)
            {
                if (!wasRemoved(handles[i - 1]))
                    continue;
                handles.erase(handles.begin() + (i - 1));
                if (i - 1 < values.size())
                    values.erase(values.begin() + (i - 1));
            }
        };
        auto eraseAlignedPending = [&](std::vector<int>& handles,
            std::vector<int>& seats, std::vector<uint64_t>& since)
        {
            for (size_t i = handles.size(); i > 0; --i)
            {
                if (!wasRemoved(handles[i - 1]))
                    continue;
                handles.erase(handles.begin() + (i - 1));
                if (i - 1 < seats.size())
                    seats.erase(seats.begin() + (i - 1));
                if (i - 1 < since.size())
                    since.erase(since.begin() + (i - 1));
            }
        };
        eraseAlignedPending(g_rideAlongPendingHandles,
            g_rideAlongPendingSeats, g_rideAlongPendingSinceMs);
        eraseAlignedTimes(g_rideAlongExitIssuedHandles, g_rideAlongExitIssuedAtMs);

        for (SharedPlayerRideAlongState& state : g_sharedPlayerRideAlongStates)
        {
            eraseRemoved(state.assignedOfficerHandles);
            eraseRemoved(state.trackedOfficerHandles);
            eraseRemoved(state.attemptedHandles);
            eraseAlignedPending(state.pendingHandles,
                state.pendingSeats, state.pendingSinceMs);
            eraseAlignedTimes(state.exitIssuedHandles, state.exitIssuedAtMs);
        }
        for (SharedProtectionAssignment& assignment : g_sharedProtectionAssignments)
        {
            eraseRemoved(assignment.suspectHandles);
            if (wasRemoved(assignment.suspectHandle))
                assignment.suspectHandle = -1;
            if (wasRemoved(assignment.victimHandle))
                assignment.victimHandle = -1;
        }
        g_sharedProtectionAssignments.erase(std::remove_if(
            g_sharedProtectionAssignments.begin(), g_sharedProtectionAssignments.end(),
            [](const SharedProtectionAssignment& assignment)
            {
                return assignment.suspectHandle < 0 && assignment.suspectHandles.empty();
            }), g_sharedProtectionAssignments.end());
        for (size_t i = g_convoyCruisers.size(); i > 0; --i)
        {
            ConvoyCruiser& unit = g_convoyCruisers[i - 1];
            if (!wasRemoved(unit.officerHandle))
                continue;
            if (unit.ownedVehicle && unit.vehicleHandle >= 0 &&
                std::find(g_convoyRetiredVehicleHandles.begin(),
                    g_convoyRetiredVehicleHandles.end(), unit.vehicleHandle) ==
                    g_convoyRetiredVehicleHandles.end())
                g_convoyRetiredVehicleHandles.push_back(unit.vehicleHandle);
            g_convoyCruisers.erase(g_convoyCruisers.begin() + (i - 1));
        }
        g_convoyExitStates.erase(std::remove_if(g_convoyExitStates.begin(),
            g_convoyExitStates.end(),
            [&](const ConvoyExitState& state) { return wasRemoved(state.officerHandle); }),
            g_convoyExitStates.end());
        g_convoyRiders.erase(std::remove_if(g_convoyRiders.begin(),
            g_convoyRiders.end(),
            [&](const ConvoyRider& state) { return wasRemoved(state.officerHandle); }),
            g_convoyRiders.end());
        CleanupRetiredConvoyVehicles();

        for (SharedOfficerSquad& squad : g_sharedOfficerSquads)
            eraseRemoved(squad.officerHandles);

        g_followMovementStates.erase(std::remove_if(g_followMovementStates.begin(),
            g_followMovementStates.end(),
            [&](const FollowMovementState& state) { return wasRemoved(state.officerHandle); }),
            g_followMovementStates.end());
        g_tacticalPositionStates.erase(std::remove_if(g_tacticalPositionStates.begin(),
            g_tacticalPositionStates.end(),
            [&](const TacticalPositionState& state) { return wasRemoved(state.officerHandle); }),
            g_tacticalPositionStates.end());
        g_taskCommandStamps.erase(std::remove_if(g_taskCommandStamps.begin(),
            g_taskCommandStamps.end(),
            [&](const TaskCommandStamp& stamp) { return wasRemoved(stamp.pedHandle); }),
            g_taskCommandStamps.end());

        for (size_t i = g_protectTaskIssuedHandles.size(); i > 0; --i)
        {
            if (!wasRemoved(g_protectTaskIssuedHandles[i - 1]))
                continue;
            g_protectTaskIssuedHandles.erase(g_protectTaskIssuedHandles.begin() + (i - 1));
            if (i - 1 < g_protectTaskIssuedAtMs.size())
                g_protectTaskIssuedAtMs.erase(g_protectTaskIssuedAtMs.begin() + (i - 1));
        }
        for (int handle : removedHandles)
        {
            if (g_backupDriverHandle == handle)
                g_backupDriverHandle = -1;
            if (g_policeBikeOfficerHandle == handle)
                g_policeBikeOfficerHandle = -1;
            if (g_cruiserDriverHandle == handle)
                g_cruiserDriverHandle = -1;
            if (g_suspectHandle == handle)
                g_suspectHandle = -1;
            if (g_airSupportTargetHandle == handle)
                g_airSupportTargetHandle = -1;
            if (g_airSupportPilotHandle == handle)
                ClearAirSupportTracking();
        }
        WriteLog("WARN", "Removed %zu confirmed dead or long-unavailable managed officer handle(s) and cleaned associated tactical/task references.",
            removedHandles.size());
    }

    // One rule for every kind of backup, whichever code put them in the car:
    // if the protected player is on foot and an officer sits in a nearby
    // vehicle for 3 seconds, get that officer out. Some exit paths only send a
    // single leave-car order, which GTA can ignore.
    void EnforceBackupExitNearPlayer(void* player, uint64_t now)
    {
        struct Seated { int officer; int vehicle; uint64_t sinceMs; uint64_t orderedMs; };
        static std::vector<Seated> seated;
        const int localHandle = player && g_getPedRef ? g_getPedRef(player) : -1;
        if (localHandle < 0 || !g_getPed)
            return;

        std::vector<int> officers = g_officers;
        auto add = [&](int handle)
        {
            if (handle >= 0 && std::find(officers.begin(), officers.end(), handle) == officers.end())
                officers.push_back(handle);
        };
        for (int handle : g_backupOfficerHandles) add(handle);
        for (const ConvoyCruiser& unit : g_convoyCruisers) add(unit.officerHandle);
        add(g_cruiserDriverHandle);

        std::vector<Seated> current;
        for (int handle : officers)
        {
            void* officer = handle >= 0 ? g_getPed(handle) : nullptr;
            if (!officer || *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;
            const int vehicle = GetPedVehicleHandle(handle);
            if (vehicle < 0 || vehicle == g_airSupportVehicleHandle ||
                (g_backupIsHelicopter && vehicle == g_backupVehicleHandle) ||
                ScriptCommand(0x04C8).I(handle).Run() || // in a helicopter
                ScriptCommand(0x04A7).I(handle).Run())   // in a boat
                continue;
            auto onFootNearby = [&](int playerRef)
            {
                void* ped = playerRef >= 0 ? g_getPed(playerRef) : nullptr;
                return ped && GetPedVehicleHandle(playerRef) < 0 &&
                    DistanceSquared(PedPosition(ped), PedPosition(officer)) <= 1600.0f;
            };
            if (!onFootNearby(localHandle) && !onFootNearby(GetSharedSquadPlayerHandle(handle)))
                continue;
            if ((vehicle == g_backupVehicleHandle && !g_backupArrivalHandled) ||
                ReadVehicleSpeed(vehicle) > 1.0f)
                continue; // still driving

            Seated entry{handle, vehicle, now, 0};
            for (const Seated& old : seated)
                if (old.officer == handle && old.vehicle == vehicle)
                    entry = old;
            if (now - entry.sinceMs >= 3000 &&
                (!entry.orderedMs || now - entry.orderedMs >= 1500))
            {
                entry.orderedMs = now;
                g_convoyPendingOfficerHandles.erase(std::remove(g_convoyPendingOfficerHandles.begin(),
                    g_convoyPendingOfficerHandles.end(), handle), g_convoyPendingOfficerHandles.end());
                if (GetVehicleDriverHandle(vehicle) == handle)
                {
                    ScriptCommand(0x0687).I(handle).Run(); // end drive task
                    ScriptCommand(0x00AD).I(vehicle).F(0.0f).Run();
                    ScriptCommand(0x04BA).I(vehicle).F(0.0f).Run();
                }
                IssueGuardedOfficerExit(handle, vehicle, now);
            }
            current.push_back(entry);
        }
        seated.swap(current);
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

        // Mission transitions and cutscenes can temporarily replace or hide
        // the local player ped. Do not interpret that temporary state as a
        // request to stop Police AI. In particular, never delete the managed
        // backup team merely because the cutscene owns a different player ped.
        static bool playerContextSuspended = false;
        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (!player)
        {
            if (!g_lastPlayerMissingMs)
                g_lastPlayerMissingMs = now;
            if (!playerContextSuspended)
            {
                WriteLog("INFO", "Suspending Police AI gameplay updates while the player ped is unavailable. Existing backup officers and vehicles are being preserved.");
                playerContextSuspended = true;
            }
            return;
        }

        g_lastPlayerMissingMs = 0;
        if (!IsLAPD1Player(player))
        {
            if (!playerContextSuspended)
            {
                WriteLog("INFO", "Suspending Police AI gameplay updates while a mission or cutscene uses a non-LAPD1 player ped. Existing backup officers and vehicles are being preserved.");
                playerContextSuspended = true;
            }
            return;
        }

        if (playerContextSuspended)
        {
            WriteLog("INFO", "Resuming Police AI after the LAPD1 player ped returned. Existing backup officers and vehicles remain assigned.");
            playerContextSuspended = false;
        }

        // Only prune stale handles after normal gameplay has resumed. A
        // cutscene can temporarily invalidate ped lookups without meaning the
        // managed backup team should be dismissed.
        PruneOfficers(now);
        EnsureLAPD1PlayerLoadout(player);
        UpdateBackupSpawning(player, now);
        ReconcileSharedOfficerSquads(player);
        RecoverDistantSharedSquadOfficers(player, now);
        UpdateBackupVehicle(player, now);
        UpdateCruiser(player, now);
        UpdateAutomaticRideAlong(player, now);
        UpdateSharedPlayerRideAlong(player, now);
        UpdatePassengerDriveBy(player, now);
        UpdateDismountWithPlayer(player, now);
        UpdateBackupConvoy(player, now);
        UpdateAutomaticPlayerDefense(player, now);
        ApplyMode(player, now);
        EnforceBackupExitNearPlayer(player, now);
    }

    // Anti team kill: keep the lock-on aim from choosing our own officers.
    // Enemies can still target and hurt them.
    void ProtectOfficersFromLockOn()
    {
        auto protect = [](int handle)
        {
            if (handle >= 0 && g_getPed && g_getPed(handle))
                ScriptCommand(0x0568).I(handle).I(1).Run(); // SET_CHAR_NEVER_TARGETTED
        };
        for (int handle : g_officers) protect(handle);
        for (int handle : g_backupOfficerHandles) protect(handle);
        for (int handle : g_backupRappelHandles) protect(handle);
        for (const ConvoyCruiser& unit : g_convoyCruisers) protect(unit.officerHandle);
        protect(g_cruiserDriverHandle);
        protect(g_airSupportPilotHandle);
    }

    // The game's own police helicopter gun can open fire on the player (seen
    // while driving). Make police ignore the player while air support is out.
    void UpdateAirSupportCeasefire()
    {
        static bool active = false;
        if (g_airSupportVehicleHandle >= 0)
        {
            ScriptCommand(0x01F7).I(0).I(1).Run(); // re-asserted: SWAT code resets it
            active = true;
        }
        else if (active)
        {
            active = false;
            if (!g_swatPoliceIgnorePlayerActive)
                ScriptCommand(0x01F7).I(0).I(0).Run();
        }
    }


    void RemoveBackupOfficerBlip(int blipHandle)
    {
        if (blipHandle >= 0)
            ScriptCommand(0x0164).I(blipHandle).Run();
    }

    void UpdateBackupOfficerBlips(uint64_t now)
    {
        if (now < g_nextBackupBlipScanMs)
            return;
        g_nextBackupBlipScanMs = now + g_settings.backupBlipScanIntervalMs;

        if (!g_getPed || !g_getPedRef)
            return;

        std::vector<int> candidates;
        candidates.reserve(g_officers.size() + g_backupOfficerHandles.size() + g_backupRappelHandles.size());
        auto addCandidate = [&](int handle)
        {
            if (handle < 0)
                return;
            void* ped = g_getPed(handle);
            if (!ped || !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f)
                return;

            const int model = *(int16_t*)((uint8_t*)ped + kPedModel);
            if (!policeai::IsBackupOfficerBlipModel(model))
                return;

            if (std::find(candidates.begin(), candidates.end(), handle) == candidates.end())
                candidates.push_back(handle);
        };

        // Create native GTA blips only for this client's managed backup officers.
        // The SA:COOP G_BLIP story relay is host/activity scoped. In ordinary free roam
        // these backup officer traces stay local, while the peds themselves sync.
        for (int handle : g_officers)
            addCandidate(handle);
        for (int handle : g_backupOfficerHandles)
            addCandidate(handle);
        for (int handle : g_backupRappelHandles)
            addCandidate(handle);

        for (auto it = g_backupOfficerBlips.begin(); it != g_backupOfficerBlips.end();)
        {
            if (std::find(candidates.begin(), candidates.end(), it->pedHandle) == candidates.end())
            {
                RemoveBackupOfficerBlip(it->blipHandle);
                it = g_backupOfficerBlips.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (int handle : candidates)
        {
            const auto existing = std::find_if(g_backupOfficerBlips.begin(), g_backupOfficerBlips.end(),
                [handle](const BackupOfficerBlip& entry) { return entry.pedHandle == handle; });
            if (existing != g_backupOfficerBlips.end())
                continue;

            int blip = -1;
            ScriptCommand(0x0187).I(handle).Out(&blip).Run();
            if (blip < 0)
                continue;
            ScriptCommand(0x0165).I(blip).I(policeai::kBackupOfficerBlipColor).Run();
            ScriptCommand(0x0168).I(blip).I(policeai::kBackupOfficerBlipScale).Run();
            ScriptCommand(0x018B).I(blip).I(3).Run();
            g_backupOfficerBlips.push_back({handle, blip});
        }
    }

    void UpdateBackupVehicleBlips(uint64_t now)
    {
        if (now < g_nextBackupVehicleBlipScanMs)
            return;
        g_nextBackupVehicleBlipScanMs = now + g_settings.backupBlipScanIntervalMs;

        std::vector<int> candidates;
        if (g_backupVehicleHandle >= 0 && policeai::IsBackupVehicleBlipModel(g_backupVehicleModel) &&
            g_getVehicle && g_getVehicle(g_backupVehicleHandle))
            candidates.push_back(g_backupVehicleHandle);

        for (auto it = g_backupVehicleBlips.begin(); it != g_backupVehicleBlips.end();)
        {
            if (std::find(candidates.begin(), candidates.end(), it->vehicleHandle) == candidates.end())
            {
                RemoveBackupOfficerBlip(it->blipHandle);
                it = g_backupVehicleBlips.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (int handle : candidates)
        {
            const auto existing = std::find_if(g_backupVehicleBlips.begin(), g_backupVehicleBlips.end(),
                [handle](const BackupVehicleBlip& entry) { return entry.vehicleHandle == handle; });
            if (existing != g_backupVehicleBlips.end())
                continue;

            int blip = -1;
            ScriptCommand(0x0186).I(handle).Out(&blip).Run(); // ADD_BLIP_FOR_CAR, also supports boats
            if (blip < 0)
                continue;
            ScriptCommand(0x0165).I(blip).I(policeai::kBackupOfficerBlipColor).Run();
            ScriptCommand(0x0168).I(blip).I(policeai::kBackupOfficerBlipScale).Run();
            ScriptCommand(0x018B).I(blip).I(3).Run();
            g_backupVehicleBlips.push_back({handle, blip});
            WriteLog("INFO", "Created local radar blip for Coast Guard Predator. vehicle=%d blip=%d.", handle, blip);
        }
    }

    void ClearBackupOfficerBlips()
    {
        for (const BackupOfficerBlip& entry : g_backupOfficerBlips)
            RemoveBackupOfficerBlip(entry.blipHandle);
        for (const BackupVehicleBlip& entry : g_backupVehicleBlips)
            RemoveBackupOfficerBlip(entry.blipHandle);
        g_backupOfficerBlips.clear();
        g_backupVehicleBlips.clear();
        g_nextBackupBlipScanMs = 0;
        g_nextBackupVehicleBlipScanMs = 0;
    }

    // Hold fire when a protected player stands in an officer's line of fire,
    // and step the officer out to the side.
    void ClearPlayersFromLineOfFire(void* player)
    {
#if defined(__aarch64__)
        if (!player || !g_getPed || !g_pedGetTaskUseGun)
            return;
        const std::vector<int> protectedPlayers = CollectProtectedPlayerHandles(player);
        for (int handle : g_officers)
        {
            void* officer = g_getPed(handle);
            if (!officer || IsInVehicle(officer) ||
                *(float*)((uint8_t*)officer + kPedHealth) <= 0.0f)
                continue;
            void* intelligence = *reinterpret_cast<void**>((uint8_t*)officer + 0x538);
            if (!intelligence || !g_pedGetTaskUseGun(intelligence))
                continue;
            const Vec3 from = PedPosition(officer);
            const float heading = *(float*)((uint8_t*)officer + 0x6C4);
            const float fx = -std::sin(heading), fy = std::cos(heading);
            for (int protectedHandle : protectedPlayers)
            {
                void* protectedPed = g_getPed(protectedHandle);
                if (!protectedPed || IsInVehicle(protectedPed))
                    continue;
                const Vec3 at = PedPosition(protectedPed);
                const float dx = at.x - from.x, dy = at.y - from.y;
                const float along = dx * fx + dy * fy;
                const float across = dy * fx - dx * fy;
                if (along <= 0.0f || along > 30.0f || std::fabs(across) > 1.1f ||
                    std::fabs(at.z - from.z) > 2.5f)
                    continue;
                ScriptCommand(0x0792).I(handle).Run(); // CLEAR_CHAR_TASKS_IMMEDIATELY
                const float step = across >= 0.0f ? -2.5f : 2.5f;
                GoTo(handle, Vec3{from.x - fy * step, from.y + fx * step, from.z}, 6);
                const auto issued = std::find(g_protectTaskIssuedHandles.begin(),
                    g_protectTaskIssuedHandles.end(), handle);
                if (issued != g_protectTaskIssuedHandles.end())
                {
                    const size_t index = static_cast<size_t>(issued - g_protectTaskIssuedHandles.begin());
                    if (index < g_protectTaskIssuedAtMs.size())
                        g_protectTaskIssuedAtMs.erase(g_protectTaskIssuedAtMs.begin() + index);
                    g_protectTaskIssuedHandles.erase(issued);
                }
                break;
            }
        }
#else
        (void)player;
#endif
    }

#if defined(__aarch64__)
    bool (*g_originalGenerateDamageEvent)(void*, void*, int, int, int, int) = nullptr;

    bool IsBackupOfficerDamager(void* creator)
    {
        if (!creator || !g_getPed || !g_getPedRef)
            return false;
        // A damager can be a vehicle or object. Only read ped data from peds
        // (CEntity type 3), or a pool lookup could read out of bounds.
        if ((*(uint8_t*)((uint8_t*)creator + 0x5A) & 7) != 3)
            return false;
        for (int handle : g_officers)
        {
            void* officer = g_getPed(handle);
            if (officer == creator)
                return true;
        }
        // Another player's officers arrive here as civilian-type police copies.
        return IsMirroredPoliceOfficerPed(creator) &&
            *(int32_t*)((uint8_t*)creator + kPedType) != kCopPedType;
    }

    // Backup officers can never damage the players they protect.
    bool HookGenerateDamageEvent(void* victim, void* creator, int weapon, int damage, int piece, int direction)
    {
        void* local = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        if (victim && (victim == local || IsSaCoopPlayerCopy(victim)) && IsBackupOfficerDamager(creator))
            return false;
        return g_originalGenerateDamageEvent(victim, creator, weapon, damage, piece, direction);
    }
#endif

    // Keep the local player recognized through GTA's normal ped-type
    // relationship matrix even when the Police AI backup controller is off.
    // This changes only standard ambient ped types, never mission ped groups.
    void UpdatePlayerPoliceIdentity(void* player, uint64_t now)
    {
        if (!policeai::ShouldRefreshPlayerPoliceIdentity(
                player != nullptr, g_processOneCommand != nullptr,
                now, g_lastPlayerPoliceIdentityRefreshMs))
            return;

        for (int pedType = 4; pedType <= 23; ++pedType)
        {
            const int relationship = policeai::GetPlayerPoliceIdentityRelationship(pedType);
            if (relationship == static_cast<int>(policeai::PlayerPoliceRelationship::None))
                continue;
            // 0746: SET_ACQUAINTANCE relationship of pedType toward PLAYER1.
            ScriptCommand(0x0746).I(relationship).I(pedType).I(0).Run();
        }

        g_lastPlayerPoliceIdentityRefreshMs = now;
        if (!g_playerPoliceIdentityLogged)
        {
            WriteLog("INFO", "Always-on player police identity active: ambient cops respect PLAYER1, gangs/criminals hate PLAYER1, civilians and emergency services like PLAYER1. Mission ped groups are unchanged.");
            g_playerPoliceIdentityLogged = true;
        }
    }

    // Police-station interiors can assign direct aim/fire tasks to their COP
    // pedestrians. Wanted suppression and the global acquaintance matrix do
    // not cancel a task that is already running. While the player is indoors,
    // periodically clear tasks from nearby ambient COP peds in the same area,
    // restore GTA's default decision maker, and set a per-ped respectful
    // relationship toward PLAYER1. Managed Police AI officers are excluded.
    void UpdateInteriorPoliceCeasefire(void* player, uint64_t now)
    {
        if (!player || *(int8_t*)((uint8_t*)player + kPedArea) == 0 ||
            !g_pedPoolSlotAddress || !g_getPed || !g_getPedRef)
        {
            g_lastInteriorPoliceCeasefireMs = 0;
            return;
        }
        if (g_lastInteriorPoliceCeasefireMs && now >= g_lastInteriorPoliceCeasefireMs &&
            now - g_lastInteriorPoliceCeasefireMs < 500)
            return;
        g_lastInteriorPoliceCeasefireMs = now;

        uint8_t* pool = *reinterpret_cast<uint8_t**>(g_pedPoolSlotAddress);
        if (!pool)
            return;
        int8_t* map = *reinterpret_cast<int8_t**>(pool + 0x08);
        const int32_t size = *reinterpret_cast<int32_t*>(pool + 0x10);
        if (!map || !IsValidEntityPoolCapacity(size, EntityPoolKind::Ped))
            return;

        const int8_t playerArea = *(int8_t*)((uint8_t*)player + kPedArea);
        const Vec3 playerPosition = PedPosition(player);
        constexpr float kInteriorPoliceCeasefireRadiusSquared = 1225.0f;
        int cleared = 0;
        for (int32_t index = 0; index < size; ++index)
        {
            if (map[index] < 0)
                continue;
            const int handle = (index << 8) | (uint8_t)map[index];
            if (IsOfficerHandle(handle))
                continue;
            void* ped = g_getPed(handle);
            if (!ped || ped == player || IsSaCoopPlayerCopy(ped) ||
                !policeai::IsCurrentPedHandle(handle, g_getPedRef(ped)) ||
                *(float*)((uint8_t*)ped + kPedHealth) <= 0.0f ||
                *(int32_t*)((uint8_t*)ped + kPedType) != kCopPedType ||
                IsInVehicle(ped) ||
                *(int8_t*)((uint8_t*)ped + kPedArea) != playerArea ||
                DistanceSquared(playerPosition, PedPosition(ped)) > kInteriorPoliceCeasefireRadiusSquared)
                continue;

            // Only clear an officer when the verified task reader confirms
            // an active hostile target. On ARMv7 this reader intentionally
            // returns false because the task layout is not verified there.
            // Keeping this guard unconditional prevents every nearby patrol
            // officer from having its tasks erased every 500 ms on ARMv7.
            if (!IsPedTaskTargetingPed(ped, player, true))
                continue;

            // This runs after the original game tick, so it cancels the garage
            // script's latest hostile order before it can keep aiming/firing.
            ScriptCommand(0x0687).I(handle).Run(); // CLEAR_CHAR_TASKS
            RestoreNativeDefaultDecisionMakerForHandle(handle);
            ScriptCommand(0x077A).I(handle).I(1).I(0).Run(); // Respect PLAYER1
            ScriptCommand(0x05DE).I(handle).Run(); // TASK_WANDER_STANDARD: restore movement
            ++cleared;
        }
        if (cleared > 0)
            WriteLog("WARN", "Interior police ceasefire refreshed. Cleared hostile task queues for %d nearby ambient COP pedestrians in area=%d.",
                cleared, (int)playerArea);
    }

    void GameThreadTick()
    {
        const uint64_t now = NowMs();

        if (now - g_lastTickMs < 120)
            return;
        g_lastTickMs = now;

        void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
        UpdatePlayerPoliceIdentity(player, now);
        UpdateInteriorPoliceCeasefire(player, now);
        UpdatePlayerServiceVehicleSiren(player, now, false);
        UpdateLAPD1VehiclePresentation(player, now);

        // Wanted suppression runs every application tick before SA:COOP's
        // on-foot and in-vehicle player-state packets are serialized.
        UpdateLAPD1Voice(player, now);
        UpdateWantedLevelSwatDispatch(player);
        ProcessActionQueue(player);
        UpdateNpcRevive(player, NowMs());
        // Actions can create timed tasks using NowMs(). Refresh the tick time
        // after processing them so every scheduler sees a timestamp that is
        // not older than the work just queued in this same frame.
        const uint64_t updateNow = NowMs();
        UpdateProtectedPlayerVehicleHistory(player, updateNow);
        UpdatePoliceAI(updateNow);
        UpdateTaskRecordDiagnostics(updateNow);
        UpdateBackupOfficerBlips(updateNow);
        UpdateBackupVehicleBlips(updateNow);
        // Air support has its own lifecycle and must continue its departure
        // after STOP AI disables the ground-officer controller.
        UpdateAirSupport(player, updateNow);
        UpdateAirSupportCeasefire();
        ProtectOfficersFromLockOn();
        ClearPlayersFromLineOfFire(player);
    }
 
    void ApplyMaxPlayerDrivingSkill(void* player)
    {
        constexpr uint16_t kStatDrivingSkill = 160; // STAT_DRIVING_SKILL
        constexpr float kMaxDrivingSkill = 1000.0f;
        if (g_playerDrivingSkillApplied || !player)
            return;
        if (!g_setStatValue)
        {
            static bool warningLogged = false;
            if (!warningLogged)
            {
                WriteLog("WARN", "CStats::SetStatValue is unavailable. The local player's driving skill was not modified.");
                warningLogged = true;
            }
            return;
        }
        // This is CJ's native land-vehicle Driving Skill stat. Maxing only this
        // stat gives the player the game's highest normal car/truck handling
        // skill without assigning AI driving tasks or touching other players.
        g_setStatValue(kStatDrivingSkill, kMaxDrivingSkill);
        g_playerDrivingSkillApplied = true;
        WriteLog("INFO", "Local player Driving Skill set to maximum (STAT_DRIVING_SKILL=%u, value=%.0f). Manual steering, throttle, and braking remain player-controlled. Bike, cycling, and flying skills are unchanged.",
            (unsigned)kStatDrivingSkill, kMaxDrivingSkill);
    }

    bool HookApplicationTick(float deltaTime)
    {
        const bool keepRunning = g_originalApplicationTick
            ? g_originalApplicationTick(deltaTime)
            : true;

        // Mission scripts can set both a wanted level and a minimum wanted
        // level. Clear both after the original game tick on every frame, before
        // SA:COOP serializes this player's wanted field.
        // The game can call this hook before the local CPlayerPed exists.
        // Opcode 0x010E dereferences FindPlayerPed(player 0) internally, so
        // never execute player wanted opcodes until the native player lookup
        // confirms that slot 0 is live.
        void* wantedPlayer = g_findPlayerPed ? g_findPlayerPed(0) : nullptr;
        if (!g_unloading && wantedPlayer)
            ApplyMaxPlayerDrivingSkill(wantedPlayer);
        if (!g_unloading && g_processOneCommand && wantedPlayer)
        {
            // Enforce a true never-wanted state, not merely a zero minimum.
            // 01F0 sets the game's global maximum wanted level to zero, while
            // 01F7 marks PLAYER1 as ignored by cops, including restricted
            // police-station/garage responses. Reapply after the original game
            // tick so scripts cannot restore either setting.
            ScriptCommand(0x01F0).I(0).Run(); // SET_MAX_WANTED_LEVEL_TO 0
            ScriptCommand(0x01F7).I(0).I(1).Run(); // SET_PLAYER_IGNORED_BY_COPS 1
            ScriptCommand(0x010E).I(0).I(0).Run(); // SET_PLAYER_MINIMUM_WANTED_LEVEL 0
            ScriptCommand(0x0110).I(0).Run(); // CLEAR_PLAYER_WANTED_LEVEL every tick
            static bool wantedPolicyLogged = false;
            if (!wantedPolicyLogged)
            {
                WriteLog("INFO", "Always-on wanted suppression active: player 0 minimum wanted level and current wanted stars are forced to zero, including mission scripts.");
                wantedPolicyLogged = true;
            }
        }

        // Run outside CRunningScript::Process. SA:COOP tracks CurrentScript()
        // while a script is executing and uses it to classify script-created
        // peds and vehicles. Running Police AI's ProcessOneCommand calls from
        // inside that scope makes the multiplayer hooks mistake our officers
        // and cruisers for objects created by the active mission script.
        // SA:COOP interposes OS_ApplicationTick through its ELF call slots and
        // calls the saved game tick before its own net/entity update. This AML
        // hook runs inside that saved call, so newly spawned backup peds and
        // vehicles are visible to SA:COOP's scan in the same frame.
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

        // Open the already-loaded Android game library so dlsym can serve as
        // a second resolver for its exported C++ symbols. Never load a second
        // game library instance or use addresses from another GTA version.
        g_gameLibraryHandle = dlopen("libGame.so", RTLD_NOW | RTLD_NOLOAD);
        if (!g_gameLibraryHandle)
            g_gameLibraryHandle = dlopen("libGame.so", RTLD_NOW);
        WriteLog("INFO", "Android ELF symbol fallback: %s.",
            g_gameLibraryHandle ? "libGame.so handle ready" : "unavailable, AML resolver only");
        return VerifyExactGameBuild();
    }

    bool BindGameplayBackend()
    {
        g_scriptInit = Resolve<ScriptInitFn>("_ZN14CRunningScript4InitEv");
        g_getPedWeaponSkill = Resolve<GetPedWeaponSkillFn>("_ZN4CPed14GetWeaponSkillE11eWeaponType");
        g_pedSayScript = Resolve<PedSayScriptFn>("_ZN4CPed9SayScriptEihhh");
        g_pedSayContext = Resolve<PedSayContextFn>("_ZN4CPed3SayEtjfhhh");
        g_pedGetTalking = Resolve<PedGetTalkingFn>("_ZN4CPed13GetPedTalkingEv");
        g_pedSpeechStop = Resolve<PedSpeechStopFn>("_ZN23CAEPedSpeechAudioEntity17StopCurrentSpeechEv");
        g_pedSpeechInitialise = Resolve<PedSpeechInitialiseFn>("_ZN23CAEPedSpeechAudioEntity10InitialiseEP7CEntity");
        g_pedSpeechEnableScriptSpeech = Resolve<PedSpeechEnableScriptSpeechFn>("_ZN23CAEPedSpeechAudioEntity30EnablePedSpeechForScriptSpeechEv");
        // These are the exact Android 2.11.311 symbols used by SA:COOP's
        // PedSpeech.cpp. Do not install competing hooks. SA:COOP owns the
        // AddSayEvent and LoadAndPlaySpeech interposition and G_PED_SPEECH
        // network message when CPed::Say starts a real native voice line.
        g_pedSpeechAddSayEventSymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity11AddSayEventEisjfhhh");
        g_pedSpeechLoadAndPlaySymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity17LoadAndPlaySpeechEj");
        g_pedSpeechSetNextPlayTimeSymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity15SetNextPlayTimeEs");
        g_pedSpeechSlotsSymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity16s_PedSpeechSlotsE");
        g_pedSpeechNextSlotSymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity16s_NextSpeechSlotE");
        g_pedSpeechAllDisabledSymbol = Resolve<void*>("_ZN23CAEPedSpeechAudioEntity20s_bAllSpeechDisabledE");
        g_pedSpeechCameraSymbol = Resolve<void*>("TheCamera");
        g_pedSpeechAudioEngineSymbol = Resolve<void*>("AudioEngine");
        g_pedSpeechFindPlayerVehicleSymbol = Resolve<void*>("_Z17FindPlayerVehicleib");
        g_pedSetDefaultDecisionMaker = Resolve<PedSetDefaultDecisionMakerFn>("_ZN4CPed26SetPedDefaultDecisionMakerEv");
        g_pedSetCharCreatedBy = Resolve<PedSetCharCreatedByFn>("_ZN4CPed16SetCharCreatedByEh");
#if defined(__aarch64__)
        // These read-only task accessors and layouts are verified against SA:COOP's
        // GTA SA Android 2.11.311 ARM64 reference. ARMv7 deliberately stays damage-only.
        g_pedGetTaskUseGun = Resolve<PedGetTaskUseGunFn>("_ZNK16CPedIntelligence13GetTaskUseGunEv");
        g_pedGetTaskFighting = Resolve<PedGetTaskFightingFn>("_ZNK16CPedIntelligence15GetTaskFightingEv");
        g_taskManagerFindActiveTaskByType = Resolve<TaskManagerFindActiveTaskByTypeFn>("_ZNK12CTaskManager20FindActiveTaskByTypeEi");
        g_taskManagerFindTaskByType = Resolve<TaskManagerFindTaskByTypeFn>("_ZNK12CTaskManager14FindTaskByTypeEii");
        g_taskOperatorNew = Resolve<TaskOperatorNewFn>("_ZN5CTasknwEm");
        g_taskManagerSetTask = Resolve<TaskManagerSetTaskFn>("_ZN12CTaskManager7SetTaskEP5CTaskib");
        g_accidentManagerGetInstance = Resolve<AccidentManagerGetInstanceFn>("_Z18GetAccidentManagerv");
        g_accidentManagerReportAccident = Resolve<AccidentManagerReportAccidentFn>("_ZN16CAccidentManager14ReportAccidentEP4CPed");
        g_accidentManagerGetNearestFreeAccidentExceptThisOne =
            Resolve<AccidentManagerGetNearestFreeAccidentExceptThisOneFn>(
                "_ZN16CAccidentManager35GetNearestFreeAccidentExceptThisOneERK7CVectorP9CAccidentb");
        g_treatAccidentTaskConstructor =
            Resolve<TreatAccidentTaskConstructorFn>("_ZN25CTaskComplexTreatAccidentC1EP9CAccident");
        if (!g_treatAccidentTaskConstructor)
            g_treatAccidentTaskConstructor =
                Resolve<TreatAccidentTaskConstructorFn>("_ZN25CTaskComplexTreatAccidentC2EP9CAccident");
#endif
        WriteLog(g_vehicleUsesSiren ? "INFO" : "WARN", "CVehicle::UsesSiren=%s. Emergency vehicle fallback model detection %s.",
            g_vehicleUsesSiren ? "resolved" : "unavailable", g_vehicleUsesSiren ? "standby" : "enabled");
        WriteLog("INFO", "Resolved native offsets: CPed::SetPedDefaultDecisionMaker=0x%zx CPools::GetPed=0x%zx CPools::GetPedRef=0x%zx CRunningScript::ProcessOneCommand=0x%zx.",
            g_pedSetDefaultDecisionMaker ? (size_t)((uintptr_t)g_pedSetDefaultDecisionMaker - g_gameBase) : 0,
            g_getPed ? (size_t)((uintptr_t)g_getPed - g_gameBase) : 0,
            g_getPedRef ? (size_t)((uintptr_t)g_getPedRef - g_gameBase) : 0,
            g_processOneCommand ? (size_t)((uintptr_t)g_processOneCommand - g_gameBase) : 0);
#if defined(__aarch64__)
        WriteLog("INFO", "Remote-player threat readers: CPedIntelligence::GetTaskFighting=%s GetTaskUseGun=%s CTaskManager::FindActiveTaskByType=%s target_offsets=verified_2.11.311.",
            g_pedGetTaskFighting ? "ready" : "unavailable",
            g_pedGetTaskUseGun ? "ready" : "unavailable",
            g_taskManagerFindActiveTaskByType ? "ready" : "unavailable");
        WriteLog("INFO", "Native NPC CPR backend: task_new=%s change_task=%s find_task_by_type=%s accident_manager=%s report_accident=%s created_by_setter=%s treat_accident_task=%s.",
            g_taskOperatorNew ? "ready" : "unavailable",
            g_taskManagerSetTask ? "ready" : "unavailable",
            g_taskManagerFindTaskByType ? "ready" : "unavailable",
            g_accidentManagerGetInstance ? "ready" : "unavailable",
            g_accidentManagerReportAccident ? "ready" : "unavailable",
            g_pedSetCharCreatedBy ? "ready" : "unavailable",
            g_treatAccidentTaskConstructor ? "ready" : "unavailable");
#endif
#if defined(__aarch64__)
        // These guards use field offsets verified from the exact 2.11.311 ARM64
        // Build ID. Do not install them on ARMv7 where class layouts differ.
        const uintptr_t objectRenderAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN7CObject6RenderEv");
        const uintptr_t createUpgradeAtomicAddress = (uintptr_t)aml->GetSym(g_gameBase,
            "_ZN8CVehicle19CreateUpgradeAtomicEP14CBaseModelInfoPK15UpgradePosnDescP7RwFrameb");
        g_atomicModelInfoCreateInstance = (uintptr_t)aml->GetSym(g_gameBase, "_ZN16CAtomicModelInfo14CreateInstanceEv");
        g_damageAtomicModelInfoCreateInstance = (uintptr_t)aml->GetSym(g_gameBase,
            "_ZN22CDamageAtomicModelInfo14CreateInstanceEv");
        g_damageAtomicCreateDamagedVersion = (uint8_t*)aml->GetSym(g_gameBase,
            "_ZN22CDamageAtomicModelInfo23m_bCreateDamagedVersionE");
        WriteLog("INFO", "Native crash guard symbol offsets: CObject::Render=0x%zx CVehicle::CreateUpgradeAtomic=0x%zx CAtomicModelInfo::CreateInstance=0x%zx CDamageAtomicModelInfo::CreateInstance=0x%zx.",
            objectRenderAddress ? (size_t)(objectRenderAddress - g_gameBase) : 0,
            createUpgradeAtomicAddress ? (size_t)(createUpgradeAtomicAddress - g_gameBase) : 0,
            g_atomicModelInfoCreateInstance ? (size_t)(g_atomicModelInfoCreateInstance - g_gameBase) : 0,
            g_damageAtomicModelInfoCreateInstance ? (size_t)(g_damageAtomicModelInfoCreateInstance - g_gameBase) : 0);
#endif
        if (g_pedSayScript)
            WriteLog("INFO", "Native CPed::SayScript resolved for original scripted ped voice playback.");
        else
            WriteLog("WARN", "Native CPed::SayScript was not found. Mission-audio fallback will be used.");
        WriteLog(g_pedSayContext && g_pedSpeechStop ? "INFO" : "WARN",
            "LAPD1 native speech backend: CPed::Say=%d GetPedTalking=%d StopCurrentSpeech=%d EnableScriptSpeech=%d.",
            g_pedSayContext ? 1 : 0, g_pedGetTalking ? 1 : 0, g_pedSpeechStop ? 1 : 0,
            g_pedSpeechEnableScriptSpeech ? 1 : 0);
        const bool coopSpeechSymbolsReady = g_pedSpeechAddSayEventSymbol && g_pedSpeechLoadAndPlaySymbol &&
            g_pedSpeechSetNextPlayTimeSymbol && g_pedSpeechSlotsSymbol && g_pedSpeechNextSlotSymbol &&
            g_pedSpeechCameraSymbol && g_pedSpeechAudioEngineSymbol && g_pedSpeechFindPlayerVehicleSymbol &&
            g_pedSpeechAllDisabledSymbol && g_findPlayerPed && g_getPed && g_pedSpeechStop;
        WriteLog(coopSpeechSymbolsReady ? "INFO" : "WARN",
            "SA:COOP Android speech bridge symbols: AddSayEvent=%d LoadAndPlaySpeech=%d SetNextPlayTime=%d slots=%d next_slot=%d all_disabled=%d camera=%d audio_engine=%d FindPlayerPed=%d FindPlayerVehicle=%d CPools_GetPed=%d StopCurrentSpeech=%d. Police AI leaves SA:COOP speech hooks and G_PED_SPEECH replication untouched.",
            g_pedSpeechAddSayEventSymbol ? 1 : 0, g_pedSpeechLoadAndPlaySymbol ? 1 : 0,
            g_pedSpeechSetNextPlayTimeSymbol ? 1 : 0, g_pedSpeechSlotsSymbol ? 1 : 0,
            g_pedSpeechNextSlotSymbol ? 1 : 0, g_pedSpeechAllDisabledSymbol ? 1 : 0,
            g_pedSpeechCameraSymbol ? 1 : 0, g_pedSpeechAudioEngineSymbol ? 1 : 0, g_findPlayerPed ? 1 : 0,
            g_pedSpeechFindPlayerVehicleSymbol ? 1 : 0, g_getPed ? 1 : 0,
            g_pedSpeechStop ? 1 : 0);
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
        g_setStatValue = Resolve<SetStatValueFn>("_ZN6CStats12SetStatValueEtf");
        WriteLog(g_setStatValue ? "INFO" : "WARN",
            "Native CStats::SetStatValue for local player Driving Skill: %s.",
            g_setStatValue ? "resolved" : "unavailable");
        g_processOneCommand = Resolve<ProcessOneCommandFn>("_ZN14CRunningScript17ProcessOneCommandEv");
        g_findPlayerPed = Resolve<FindPlayerPedFn>("_Z13FindPlayerPedi");
        g_getPed = Resolve<GetPedFn>("_ZN6CPools6GetPedEi");
        g_getPedRef = Resolve<GetPedRefFn>("_ZN6CPools9GetPedRefEP4CPed");
        g_findPlayerVehicle = Resolve<FindPlayerVehicleFn>("_Z17FindPlayerVehicleib");
        g_getVehicleRef = Resolve<GetVehicleRefFn>("_ZN6CPools13GetVehicleRefEP8CVehicle");
        g_getVehicle = Resolve<GetVehicleFn>("_ZN6CPools10GetVehicleEi");
        g_vehicleUsesSiren = Resolve<VehicleUsesSirenFn>("_ZN8CVehicle10UsesSirenEv");
        const uintptr_t processSirenAndHornAddress = (uintptr_t)Resolve<ProcessSirenAndHornFn>(
            "_ZN8CVehicle19ProcessSirenAndHornEb");
        g_serviceSirenHookInstalled = processSirenAndHornAddress &&
            aml->Hook((void*)processSirenAndHornAddress, (void*)HookProcessSirenAndHorn,
                (void**)&g_originalProcessSirenAndHorn);
        WriteLog(g_serviceSirenHookInstalled ? "INFO" : "WARN",
            "Native CVehicle::ProcessSirenAndHorn post-input hook: %s. Automatic short/yelp siren alternation %s.",
            g_serviceSirenHookInstalled ? "installed" : "unavailable",
            g_serviceSirenHookInstalled ? "enabled" : "disabled");
        const uintptr_t processDrivingAnimsAddress = (uintptr_t)Resolve<ProcessDrivingAnimsFn>(
            "_ZN8CVehicle19ProcessDrivingAnimsEP4CPedh");
        g_lapd1DrivingAnimationHookInstalled = processDrivingAnimsAddress &&
            aml->Hook((void*)processDrivingAnimsAddress, (void*)HookProcessDrivingAnims,
                (void**)&g_originalProcessDrivingAnims);
        WriteLog(g_lapd1DrivingAnimationHookInstalled ? "INFO" : "WARN",
            "Native CVehicle::ProcessDrivingAnims freeze hook: %s. LAPD1 driver steering-arm animation updates %s.",
            g_lapd1DrivingAnimationHookInstalled ? "installed" : "unavailable",
            g_lapd1DrivingAnimationHookInstalled ? "suppressed" : "unchanged");
        g_reApplyMoveAnims = Resolve<ReApplyMoveAnimsFn>("_ZN10CPlayerPed16ReApplyMoveAnimsEv");
        g_pedPoolSlotAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN6CPools11ms_pPedPoolE");
        g_vehiclePoolSlotAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN6CPools15ms_pVehiclePoolE");
        g_scriptedTaskRecordsAddress = (uintptr_t)aml->GetSym(g_gameBase, "_ZN22CPedScriptedTaskRecord16ms_scriptedTasksE");
        WriteLog(g_scriptedTaskRecordsAddress ? "INFO" : "WARN",
            "SA:COOP 128-entry scripted task-record monitor %s. Duplicate task-command suppression %s.",
            g_scriptedTaskRecordsAddress ? "resolved" : "unavailable",
            g_scriptedTaskRecordsAddress ? "enabled" : "disabled");

#if defined(__aarch64__)
        const uintptr_t damageEventAddress = (uintptr_t)aml->GetSym(g_gameBase,
            "_ZN7CWeapon19GenerateDamageEventEP4CPedP7CEntity11eWeaponTypei14ePedPieceTypesi");
        if (!damageEventAddress || !aml->Hook((void*)damageEventAddress, (void*)HookGenerateDamageEvent,
                (void**)&g_originalGenerateDamageEvent))
            WriteLog("WARN", "Could not hook CWeapon::GenerateDamageEvent. Officer damage protection is off.");
#endif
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

#if defined(__aarch64__)
        if (objectRenderAddress &&
            aml->Hook((void*)objectRenderAddress, (void*)HookObjectRender,
                      (void**)&g_originalObjectRender))
            WriteLog("INFO", "CObject::Render null-RenderWare guard installed for verified Android 2.11.311 ARM64.");
        else
            WriteLog("WARN", "CObject::Render null-RenderWare guard could not be installed.");

        if (createUpgradeAtomicAddress && g_atomicModelInfoCreateInstance &&
            g_damageAtomicModelInfoCreateInstance && g_damageAtomicCreateDamagedVersion &&
            aml->Hook((void*)createUpgradeAtomicAddress, (void*)HookCreateUpgradeAtomic,
                      (void**)&g_originalCreateUpgradeAtomic))
            WriteLog("INFO", "CVehicle::CreateUpgradeAtomic null-source guard installed for verified Android 2.11.311 ARM64.");
        else
            WriteLog("WARN", "CVehicle::CreateUpgradeAtomic null-source guard unavailable. The native upgrade path remains unchanged.");
#else
        WriteLog("WARN", "Native render and vehicle-upgrade crash guards are disabled on ARMv7 because only the exact ARM64 class offsets were verified.");
#endif


        WriteLog("INFO", "Native Colt COP weapon-skill override: %s.",
            g_coltCopWeaponSkillHookInstalled ? "INSTALLED" : "MISSING");
        WriteLog("INFO", "Relationship handling: script opcodes only. No native acquaintance pointers or accessors are used.");
        logger->Info("Police AI gameplay backend bound to verified GTA SA 2.11.311 ARM64 symbols.");
        WriteLog("INFO", "OS_ApplicationTick hook installed. Police AI updates now run outside active script context.");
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
    LoadPoliceAISettings();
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

    logger->Info("Police AI %s initialized. Backup officer entities use SA:COOP replication. Radar blips remain local outside host story missions.", kPoliceAIVersion);
    WriteLog("INFO", "Overlay attachment scheduled. Police AI %s native backend ready.", kPoliceAIVersion);
}

ON_MOD_UNLOAD()
{
    WriteLog("INFO", "Mod unload callback started.");
    void* player = g_findPlayerPed ? g_findPlayerPed(-1) : nullptr;
    if (player && g_getPedRef && g_lapd1DrivingWeaponSuppressed &&
        g_getPedRef(player) == g_lapd1DrivingWeaponPedHandle &&
        g_lapd1SavedDrivingWeapon >= 0 && g_lapd1SavedDrivingWeapon <= 46)
    {
        ScriptCommand(0x01B9).I(g_lapd1DrivingWeaponPedHandle)
            .I(g_lapd1SavedDrivingWeapon).Run();
        WriteLog("INFO", "Restored LAPD1 selected weapon during Police AI unload. weapon=%d.",
            g_lapd1SavedDrivingWeapon);
    }
    ResetPlayerServiceSirenCycle();
    g_lapd1DrivingWeaponSuppressed = false;
    g_lapd1DrivingWeaponPedHandle = -1;
    g_lapd1DrivingWeaponVehicleHandle = -1;
    g_lapd1SavedDrivingWeapon = -1;
    g_unloading = true;
    ClearBackupOfficerBlips();
    g_enabled = false;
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