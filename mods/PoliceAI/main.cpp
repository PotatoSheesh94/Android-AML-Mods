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

MYMOD(net.potatosheesh.policeai, Police AI, 0.9.162, PotatoSheesh)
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
    constexpr float kBackupResponseCruiseSpeed = policeai::kEmergencyResponseCruiseSpeed;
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
    using ReApplyMoveAnimsFn = void (*)(void*);
    using ApplicationTickFn = bool (*)(float);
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
    ReApplyMoveAnimsFn g_reApplyMoveAnims = nullptr;
    ApplicationTickFn g_originalApplicationTick = nullptr;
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
    constexpr uint64_t kServiceSirenCycleMs = 5200;
    constexpr uint64_t kServiceSirenFastStartMs = 3000;
    constexpr uint64_t kServiceSirenFastDurationMs = 1100;
    constexpr int kFiretruckModel = 407;
    constexpr int kAmbulanceModel = 416;
    constexpr int kFbiTruckModel = 528;
    constexpr int kLosSantosFiretruckModel = 544;
    constexpr int kMrWhoopModel = 583;
    int g_serviceSirenVehicleHandle = -1;
    uint64_t g_serviceSirenStartedAtMs = 0;
    uint64_t g_serviceSirenCycleIndex = 0;
    bool g_serviceSirenFastPulseStartedThisCycle = false;
    bool g_serviceSirenFastPulseInjected = false;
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
        WriteLog("INFO", "Police AI %s session started. Target=GTA SA Android %s. Log file reset for this session.", "0.9.162", kGameVersion);
        WriteLog("INFO", "============================================================");
        if (!g_logFile && logger)
            logger->Print(LogP_Warn, "Police AI 0.9.162 could not open Download/policeai.log. File logging is unavailable. Check Android storage access.");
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
    void RequestBackupVoiceLine(void* player)
    {
        if (!player)
            return;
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

    void RestoreInjectedServiceSirenFastTone()
    {
        if (g_serviceSirenFastPulseInjected && g_serviceSirenVehicleHandle >= 0 && g_getVehicle)
        {
            void* vehicle = g_getVehicle(g_serviceSirenVehicleHandle);
            if (vehicle)
            {
                uint32_t& hornCounter = *reinterpret_cast<uint32_t*>(
                    (uint8_t*)vehicle + kVehicleHornCounterOffset);
                // Never erase a real horn input that replaced our temporary marker.
                if (hornCounter == kPoliceAiFastSirenCounter)
                    hornCounter = 0;
            }
        }
        g_serviceSirenVehicleHandle = -1;
        g_serviceSirenStartedAtMs = 0;
        g_serviceSirenCycleIndex = 0;
        g_serviceSirenFastPulseStartedThisCycle = false;
        g_serviceSirenFastPulseInjected = false;
    }

    void UpdatePlayerServiceVehicleSiren(void* player, uint64_t now)
    {
        if (!player || !g_getPedRef || !g_getVehicle)
        {
            RestoreInjectedServiceSirenFastTone();
            return;
        }
        const int playerHandle = g_getPedRef(player);
        const int vehicleHandle = playerHandle >= 0 ? GetPedVehicleHandle(playerHandle) : -1;
        if (vehicleHandle < 0 || GetVehicleDriverHandle(vehicleHandle) != playerHandle)
        {
            RestoreInjectedServiceSirenFastTone();
            return;
        }
        void* vehicle = g_getVehicle(vehicleHandle);
        if (!vehicle)
        {
            RestoreInjectedServiceSirenFastTone();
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
            RestoreInjectedServiceSirenFastTone();
            return;
        }

        if (g_serviceSirenVehicleHandle != vehicleHandle)
        {
            RestoreInjectedServiceSirenFastTone();
            g_serviceSirenVehicleHandle = vehicleHandle;
            g_serviceSirenStartedAtMs = now;
            WriteLog("INFO", "Automatic native siren tone cycling started. vehicle=%d model=%d UsesSiren=%d.",
                vehicleHandle, model, usesSiren ? 1 : 0);
        }

        const uint64_t elapsed = now - g_serviceSirenStartedAtMs;
        const uint64_t cycleIndex = elapsed / kServiceSirenCycleMs;
        const uint64_t phaseMs = elapsed % kServiceSirenCycleMs;
        if (cycleIndex != g_serviceSirenCycleIndex)
        {
            g_serviceSirenCycleIndex = cycleIndex;
            g_serviceSirenFastPulseStartedThisCycle = false;
        }

        uint32_t& hornCounter = *reinterpret_cast<uint32_t*>(
            (uint8_t*)vehicle + kVehicleHornCounterOffset);
        if (g_serviceSirenFastPulseInjected &&
            hornCounter != kPoliceAiFastSirenCounter)
        {
            // The player or native game changed the counter after our pulse.
            // Preserve that value rather than overwriting an actual horn event.
            g_serviceSirenFastPulseInjected = false;
        }

        const bool fastToneWindow =
            phaseMs >= kServiceSirenFastStartMs &&
            phaseMs < kServiceSirenFastStartMs + kServiceSirenFastDurationMs;
        if (fastToneWindow && !g_serviceSirenFastPulseStartedThisCycle)
        {
            g_serviceSirenFastPulseStartedThisCycle = true;
            if (hornCounter == 0)
            {
                hornCounter = kPoliceAiFastSirenCounter;
                g_serviceSirenFastPulseInjected = true;
                WriteLog("INFO", "Native fast/yelp siren tone enabled for automatic cycle. vehicle=%d phase_ms=%llu.",
                    vehicleHandle, (unsigned long long)phaseMs);
            }
        }
        else if (!fastToneWindow && g_serviceSirenFastPulseInjected)
        {
            if (hornCounter == kPoliceAiFastSirenCounter)
                hornCounter = 0;
            g_serviceSirenFastPulseInjected = false;
            WriteLog("INFO", "Native long/wail siren tone restored after automatic fast-tone pulse. vehicle=%d.",
                vehicleHandle);
        }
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
        if (!IsLAPD1Player(player))
        {
            // If the local player changes away from LAPD1 while driving,
            // restore the saved weapon instead of leaving the new skin unarmed.
            if (g_lapd1DrivingWeaponSuppressed &&
                g_lapd1DrivingWeaponPedHandle == playerHandle &&
                g_lapd1SavedDrivingWeapon >= 0 && g_lapd1SavedDrivingWeapon <= 46)
            {
                ScriptCommand(0x01B9).I(playerHandle).I(g_lapd1SavedDrivingWeapon).Run();
            }
            g_lapd1DrivingWeaponSuppressed = false;
            g_lapd1DrivingWeaponPedHandle = -1;
            g_lapd1DrivingWeaponVehicleHandle = -1;
            g_lapd1SavedDrivingWeapon = -1;
            return;
        }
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
                WriteLog("INFO", "LAPD1 driving weapon state saved. vehicle=%d weapon=%d.",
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
                WriteLog("INFO", "LAPD1 driver weapon temporarily set to unarmed for native steering pose. vehicle=%d.",
                    currentVehicleHandle);
            }
            if (g_lapd1LastDrivenVehicleHandle != currentVehicleHandle)
            {
                g_lapd1LastDrivenVehicleHandle = currentVehicleHandle;
                WriteLog("INFO", "LAPD1 entered driver seat. Preserving GTA's native vehicle animations. vehicle=%d.",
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
                WriteLog("INFO", "LAPD1 restored the previously selected weapon after leaving the driver seat. weapon=%d.",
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
        g_nextBackupBlipScanMs = now + policeai::kBackupOfficerBlipScanIntervalMs;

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
        g_nextBackupVehicleBlipScanMs = now + policeai::kBackupOfficerBlipScanIntervalMs;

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
        UpdatePlayerServiceVehicleSiren(player, now);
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
        g_processOneCommand = Resolve<ProcessOneCommandFn>("_ZN14CRunningScript17ProcessOneCommandEv");
        g_findPlayerPed = Resolve<FindPlayerPedFn>("_Z13FindPlayerPedi");
        g_getPed = Resolve<GetPedFn>("_ZN6CPools6GetPedEi");
        g_getPedRef = Resolve<GetPedRefFn>("_ZN6CPools9GetPedRefEP4CPed");
        g_findPlayerVehicle = Resolve<FindPlayerVehicleFn>("_Z17FindPlayerVehicleib");
        g_getVehicleRef = Resolve<GetVehicleRefFn>("_ZN6CPools13GetVehicleRefEP8CVehicle");
        g_getVehicle = Resolve<GetVehicleFn>("_ZN6CPools10GetVehicleEi");
        g_vehicleUsesSiren = Resolve<VehicleUsesSirenFn>("_ZN8CVehicle10UsesSirenEv");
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

    logger->Info("Police AI 0.9.162 initialized. Backup officer entities use SA:COOP replication. Radar blips remain local outside host story missions.");
    WriteLog("INFO", "Overlay attachment scheduled. Police AI 0.9.162 native backend ready.");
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
    RestoreInjectedServiceSirenFastTone();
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