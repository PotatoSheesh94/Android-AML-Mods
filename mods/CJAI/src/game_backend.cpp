#include "game_backend.h"

#include "gang_interaction_policy.h"

#include "ai_controller.h"
#include "crash_diagnostics.h"
#include "runtime_log.h"

#include <atomic>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    struct Vec3;

    using FindPlayerPedFn = void* (*)(int playerId);
    using GetPadFn = void* (*)(int padNumber);
    using GetPedByRefFn = void* (*)(int pedRef);
    using VehicleIsDriverFn = bool (*)(const void* vehicle, const void* ped);
    using VehicleCanPedLeanOutFn = bool (*)(const void* vehicle, void* ped);
    using KillPedTaskConstructorFn = void (*)(void* task, void* target, int duration,
                                               uint32_t duckingConditions, uint32_t timeToDuck,
                                               uint32_t duckChance, int competence);
    using DuckTaskConstructorFn = void (*)(void* task, uint8_t controlType,
                                            uint16_t duckDuration, int16_t whizzingCounter);
    using GetZoneInfoFn = void* (*)(const Vec3* position, void** zoneOut);
    using VehicleDriveWanderConstructorFn = void (*)(void* task, void* vehicle, int drivingStyle, float cruiseSpeed);
    // Native timed passenger constructor order is (vehicle, targetDoor, timeMs, carryOn).
    // targetDoor is a GTA CAR_DOOR_* node, not a passenger-array index.
    using PassengerEnterConstructorFn = void (*)(void* task, void* vehicle, int32_t targetDoor, int32_t timeMs, bool carryOnAfterFallingOff);
    using PadBoolGetterFn = bool (*)(void* pad);
    using PadBoolGetterWithArgFn = bool (*)(void* pad, bool argument);
    using PadByteGetterFn = uint8_t (*)(void* pad);
    using PadAxisGetterFn = int16_t (*)(void* pad);
    using PedIntelligenceProcessFn = void (*)(void* intelligence);
    using WeaponFireFn = bool (*)(void*, void*, void*, void*, void*, void*, void*);
    using PedVehicleWeaponFn = void (*)(void*, int);
    using PedRestoreVehicleWeaponFn = void (*)(void*);
    using CrimeReportFn = void (*)(int crimeType, void* victim, void* committedBy);
    using SetWantedLevelNoDropFn = void (*)(void* wanted, uint32_t level);
    using GetTaskUseGunFn = void* (*)(void*);
    using GetFirstAssocGroupFn = int (*)(const char*);
    using GetAnimAssociationByNameFn = void* (*)(int, const char*);
    using TaskNewFn = void* (*)(size_t size);
    using WanderStandardConstructorFn = void (*)(void* task, int moveState,
                                                 uint8_t direction, bool wanderSensibly);
    using GangWanderConstructorFn = void (*)(void* task, int moveState,
                                              uint8_t direction, int scanTime,
                                              bool wanderSensibly, float targetRadius);
    using GoToPointConstructorFn = void (*)(void* task, int moveState, const Vec3& target,
                                             float targetRadius, float slowDownDistance,
                                             bool mustOvershoot, bool stopExactly);
    using SetTaskFn = void (*)(void* taskManager, void* task,
                               int priority, bool forceNewTask);
    using TaskGetTypeFn = int (*)(void* task);
    using SetTaskSecondaryFn = void (*)(void* taskManager, void* task, int type);
    using GetTaskSecondaryFn = void* (*)(void* taskManager, int type);
    using RunAnimConstructorFn = void (*)(void* task, int animGroup, int animId, float blendDelta, bool holdLastFrame);
    using HandSignalConstructorFn = void (*)(void* task, int animId, float blendDelta);
    using ModelInfoGetUInt16Fn = void* (*)(const char* modelName, uint16_t* modelIndex);
    using GiveObjectToPedToHoldFn = void* (*)(void* ped, int modelIndex, uint8_t replaceObject);
    using GetHoldingTaskFn = void* (*)(void* ped);
    using GetHeldEntityFn = void* (*)(void* ped);
    using HoldEntityPlayAnimFn = void (*)(void* task, int animId, int animGroup);
    using DropHeldEntityFn = void (*)(void* ped, uint8_t deleteEntity);
    using IsPlayingHandSignalFn = bool (*)(void* ped);
    using PedSayFn = int16_t (*)(void* ped, uint16_t phrase, uint32_t startDelay,
                                 float probability, uint8_t overrideSilence,
                                 uint8_t forceAudible, uint8_t frontEnd);
    using IkPointArmFn = void (*)(void* manager, char* idString, int armId,
                                  void* ped, void* entity, int offsetBoneTag,
                                  Vec3* offsetPosition, float speed,
                                  int blendTime, float cullDistance);
    using IkAbortPointArmFn = void (*)(void* manager, int armId,
                                       void* ped, int blendTime);
    using IkIsArmPointingFn = bool (*)(void* manager, int armId, void* ped);
    using AnimBlockIndexFn = int (*)(const char* blockName);
    using AnimBlockGetFn = void* (*)(const char* blockName);
    using AnimBlockRefFn = void (*)(int blockIndex);
    using StreamingRequestModelFn = void (*)(int modelId, int flags);
    using EventConstructorFn = void (*)(void* event);
    using PartnerEventDestructorFn = void (*)(void* event);
    using EventGroupAddFn = void* (*)(void* eventGroup, void* event, bool forcePersistence);
    using EventGroupRemoveFn = void (*)(void* eventGroup, void* event);
    using RegisterReferenceFn = void (*)(void* entity, void** address);
    using IsPedPointerValidFn = bool (*)(void* ped);
    using FindTaskByTypeFn = void* (*)(void* taskManager, int priority, int taskType);
    using EventGroupHasEventFn = bool (*)(void* eventGroup, const void* event);
    using CleanUpOldReferenceFn = void (*)(void* entity, void** address);
    using GroupProcessFn = void (*)(void* group);
    using GetPedsGroupFn = void* (*)(const void* ped);
    using GetGroupIdFn = int (*)(void* group);
    using AddGroupFollowerFn = void (*)(void* membership, void* follower);
    using RemoveGroupMemberFn = void (*)(void* membership, void* member);
    using BeInGroupConstructorFn = void (*)(void* task, int groupId, bool isLeader);
    using GroupAllocatorGetTypeFn = int (*)(void* allocator);
    using GetPedTypeFlagFn = uint32_t (*)(int pedType);
    using GetAcquaintancesFn = uint32_t (*)(const void* acquaintance, int relationshipType);
    using SetAsAcquaintanceFn = void (*)(void* acquaintance, int relationshipType, uint32_t pedTypeFlag);
    using ClearAsAcquaintanceFn = void (*)(void* acquaintance, int relationshipType, uint32_t pedTypeFlag);

    struct Vec3
    {
        float x;
        float y;
        float z;
    };

    struct PartnerTaskEventStorage
    {
        alignas(16) uint8_t bytes[0x28];
    };

    struct GangRecognitionSnapshot
    {
        void* ped = nullptr;
        uint32_t originalPlayerRelations[5]{};
    };

    struct NativeAwarenessProfileSnapshot
    {
        void* ped = nullptr;
        float originalHearingRange = 0.0f;
        float originalSeeingRange = 0.0f;
        uint32_t originalPedsToScan = 0;
        float originalDecisionRadius = 0.0f;
        bool valid = false;
    };

    Vec3 PedPosition(void* ped);
    float DistanceSquared(const Vec3& a, const Vec3& b);
    void ReleaseOwnedGangProp(void* ped);
    void CancelGangPropPass();
    uint32_t NextGangAmbientRandom();
    uint16_t GetHeldGangPropModel(void* ped);
    void ResolveGangPropModels();
    bool UpdateNativePassengerRide(void* ped);
    bool HasAnyAvailableWeapon(void* ped);

    constexpr size_t kPedIntelligenceOffset = 0x538;
    // Android ARM64 CPool layout from the AML PSDK.
    constexpr size_t kPedPoolByteMapOffset = 0x08;
    constexpr size_t kPedPoolSizeOffset = 0x10;
    constexpr uint8_t kPoolFlagIsFree = 0x80;
    constexpr int kMaximumPedPoolSlots = 512;
    // ARM64 CPad layout: DisablePlayerControls is at +0x110.
    // Only the ped-code bit is managed so the camera-disable bit is untouched.
    constexpr size_t kPadDisablePlayerControlsOffset = 0x110;
    constexpr uint16_t kDisableControlsPedCode = 0x0008;
    constexpr size_t kPedModelIndexOffset = 0x32;
    // Android-matching CPed layout: weapon slots begin at 0x730, each CWeapon
    // is 0x20 bytes, and m_nCurrentWeapon follows the three weapon metadata fields.
    constexpr size_t kPedWeaponSlotsOffset = 0x730;
    constexpr size_t kPedCurrentWeaponSlotOffset = 0x8DC;
    constexpr size_t kWeaponSlotSize = 0x20;
    constexpr int kWeaponTypeUnarmed = 0;
    constexpr size_t kWeaponTotalAmmoOffset = 0x0C;
    constexpr size_t kGunTaskTargetOffset = 0x28;
    constexpr uint32_t kFearGunshotMemoryFrames = 150U;
    constexpr uint32_t kFearScreamCooldownFrames = 900U;
    constexpr uint32_t kFearReactionCooldownFrames = 240U;
    constexpr uint32_t kFearHandsUpDurationFrames = 300U;
    constexpr uint32_t kFearCowerDurationFrames = 100U;
    constexpr float kFearGunshotRadiusSquared = 400.0f;
    constexpr float kFearCloseGunshotRadiusSquared = 100.0f;
    constexpr uint16_t kSpeechContextCower = 347;
    constexpr size_t kRunAnimTaskSize = 0x30;
    constexpr size_t kHandSignalTaskSize = 0x28;
    constexpr int kSecondaryPartialAnimSlot = 4;
    constexpr int kGangAnimationGroup = 52;
    constexpr int kGangTalkAnimationFirst = 279;
    constexpr int kGangTalkAnimationCount = 8;
    constexpr int kGangDrinkAnimation = 299;
    constexpr int kGangSmokeAnimation = 300;
    // ANIM_HANDSIGNAL1 from the matching GTA animation enum. CJ remains a
    // player ped even with the FAM2 model, so the native task cannot infer
    // the gang hand-signal set from CPed::GetPedType() when passed -1.
    constexpr int kGangHandSignalAnimation1 = 320;
    constexpr uint16_t kSpeechContextBoozeReceive = 23;
    constexpr uint16_t kSpeechContextBoozeRequest = 24;
    constexpr uint16_t kSpeechContextChat = 45;
    constexpr uint16_t kSpeechContextPconvGreetMale = 166;
    constexpr uint16_t kSpeechContextSpliffReceive = 200;
    constexpr uint16_t kSpeechContextSpliffRequest = 201;
    constexpr uint32_t kGangPropPassDurationFrames = 30;
    // Ambient props should be uncommon background behavior, not a constant
    // state for every unarmed gang member. 30 seconds between seed attempts.
    constexpr uint32_t kGangGroupPropSeedIntervalFrames = 1800;
    // Check handoff opportunities every 15 seconds, then apply a separate
    // low random chance so finding a pair does not guarantee a handoff.
    constexpr uint32_t kGangGroupPassIntervalFrames = 900;
    constexpr uint32_t kGangGroupSpeechIntervalFrames = 300;
    constexpr size_t kAnimBlockLoadedOffset = 0x10;
    constexpr int kResourceIdIfp = 25575;
    constexpr int kStreamingForceLoad = 8;
    constexpr size_t kGangWanderTaskSize = 0x38;
    // CTaskComplexGoToPointAndStandStill layout on ARM64, rounded to 8-byte alignment.
    constexpr size_t kGoToPointTaskSize = 0x38;
    constexpr float kGangHangoutScanRadiusSquared = 196.0f;
    constexpr float kGangHangoutArrivalRadius = 4.5f;
    // Android 64-bit layout from the Android-matching task definition:
    // CTask (0x10) + CTaskComplex subtask (0x08) + target ped (0x08),
    // two timers (0x08), point route (0x08), and move state/flags (0x04).
    // This totals 0x38 after 8-byte alignment. GTA 2.11.311 runtime
    // confirmation is still required.
    // Android 64-bit CPedGroup layout reconstructed from Android-matching headers.
    // CPedTaskPair is 0x20 bytes because its final bool follows two pointers and two ints.
    constexpr size_t kGroupMembershipOffset = 0x10;
    constexpr size_t kGroupLeaderOffset = 0x50;
    constexpr size_t kGroupDefaultAllocatorOffset = 0x478;
    constexpr size_t kGroupCreatedByOffset = 0x498;
    constexpr size_t kBeInGroupTaskSize = 0x48;
    constexpr int kRandomGroup = 0;
    constexpr int kRandomGroupTaskAllocator = 5;
    constexpr int kMaximumGroupMembers = 8;
    constexpr uint16_t kFam2ModelId = 106;

    constexpr size_t kTaskManagerOffset = 0x08;
    constexpr size_t kPedHealthOffset = 0x6AC;
    constexpr size_t kPedVehicleOffset = 0x708;
    // Android ARM64 CPedIntelligence layout: event group at 0xC8.
    // Ped discovery uses CPools::ms_pPedPool, not the unverified scanner offset.
    constexpr size_t kPedIntelligenceEventGroupOffset = 0xC8;
    // AML PSDK CPedIntelligence Android ARM64 field offsets.
    constexpr size_t kPedIntelligenceHearingRangeOffset = 0x168;
    constexpr size_t kPedIntelligenceSeeingRangeOffset = 0x16C;
    constexpr size_t kPedIntelligencePedsToScanOffset = 0x170;
    constexpr size_t kPedIntelligenceDecisionRadiusOffset = 0x174;
    // CPedIntelligence scanner layouts from the AML PSDK Android ARM64 headers.
    // CEntityScanner is 0x98 bytes on ARM64 with count at +0x08, 16 entity
    // pointers at +0x10, and closest entity at +0x90.
    constexpr size_t kPedIntelligenceVehicleScannerOffset = 0x180;
    constexpr size_t kPedIntelligencePedScannerOffset = 0x218;
    constexpr size_t kEntityScannerCountOffset = 0x08;
    constexpr size_t kEntityScannerEntitiesOffset = 0x10;
    constexpr int kNativeEntityScannerCapacity = 16;
    static_assert(kPedIntelligenceVehicleScannerOffset + 0x98 <= 0x440,
                  "Vehicle scanner exceeds the Android ARM64 intelligence layout");
    static_assert(kPedIntelligencePedScannerOffset + 0x98 <= 0x440,
                  "Pedestrian scanner exceeds the Android ARM64 intelligence layout");
    constexpr size_t kPedTypeOffset = 0x720;
    // Android 2.11.311 ARM64 CPed layout from AML PSDK Ped.h. The
    // CPedAcquaintance member is at +0x640, before the weapon/render fields.
    constexpr size_t kPedAcquaintanceOffset = 0x640;
    constexpr int kPedTypePlayer = 0;
    constexpr int kAcquaintanceRespect = 0;
    constexpr int kAcquaintanceLike = 1;
    constexpr int kAcquaintanceIgnore = 2;
    constexpr int kAcquaintanceDislike = 3;
    constexpr int kAcquaintanceHate = 4;
    constexpr int kAcquaintanceTypeCount = 5;
    constexpr uint32_t kGangRecognitionScanIntervalFrames = 90;
    constexpr size_t kPedCreatedByOffset = 0x548;
    constexpr size_t kPlaceableMatrixOffset = 0x18;
    constexpr size_t kPlaceablePositionOffset = 0x08;
    constexpr size_t kMatrixPositionOffset = 0x30;
    constexpr size_t kPartnerEventTypeOffset = 0x10;
    constexpr size_t kPartnerEventPedOffset = 0x18;
    constexpr size_t kPartnerEventIsLeaderOffset = 0x20;
    constexpr size_t kPartnerEventMeetDistanceOffset = 0x24;
    constexpr int kPedTypeBallas = 7;
    constexpr int kPedTypeGroveStreet = 8;
    constexpr int kPedTypeVagos = 9;
    constexpr int kPedTypeAztecas = 14;
    constexpr int kPedTypeGangFirst = 7;
    constexpr int kPedTypeGangLast = 16;
    constexpr float kTacticalScanRadiusSquared = 2025.0f;
    constexpr float kCombatEngageDistanceSquared = 56.25f;
    constexpr float kCombatGroupEngageDistanceSquared = 196.0f;
    constexpr float kDefensiveThreatDistanceSquared = 144.0f;
    constexpr float kDefensiveRetreatDistance = 10.0f;
    constexpr uint32_t kTacticalScanIntervalFrames = 30;
    constexpr uint32_t kTacticalLogIntervalFrames = 300;
    constexpr uint32_t kTacticalRetryFrames = 300;
    constexpr size_t kKillPedTaskSize = 0x38;
    constexpr size_t kDuckTaskSize = 0x28;
    constexpr int kSecondaryDuckSlot = 1;
    constexpr uint16_t kDefensiveDuckDurationMs = 1800;
    constexpr int kKillPedCompetenceAverage = 1;
    constexpr float kLowHealthRetreatThreshold = 35.0f;
    constexpr int kPedCreatedByGame = 1;
    constexpr int kEventCreatePartnerTaskType = 70;
    constexpr int kTaskComplexPartnerGreet = 1203;
    constexpr int kTaskComplexPartnerChat = 1204;
    constexpr size_t kChatEventIsLeaderOffset = 0x10;
    constexpr size_t kChatEventOtherPedOffset = 0x18;
    constexpr uint32_t kGangChatTrackingFrames = 3600;
    // GTA consumes queued partner events during CPedIntelligence::Process.
    // The post-process hook can therefore observe an empty event queue before
    // the newly-created partner task becomes visible. Keep the interaction
    // alive for a native animation window before considering it complete.
    constexpr uint32_t kGangGreetingMinimumFrames = 240;
    constexpr uint32_t kGangChatMinimumFrames = 900;
    constexpr int kPartnerGreetingTempPriority = 1;
    constexpr int kPartnerGreetingNonTempPriority = 2;
    constexpr int kPartnerGreetTypeA = 1;
    constexpr int kPartnerGreetTypeF = 6;
    // Allow natural interactions when CJ is already standing close to a gang member,
    // while still discovering nearby members across a small street or sidewalk.
    constexpr float kGangGreetingMinimumDistanceSquared = 1.0f;
    constexpr float kGangGreetingMaximumDistanceSquared = 324.0f;
    constexpr uint32_t kGangGreetingCooldownFrames = 1800;
    constexpr uint32_t kGangGreetingRetryFrames = 120;
    constexpr uint32_t kGangGreetingTrackingFrames = 1800;
    constexpr size_t kPrimaryTaskSlot = 3;
    constexpr size_t kTaskGetTypeVtableIndex = 4;
    constexpr size_t kWanderTaskSize = 0x40;
    // CTaskComplexCarDriveWander uses the native road-system autopilot and
    // creates GTA's own CTaskSimpleCarDrive subtask for steering animations.
    constexpr size_t kVehicleDriveWanderTaskSize = 0x38;
    // Reserve a padded ARM64 task block so pointer-sized base/reference fields
    // cannot overrun the constructor's object when ported from 32-bit layouts.
    constexpr size_t kPassengerEnterTaskSize = 0x40;
    // Android 2.11.311 ARM64 CVehicleGTA layout. The matching reverse-engineered
    // structure has CPhysical=0x198 and CVehicleGTA=0x758. Its eight passenger
    // pointers begin at +0x5B0 and m_nMaxPassengers is at +0x5F4.
    constexpr size_t kVehiclePassengersOffset = 0x5B0;
    constexpr size_t kVehicleMaxPassengersOffset = 0x5F4;
    constexpr int kMaximumVehiclePassengerSlots = 8;
    constexpr bool kVehiclePassengerLayoutAvailable = sizeof(void*) == 8;
    static_assert(sizeof(void*) != 8 ||
                  kVehicleMaxPassengersOffset == kVehiclePassengersOffset +
                  kMaximumVehiclePassengerSlots * sizeof(void*) + 4,
                  "Unexpected Android 2.11.311 vehicle passenger layout");
    constexpr float kPassengerRideRadiusSquared = 2500.0f;
    constexpr uint32_t kPassengerRideRetryFrames = 90;
    constexpr int kPassengerEnterTimeoutMs = 25000;
    constexpr int kVehicleDrivingStyleNormal = 0;
    // TASK_SIMPLE_CAR_DRIVE from the matching Android task enum. This is the
    // ordinary in-car task that may already occupy CJ's primary task slot.
    constexpr int kTaskSimpleCarDrive = 709;
    constexpr int kTaskComplexCarDriveWander = 711;
    // GTA's permanent default player-control task after a manual vehicle exit.
    constexpr int kTaskSimplePlayerOnFoot = 0;
    // Original GTA animation enum values from AnimManagerData.h.
    constexpr int kVehicleRelaxedArmAnimationLeft = 162;
    constexpr int kVehicleCigaretteAnimation = 169;
    constexpr int kVehicleAmbientAnimationGroup = 0; // ANIM_STD_PED
    constexpr uint32_t kVehicleSpeedSampleFrames = 15;
    constexpr float kVehicleSlowSpeedPerFrame = 0.14f;
    constexpr uint32_t kVehicleArmRetryFrames = 450;
    constexpr uint32_t kVehicleArmSuccessCooldownFrames = 1200;
    constexpr uint32_t kVehicleSmokeRetryFrames = 900;
    constexpr uint32_t kVehicleSmokeSuccessCooldownFrames = 1800;
    constexpr float kVehicleCruiseSpeed = 18.0f;
    constexpr int kPedMoveWalk = 4;
    constexpr int kPedMoveRun = 6;

    FindPlayerPedFn gFindPlayerPed = nullptr;
    VehicleIsDriverFn gVehicleIsDriver = nullptr;
    VehicleCanPedLeanOutFn gVehicleCanPedLeanOut = nullptr;
    KillPedTaskConstructorFn gKillPedTaskConstructor = nullptr;
    void* gKillPedTaskVtable = nullptr;
    DuckTaskConstructorFn gDuckTaskConstructor = nullptr;
    GetZoneInfoFn gGetZoneInfo = nullptr;
    void* gDuckTaskVtable = nullptr;
    VehicleDriveWanderConstructorFn gVehicleDriveWanderConstructor = nullptr;
    PassengerEnterConstructorFn gPassengerEnterConstructor = nullptr;
    void* gPassengerEnterVtable = nullptr;
    std::atomic<bool> gRideWithGroveEnabled{false};
    std::atomic<bool> gGangCigaretteEnabled{false};
    std::atomic<bool> gGangBeerEnabled{false};
    void* gPassengerRideTask = nullptr;
    void* gPassengerRidePed = nullptr;
    void* gPassengerRideVehicle = nullptr;
    void* gPassengerRideDriver = nullptr;
    uint32_t gPassengerRideRetryFrames = 0;
    GetPadFn gGetPad = nullptr;
    GetPedByRefFn gGetPedByRef = nullptr;
    void* gPedPoolPointerAddress = nullptr;
    bool gPedPoolLimitWarningLogged = false;
    uint32_t gGangRecognitionScanFrames = 0;
    bool gGangRecognitionLogged = false;
    GangRecognitionSnapshot gGangRecognitionSnapshots[kMaximumPedPoolSlots]{};
    uint32_t gAwarenessScanFrames = 0;
    bool gAwarenessScannerWarningLogged = false;
    NativeAwarenessProfileSnapshot gNativeAwarenessProfile{};
    uint32_t gNativeAwarenessProfileRefreshFrames = 0;
    bool gNativeAwarenessProfileLogged = false;
    uint32_t gTacticalScanFrames = 0;
    uint32_t gTacticalLogFrames = 0;
    uint32_t gTacticalCooldownFrames = 0;
    uint32_t gFearGunshotFrames = 0;
    uint32_t gFearGunshotBurst = 0;
    uint32_t gFearReactionCooldown = 0;
    uint32_t gFearScreamCooldown = 0;
    uint32_t gFearTaskFrames = 0;
    void* gFearTask = nullptr;
    void* gFearTaskPed = nullptr;
    Vec3 gFearGunshotPosition{};
    bool gFearGunshotPositionValid = false;
    int gNearbyBallasCount = 0;
    int gNearbyVagosCount = 0;
    int gNearbyAztecasCount = 0;
    int gNearbyOtherGangCount = 0;
    int gNearbyHostileGangCount = 0;
    bool gHomeTerritoryPresence = false;
    bool gHostileTerritoryPresence = false;
    void* gCombatTask = nullptr;
    void* gDefensiveTask = nullptr;
    uint32_t gAwarenessLogFrames = 0;
    int gAwarenessNearbyPedCount = 0;
    int gAwarenessNearbyGroveStreetCount = 0;
    int gAwarenessNearbyUnclassifiedCount = 0;
    int gAwarenessOccupiedVehicleCount = 0;
    float gAwarenessNearestPedDistance = 0.0f;
    float gAwarenessNearestVehicleDistance = 0.0f;
    bool gOwnsPedCodeDisable = false;
    bool gPlayerTaskControlLogged = false;
    bool gCameraInputPassthroughReady = false;
    bool gCameraControlFallbackLogged = false;
    bool gPassengerSymbolsWarningLogged = false;
    uint32_t gPassengerRideDiagnosticFrames = 0;
    PadBoolGetterWithArgFn gOriginalPadGetLookLeft = nullptr;
    PadBoolGetterWithArgFn gOriginalPadGetLookRight = nullptr;
    PadBoolGetterFn gOriginalPadGetLookBehindCar = nullptr;
    PadByteGetterFn gOriginalPadGetLookBehindPed = nullptr;
    PadAxisGetterFn gOriginalPadGetLookLeftRight = nullptr;
    PadAxisGetterFn gOriginalPadGetLookUpDown = nullptr;
    PedIntelligenceProcessFn gOriginalPedIntelligenceProcess = nullptr;
    WeaponFireFn gOriginalWeaponFire = nullptr;
    PedVehicleWeaponFn gRemoveWeaponWhenEnteringVehicle = nullptr;
    PedRestoreVehicleWeaponFn gReplaceWeaponWhenExitingVehicle = nullptr;
    CrimeReportFn gOriginalCrimeReport = nullptr;
    SetWantedLevelNoDropFn gOriginalSetWantedLevelNoDrop = nullptr;
    GetTaskUseGunFn gGetTaskUseGun = nullptr;
    GetFirstAssocGroupFn gGetFirstAssocGroup = nullptr;
    GetAnimAssociationByNameFn gGetAnimAssociationByName = nullptr;
    TaskNewFn gTaskNew = nullptr;
    SetTaskSecondaryFn gSetTaskSecondary = nullptr;
    GetTaskSecondaryFn gGetTaskSecondary = nullptr;
    RunAnimConstructorFn gRunAnimConstructor = nullptr;
    HandSignalConstructorFn gHandSignalConstructor = nullptr;
    PartnerEventDestructorFn gChatEventDestructor = nullptr;
    ModelInfoGetUInt16Fn gModelInfoGetUInt16 = nullptr;
    GiveObjectToPedToHoldFn gGiveObjectToPedToHold = nullptr;
    GetHoldingTaskFn gGetHoldingTask = nullptr;
    GetHeldEntityFn gGetHeldEntity = nullptr;
    HoldEntityPlayAnimFn gHoldEntityPlayAnim = nullptr;
    DropHeldEntityFn gDropHeldEntity = nullptr;
    IsPlayingHandSignalFn gIsPlayingHandSignal = nullptr;
    PedSayFn gPedSay = nullptr;
    AnimBlockIndexFn gAnimBlockIndex = nullptr;
    AnimBlockGetFn gAnimBlockGet = nullptr;
    AnimBlockRefFn gAddAnimBlockRef = nullptr;
    AnimBlockRefFn gRemoveAnimBlockRef = nullptr;
    StreamingRequestModelFn gStreamingRequestModel = nullptr;
    WanderStandardConstructorFn gWanderStandardConstructor = nullptr;
    GangWanderConstructorFn gGangWanderConstructor = nullptr;
    GoToPointConstructorFn gGoToPointConstructor = nullptr;
    GroupProcessFn gOriginalGroupProcess = nullptr;
    GetPedsGroupFn gGetPedsGroup = nullptr;
    GetGroupIdFn gGetGroupId = nullptr;
    AddGroupFollowerFn gAddGroupFollower = nullptr;
    RemoveGroupMemberFn gRemoveGroupMember = nullptr;
    BeInGroupConstructorFn gBeInGroupConstructor = nullptr;
    SetTaskFn gSetTask = nullptr;
    EventConstructorFn gEventConstructor = nullptr;
    PartnerEventDestructorFn gPartnerEventDestructor = nullptr;
    EventGroupAddFn gEventGroupAdd = nullptr;
    EventGroupRemoveFn gEventGroupRemove = nullptr;
    RegisterReferenceFn gRegisterReference = nullptr;
    IsPedPointerValidFn gIsPedPointerValid = nullptr;
    FindTaskByTypeFn gFindTaskByType = nullptr;
    EventGroupHasEventFn gEventGroupHasEvent = nullptr;
    CleanUpOldReferenceFn gCleanUpOldReference = nullptr;
    GetPedTypeFlagFn gGetPedTypeFlag = nullptr;
    GetAcquaintancesFn gGetAcquaintances = nullptr;
    SetAsAcquaintanceFn gSetAsAcquaintance = nullptr;
    ClearAsAcquaintanceFn gClearAsAcquaintance = nullptr;
    void* gPartnerEventVtable = nullptr;
    void* gRunAnimVtable = nullptr;
    void* gHandSignalVtable = nullptr;
    void* gIkChainManager = nullptr;
    IkPointArmFn gIkPointArm = nullptr;
    IkAbortPointArmFn gIkAbortPointArm = nullptr;
    IkIsArmPointingFn gIkIsArmPointing = nullptr;
    void* gChatEventVtable = nullptr;
    void* gWanderStandardVtable = nullptr;
    void* gVehicleDriveWanderVtable = nullptr;
    void* gGangWanderVtable = nullptr;
    void* gGoToPointVtable = nullptr;
    void* gBeInGroupVtable = nullptr;
    const uint8_t* gCutsceneRunning = nullptr;

    void* gWanderTask = nullptr;
    void* gWanderPed = nullptr;
    void* gGangHangoutTask = nullptr;
    void* gGangHangoutPed = nullptr;
    void* gVehicleDriveTask = nullptr;
    void* gVehicleDrivePed = nullptr;
    void* gVehicleDriveVehicle = nullptr;
    bool gVehicleDriveStatusLogged = false;
    bool gVehicleOccupancyMismatchLogged = false;
    void* gVehicleAmbientPed = nullptr;
    void* gVehicleAmbientVehicle = nullptr;
    Vec3 gVehicleAmbientLastPosition{};
    uint32_t gVehicleAmbientSampleFrames = 0;
    uint32_t gVehicleAmbientArmCooldownFrames = 0;
    uint32_t gVehicleAmbientSmokeCooldownFrames = 0;
    bool gVehicleAmbientLowSpeed = false;
    bool gWanderStarted = false;
    bool gWanderSuppressed = false;
    uint32_t gObservedActivationGeneration = 0U;
    bool gCutscenePaused = false;
    bool gAllocationWarningLogged = false;
    bool gProcessHookLogged = false;
    bool gPlayerProcessLogged = false;
    bool gTaskRetryWarningLogged = false;
    uint32_t gTaskRetryFrames = 0;
    uint32_t gVehicleExitRecoveryFrames = 0;
    void* gIgnoredStaleVehiclePed = nullptr;
    void* gIgnoredStaleVehicle = nullptr;
    void* gVehicleWeaponHiddenPed = nullptr;
    void* gVehicleWeaponHiddenVehicle = nullptr;
    uint32_t gWanderBlockDiagnosticFrames = 0;
    uint32_t gGangGreetingCooldownFrames = 0;
    uint32_t gGangGreetingRetryFrames = 0;
    uint32_t gGangGroupJoinRetryFrames = 0;
    bool gPlayerMissionGroupDiagnosticLogged = false;
    uint32_t gGangHangoutCooldownFrames = 0;
    uint32_t gGangHangoutScanRetryFrames = 0;
    uint32_t gGangHangoutCycle = 0;
    int gNextGangGreetingType = kPartnerGreetTypeA;
    void* gGangGreetingOwner = nullptr;
    void* gGangGreetingPartner = nullptr;
    void* gGangGreetingOwnerEvent = nullptr;
    void* gGangGreetingPartnerEvent = nullptr;
    void* gGangGroup = nullptr;
    void* gGangGroupLeader = nullptr;
    void* gGangGroupTask = nullptr;
    bool gGangGroupExitPending = false;
    uint32_t gGangGreetingTrackingFrames = 0;
    uint32_t gGangInteractionMinimumFrames = 0;
    int gGangInteractionTaskType = kTaskComplexPartnerGreet;
    uint32_t gGangInteractionCycle = 0;
    uint32_t gGangAmbientRandomState = 0xC0FFEEU;
    bool gGangAmbientRandomSeeded = false;
    uint16_t gGangSmokeModelId = 0xFFFFU;
    uint16_t gGangDrinkModelId = 0xFFFFU;
    int gGangAnimBlockIndex = -2;
    bool gGangAnimBlockReferenced = false;
    void* gGangHeldObject = nullptr;
    void* gGangHeldObjectOwner = nullptr;
    bool gGangPropAssignmentAttempted = false;
    bool gGangPropModelsLogged = false;
    uint32_t gGangPlayerPropRetryFrames = 0;
    uint32_t gGangGroupPropSeedFrames = 0;
    uint32_t gGangGroupPassRetryFrames = 0;
    uint32_t gGangGroupSpeechRetryFrames = 0;
    uint32_t gGangHandSignalRetryFrames = 0;
    int8_t gGangGroupOriginalCreatedBy = -1;
    void* gGangPassGiver = nullptr;
    void* gGangPassReceiver = nullptr;
    uint16_t gGangPassModelId = 0xFFFFU;
    uint32_t gGangPassRemainingFrames = 0;
    bool gGangPassIkActive = false;
    uint32_t gGangScanDiagnosticCount = 0;
    std::atomic<bool> gReady{false};
    std::atomic<int> gPendingGangAction{0};
    std::atomic<int> gPendingGangMoveStyle{-1};
    std::atomic<int> gGangMoveState{kPedMoveWalk};
    std::atomic<bool> gManualControlEnabled{true};
    std::atomic<bool> gGangGroupJoinRequested{false};
    std::atomic<bool> gGangGroupLeaveRequested{false};

    template <typename T>
    T ReadField(const void* object, size_t offset)
    {
        if (!object)
            return T{};
        const auto* bytes = static_cast<const uint8_t*>(object);
        return *reinterpret_cast<const T*>(bytes + offset);
    }

    int NativeTaskType(void* task)
    {
        if (!task)
            return -1;
        void* vtable = ReadField<void*>(task, 0);
        if (!vtable)
            return -1;
        auto getTaskType = reinterpret_cast<TaskGetTypeFn>(
            ReadField<void*>(vtable, kTaskGetTypeVtableIndex * sizeof(void*)));
        return getTaskType ? getTaskType(task) : -1;
    }

    void EnableNativePlayerTaskControl()
    {
        // Never set GTA's broad player-control lock unless every camera-look
        // getter is hooked. On builds where one symbol is unavailable, keep
        // the camera fully usable instead of locking the entire look input.
        if (!gCameraInputPassthroughReady)
        {
            if (!gCameraControlFallbackLogged)
            {
                cjai::LogRuntime("Camera-safe fallback active: one or more camera input hooks are unavailable, so CJ AI will not set the player-control lock.");
                gCameraControlFallbackLogged = true;
            }
            return;
        }
        if (!gGetPad)
            return;
        void* pad = gGetPad(0);
        if (!pad)
            return;

        auto* disableFlags = reinterpret_cast<uint16_t*>(
            static_cast<uint8_t*>(pad) + kPadDisablePlayerControlsOffset);
        if ((*disableFlags & kDisableControlsPedCode) != 0)
            return;

        *disableFlags = static_cast<uint16_t>(*disableFlags | kDisableControlsPedCode);
        gOwnsPedCodeDisable = true;
        if (!gPlayerTaskControlLogged)
        {
            cjai::LogRuntime("Native player-task control enabled through CPad's ped-code disable flag. Camera-disable flag was left unchanged.");
            gPlayerTaskControlLogged = true;
        }
    }

    void RestoreNativePlayerTaskControl()
    {
        if (!gOwnsPedCodeDisable || !gGetPad)
            return;
        void* pad = gGetPad(0);
        if (!pad)
            return;

        auto* disableFlags = reinterpret_cast<uint16_t*>(
            static_cast<uint8_t*>(pad) + kPadDisablePlayerControlsOffset);
        *disableFlags = static_cast<uint16_t>(*disableFlags & ~kDisableControlsPedCode);
        gOwnsPedCodeDisable = false;
        gPlayerTaskControlLogged = false;
        cjai::LogRuntime("Native player-task control released. Manual movement input restored.");
    }

    template <typename Result, typename Function>
    Result CallCameraInputGetter(void* pad, Function original)
    {
        if (!original)
            return Result{};
        if (!gOwnsPedCodeDisable || !gGetPad || pad != gGetPad(0))
            return original(pad);

        auto* disableFlags = reinterpret_cast<uint16_t*>(
            static_cast<uint8_t*>(pad) + kPadDisablePlayerControlsOffset);
        const uint16_t savedFlags = *disableFlags;
        *disableFlags = static_cast<uint16_t>(savedFlags & ~kDisableControlsPedCode);
        const Result result = original(pad);
        *disableFlags = savedFlags;
        return result;
    }

    bool HookPadGetLookLeft(void* pad, bool argument)
    {
        if (!gOriginalPadGetLookLeft)
            return false;
        if (!gOwnsPedCodeDisable || !gGetPad || pad != gGetPad(0))
            return gOriginalPadGetLookLeft(pad, argument);

        auto* disableFlags = reinterpret_cast<uint16_t*>(
            static_cast<uint8_t*>(pad) + kPadDisablePlayerControlsOffset);
        const uint16_t savedFlags = *disableFlags;
        *disableFlags = static_cast<uint16_t>(savedFlags & ~kDisableControlsPedCode);
        const bool result = gOriginalPadGetLookLeft(pad, argument);
        *disableFlags = savedFlags;
        return result;
    }

    bool HookPadGetLookRight(void* pad, bool argument)
    {
        if (!gOriginalPadGetLookRight)
            return false;
        if (!gOwnsPedCodeDisable || !gGetPad || pad != gGetPad(0))
            return gOriginalPadGetLookRight(pad, argument);

        auto* disableFlags = reinterpret_cast<uint16_t*>(
            static_cast<uint8_t*>(pad) + kPadDisablePlayerControlsOffset);
        const uint16_t savedFlags = *disableFlags;
        *disableFlags = static_cast<uint16_t>(savedFlags & ~kDisableControlsPedCode);
        const bool result = gOriginalPadGetLookRight(pad, argument);
        *disableFlags = savedFlags;
        return result;
    }

    bool HookPadGetLookBehindCar(void* pad)
    {
        return CallCameraInputGetter<bool>(pad, gOriginalPadGetLookBehindCar);
    }

    uint8_t HookPadGetLookBehindPed(void* pad)
    {
        return CallCameraInputGetter<uint8_t>(pad, gOriginalPadGetLookBehindPed);
    }

    int16_t HookPadGetLookLeftRight(void* pad)
    {
        return CallCameraInputGetter<int16_t>(pad, gOriginalPadGetLookLeftRight);
    }

    int16_t HookPadGetLookUpDown(void* pad)
    {
        return CallCameraInputGetter<int16_t>(pad, gOriginalPadGetLookUpDown);
    }

    void* PedIntelligence(void* ped)
    {
        return ReadField<void*>(ped, kPedIntelligenceOffset);
    }

    void* TaskManager(void* intelligence)
    {
        if (!intelligence)
            return nullptr;
        return static_cast<uint8_t*>(intelligence) + kTaskManagerOffset;
    }

    void* CurrentPrimaryTask(void* taskManager)
    {
        return ReadField<void*>(taskManager, kPrimaryTaskSlot * sizeof(void*));
    }

    bool IsPedActuallyInVehicle(void* ped, void* vehicle);

    bool IsPlayerEligibleForWander(void* ped)
    {
        if (!ped || ReadField<float>(ped, kPedHealthOffset) <= 0.0f)
            return false;
        void* vehicle = ReadField<void*>(ped, kPedVehicleOffset);
        if (vehicle && IsPedActuallyInVehicle(ped, vehicle))
            return false;
        return true;
    }

    void ReleaseGangGroupTracking()
    {
        CancelGangPropPass();
        if (gGangGroupLeader && gCleanUpOldReference)
            gCleanUpOldReference(gGangGroupLeader,
                                 reinterpret_cast<void**>(&gGangGroupLeader));
        gGangGroup = nullptr;
        gGangGroupLeader = nullptr;
        gGangGroupOriginalCreatedBy = -1;
        gGangGroupExitPending = false;
        gGangGroupJoinRequested.store(false, std::memory_order_release);
        gGangGroupLeaveRequested.store(false, std::memory_order_release);
        gGangGroupPropSeedFrames = 0;
        gGangGroupPassRetryFrames = 0;
        gGangGroupSpeechRetryFrames = 0;
        gGangPlayerPropRetryFrames = 0;
    }

    void* GroupMembership(void* group)
    {
        return group ? static_cast<uint8_t*>(group) + kGroupMembershipOffset : nullptr;
    }

    bool IsGroupMember(void* group, void* ped)
    {
        void* membership = GroupMembership(group);
        if (!membership || !ped)
            return false;
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            if (ReadField<void*>(membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*)) == ped)
                return true;
        }
        return false;
    }

    bool IsHostileLosSantosGangType(int pedType)
    {
        return pedType == kPedTypeBallas || pedType == kPedTypeVagos ||
               pedType == kPedTypeAztecas;
    }

    bool IsValidGroveStreetLeader(void* ped)
    {
        return ped && gIsPedPointerValid && gIsPedPointerValid(ped) &&
               ReadField<int>(ped, kPedTypeOffset) == kPedTypeGroveStreet &&
               ReadField<uint8_t>(ped, kPedCreatedByOffset) == kPedCreatedByGame &&
               ReadField<float>(ped, kPedHealthOffset) > 0.0f;
    }

    bool IsValidGroveStreetDriver(void* ped)
    {
        // Ambient population peds are commonly marked RANDOM rather than GAME.
        // Passenger discovery must classify by live Grove Street ped type, not
        // by the creation source used by scripted group-leader selection.
        return ped && gIsPedPointerValid && gIsPedPointerValid(ped) &&
               ReadField<int>(ped, kPedTypeOffset) == kPedTypeGroveStreet &&
               ReadField<float>(ped, kPedHealthOffset) > 0.0f;
    }

    int GetVehiclePassengerSeatCount(const void* vehicle)
    {
        if (!vehicle || !kVehiclePassengerLayoutAvailable)
            return 0;
        const int count = ReadField<uint8_t>(vehicle, kVehicleMaxPassengersOffset);
        // CCarEnterExit passenger slots 0..2 map to the three regular car doors.
        return count < 3 ? count : 3;
    }

    // GTA's passenger task constructor expects a door node, not the passenger
    // pointer-array index. For ordinary four-wheel Grove Street cars:
    // passenger[0] = front-right door 8, passenger[1] = rear-left door 11,
    // passenger[2] = rear-right door 9. Passing 0 was an invalid door and could
    // make GTA choose an incorrect entry path, including a driver-side theft event.
    int PassengerSeatIndexToCarDoor(int passengerIndex)
    {
        switch (passengerIndex)
        {
        case 0: return 8;  // CAR_DOOR_RF
        case 1: return 11; // CAR_DOOR_LR
        case 2: return 9;  // CAR_DOOR_RR
        default: return -1;
        }
    }

    void* GetVehiclePassengerFromLayout(const void* vehicle, int passengerIndex)
    {
        if (!vehicle || !kVehiclePassengerLayoutAvailable || passengerIndex < 0 ||
            passengerIndex >= kMaximumVehiclePassengerSlots)
            return nullptr;
        return ReadField<void*>(vehicle, kVehiclePassengersOffset +
            static_cast<size_t>(passengerIndex) * sizeof(void*));
    }

    bool IsPedActuallyInVehicle(void* ped, void* vehicle)
    {
        if (!ped || !vehicle)
            return false;
        if (gVehicleIsDriver && gVehicleIsDriver(vehicle, ped))
            return true;

        const int passengerCount = ReadField<uint8_t>(vehicle, kVehicleMaxPassengersOffset);
        const int safeCount = passengerCount < kMaximumVehiclePassengerSlots
            ? passengerCount : kMaximumVehiclePassengerSlots;
        for (int seat = 0; seat < safeCount; ++seat)
        {
            if (GetVehiclePassengerFromLayout(vehicle, seat) == ped)
                return true;
        }
        return false;
    }

    bool IsEligibleGroveStreetPed(void* ped)
    {
        return ped && gIsPedPointerValid && gIsPedPointerValid(ped) &&
               ReadField<int>(ped, kPedTypeOffset) == kPedTypeGroveStreet &&
               ReadField<uint8_t>(ped, kPedCreatedByOffset) == kPedCreatedByGame &&
               ReadField<float>(ped, kPedHealthOffset) > 0.0f &&
               !ReadField<void*>(ped, kPedVehicleOffset);
    }

    void RemovePlayerFromTrackedGroup(void* playerPed)
    {
        if (gGangGroup && playerPed && gRemoveGroupMember && IsGroupMember(gGangGroup, playerPed))
            gRemoveGroupMember(GroupMembership(gGangGroup), playerPed);
    }

    void ReleaseGangGroupMembership(void* playerPed, bool removeMembership)
    {
        CancelGangPropPass();
        void* group = gGangGroup;
        void* groupTask = gGangGroupTask;
        if (group && gGangGroupOriginalCreatedBy >= 0)
        {
            *reinterpret_cast<int8_t*>(static_cast<uint8_t*>(group) + kGroupCreatedByOffset) =
                gGangGroupOriginalCreatedBy;
            cjai::LogRuntime("FAM2 restored the Grove Street group's original random-group behavior during cleanup.");
        }
        if (group && removeMembership && playerPed)
        {
            RemovePlayerFromTrackedGroup(playerPed);
            if (gOriginalGroupProcess)
                gOriginalGroupProcess(group);
        }

        // CTaskComplexBeInGroup is our primary wrapper around the native
        // CPedGroup task allocator. Remove it only if it still owns CJ's slot.
        if (playerPed && groupTask && gSetTask)
        {
            void* taskManager = TaskManager(PedIntelligence(playerPed));
            if (taskManager && CurrentPrimaryTask(taskManager) == groupTask)
                gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), false);
        }

        gGangGroupTask = nullptr;
        gGangGroupPropSeedFrames = 0;
        gGangGroupPassRetryFrames = 0;
        gGangGroupSpeechRetryFrames = 0;
        gGangPlayerPropRetryFrames = 0;
        ReleaseGangGroupTracking();
    }

    void ReleaseGangGreetingTracking()
    {
        if (gCleanUpOldReference)
        {
            if (gGangGreetingOwner)
                gCleanUpOldReference(gGangGreetingOwner,
                                     reinterpret_cast<void**>(&gGangGreetingOwner));
            if (gGangGreetingPartner)
                gCleanUpOldReference(gGangGreetingPartner,
                                     reinterpret_cast<void**>(&gGangGreetingPartner));
        }

        gGangGreetingOwner = nullptr;
        gGangGreetingPartner = nullptr;
        gGangGreetingOwnerEvent = nullptr;
        gGangGreetingPartnerEvent = nullptr;
        gGangGreetingTrackingFrames = 0;
        gGangInteractionMinimumFrames = 0;
        gGangInteractionTaskType = kTaskComplexPartnerGreet;
    }

    bool IsPartnerGreetingActive(void* ped)
    {
        if (!ped || !gFindTaskByType)
            return false;
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return false;
        return gFindTaskByType(taskManager, kPartnerGreetingTempPriority,
                               gGangInteractionTaskType) != nullptr ||
               gFindTaskByType(taskManager, kPartnerGreetingNonTempPriority,
                               gGangInteractionTaskType) != nullptr;
    }

    bool HasAnyPartnerInteraction(void* ped)
    {
        if (!ped || !gFindTaskByType)
            return false;
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return false;
        const int taskTypes[] = { kTaskComplexPartnerGreet, kTaskComplexPartnerChat };
        const int priorities[] = {
            kPartnerGreetingTempPriority,
            kPartnerGreetingNonTempPriority
        };
        for (int priority : priorities)
            for (int taskType : taskTypes)
                if (gFindTaskByType(taskManager, priority, taskType))
                    return true;
        return false;
    }

    void RemoveQueuedPartnerEvent(void* ped, void* event)
    {
        if (!ped || !event || !gEventGroupHasEvent || !gEventGroupRemove)
            return;

        void* intelligence = PedIntelligence(ped);
        if (!intelligence)
            return;

        void* eventGroup = static_cast<uint8_t*>(intelligence) +
                           kPedIntelligenceEventGroupOffset;
        if (gEventGroupHasEvent(eventGroup, event))
            gEventGroupRemove(eventGroup, event);
    }

    void ClearActivePartnerGreeting(void* ped)
    {
        if (!ped || !gFindTaskByType || !gSetTask)
            return;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (!taskManager)
            return;

        const int priorities[] = {
            kPartnerGreetingTempPriority,
            kPartnerGreetingNonTempPriority
        };
        for (int priority : priorities)
        {
            if (gFindTaskByType(taskManager, priority, gGangInteractionTaskType))
                gSetTask(taskManager, nullptr, priority, false);
        }
    }

    void ClearNativeGangGreeting()
    {
        void* owner = gGangGreetingOwner;
        void* partner = gGangGreetingPartner;

        if (owner && gIsPedPointerValid && gIsPedPointerValid(owner))
        {
            RemoveQueuedPartnerEvent(owner, gGangGreetingOwnerEvent);
            ClearActivePartnerGreeting(owner);
        }

        if (partner && gIsPedPointerValid && gIsPedPointerValid(partner))
        {
            RemoveQueuedPartnerEvent(partner, gGangGreetingPartnerEvent);
            ClearActivePartnerGreeting(partner);
        }

        ReleaseGangGreetingTracking();
    }

    void ClearNativeVehicleDriveTask(void* fallbackPed)
    {
        void* owner = gVehicleDrivePed ? gVehicleDrivePed : fallbackPed;
        if (owner && gVehicleDriveTask && gSetTask)
        {
            void* taskManager = TaskManager(PedIntelligence(owner));
            if (taskManager)
            {
                void* currentTask = CurrentPrimaryTask(taskManager);
                // GTA keeps CTaskComplexCarDriveWander as the primary task
                // while its CTaskSimpleCarDrive child performs the actual
                // steering. Find by native task type as well as by pointer so
                // a changed subtask pointer cannot leave cruise autopilot on.
                void* nativeDriveTask = gFindTaskByType
                    ? gFindTaskByType(taskManager, static_cast<int>(kPrimaryTaskSlot),
                                      kTaskComplexCarDriveWander)
                    : nullptr;
                if (currentTask == gVehicleDriveTask || nativeDriveTask == gVehicleDriveTask ||
                    nativeDriveTask)
                {
                    gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), true);
                    cjai::LogRuntime("CJ vehicle AI task removed. GTA's original car-driving task is releasing its autopilot settings.");
                }
                else
                    cjai::LogRuntime("WARNING: CJ vehicle AI task was no longer in the primary slot. Checking native task ownership before releasing controls.");
            }
        }
        gVehicleDriveTask = nullptr;
        gVehicleDrivePed = nullptr;
        gVehicleDriveVehicle = nullptr;
        gVehicleDriveStatusLogged = false;
        gVehicleAmbientPed = nullptr;
        gVehicleAmbientVehicle = nullptr;
        gVehicleAmbientSampleFrames = 0;
        gVehicleAmbientArmCooldownFrames = 0;
        gVehicleAmbientSmokeCooldownFrames = 0;
        gVehicleAmbientLowSpeed = false;
        RestoreNativePlayerTaskControl();
    }

    void UpdateNativeVehicleAmbientAnimations(void* ped, void* vehicle)
    {
        ResolveGangPropModels();
        if (!ped || !vehicle || !gTaskNew || !gSetTaskSecondary ||
            !gRunAnimConstructor || !gRunAnimVtable)
            return;

        if (gVehicleAmbientPed != ped || gVehicleAmbientVehicle != vehicle)
        {
            gVehicleAmbientPed = ped;
            gVehicleAmbientVehicle = vehicle;
            gVehicleAmbientLastPosition = PedPosition(vehicle);
            gVehicleAmbientSampleFrames = 0;
            gVehicleAmbientArmCooldownFrames = 300;
            gVehicleAmbientSmokeCooldownFrames = 900;
            gVehicleAmbientLowSpeed = false;
        }

        if (gVehicleAmbientArmCooldownFrames > 0)
            --gVehicleAmbientArmCooldownFrames;
        if (gVehicleAmbientSmokeCooldownFrames > 0)
            --gVehicleAmbientSmokeCooldownFrames;

        if (++gVehicleAmbientSampleFrames >= kVehicleSpeedSampleFrames)
        {
            const Vec3 position = PedPosition(vehicle);
            const float distance = std::sqrt(DistanceSquared(position, gVehicleAmbientLastPosition));
            const float speedPerFrame = distance / static_cast<float>(gVehicleAmbientSampleFrames);
            gVehicleAmbientLowSpeed = speedPerFrame <= kVehicleSlowSpeedPerFrame;
            gVehicleAmbientLastPosition = position;
            gVehicleAmbientSampleFrames = 0;
        }

        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return;

        // Original GTA relaxed arm-tap animations are only used at low speed
        // or while stopped. Keep them rare and never replace the driving task.
        const bool holdingCigarette = gGangSmokeModelId != 0xFFFFU &&
            GetHeldGangPropModel(ped) == gGangSmokeModelId;
        const bool canRelaxArm = gVehicleCanPedLeanOut &&
            gVehicleCanPedLeanOut(vehicle, ped);
        if (gVehicleAmbientLowSpeed && canRelaxArm && !holdingCigarette &&
            gVehicleAmbientArmCooldownFrames == 0 &&
            (!gGetTaskSecondary || !gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot)) &&
            (NextGangAmbientRandom() % 100U) < 15U)
        {
            void* task = gTaskNew(kRunAnimTaskSize);
            if (task)
            {
                std::memset(task, 0, kRunAnimTaskSize);
                gRunAnimConstructor(task, kVehicleAmbientAnimationGroup,
                                    kVehicleRelaxedArmAnimationLeft, 4.0f, false);
                *reinterpret_cast<void**>(task) =
                    static_cast<uint8_t*>(gRunAnimVtable) + 16;
                gSetTaskSecondary(taskManager, task, kSecondaryPartialAnimSlot);
                gVehicleAmbientArmCooldownFrames = kVehicleArmSuccessCooldownFrames;
                cjai::LogRuntime("CJ vehicle ambient: occasional native relaxed arm-out animation started at low speed.");
            }
            else
                gVehicleAmbientArmCooldownFrames = kVehicleArmRetryFrames;
        }
        else if (gVehicleAmbientArmCooldownFrames == 0)
            gVehicleAmbientArmCooldownFrames = kVehicleArmRetryFrames;

        // GTA's original in-car smoking animation is only available when CJ
        // already has the cigarette prop. Do not create one just for driving.
        if (gVehicleAmbientLowSpeed && gVehicleAmbientSmokeCooldownFrames == 0 &&
            gGetHeldEntity && gGetHoldingTask && gHoldEntityPlayAnim &&
            gGangSmokeModelId != 0xFFFFU &&
            GetHeldGangPropModel(ped) == gGangSmokeModelId &&
            (NextGangAmbientRandom() % 100U) < 8U)
        {
            void* holdingTask = gGetHoldingTask(ped);
            if (holdingTask)
            {
                gHoldEntityPlayAnim(holdingTask, kVehicleCigaretteAnimation,
                                    kVehicleAmbientAnimationGroup);
                gVehicleAmbientSmokeCooldownFrames = kVehicleSmokeSuccessCooldownFrames;
                cjai::LogRuntime("CJ vehicle ambient: rare original in-car cigarette animation started.");
            }
            else
                gVehicleAmbientSmokeCooldownFrames = kVehicleSmokeRetryFrames;
        }
        else if (gVehicleAmbientSmokeCooldownFrames == 0)
            gVehicleAmbientSmokeCooldownFrames = kVehicleSmokeRetryFrames;
    }

    bool StartNativeVehicleDrive(void* ped, void* vehicle)
    {
        if (!ped || !vehicle || !gTaskNew || !gSetTask ||
            !gVehicleIsDriver || !gVehicleDriveWanderConstructor ||
            !gVehicleDriveWanderVtable)
            return false;
        if (!gVehicleIsDriver(vehicle, ped))
        {
            if (gVehicleDriveTask)
                ClearNativeVehicleDriveTask(ped);
            if (!gVehicleDriveStatusLogged)
                cjai::LogRuntime("Vehicle AI is waiting because CJ is not in the driver seat. Passenger control is left unchanged.");
            gVehicleDriveStatusLogged = true;
            return false;
        }

        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return false;
        void* currentTask = CurrentPrimaryTask(taskManager);
        if (gVehicleDriveTask && gVehicleDrivePed == ped &&
            gVehicleDriveVehicle == vehicle && currentTask == gVehicleDriveTask)
        {
            EnableNativePlayerTaskControl();
            return true;
        }
        if (gVehicleWeaponHiddenPed == ped)
        {
            void* weaponTaskManager = TaskManager(PedIntelligence(ped));
            void* weaponTask = weaponTaskManager
                ? CurrentPrimaryTask(weaponTaskManager) : nullptr;
            const int weaponTaskType = weaponTask ? NativeTaskType(weaponTask) : -1;
            const bool exitingVehicle = weaponTaskType == 704 || weaponTaskType == 705 ||
                weaponTaskType == 706 || weaponTaskType == 707 || weaponTaskType == 708 ||
                weaponTaskType == 714 || weaponTaskType == 716 || weaponTaskType == 730 ||
                (weaponTaskType >= 813 && weaponTaskType <= 825) ||
                weaponTaskType == 834;
            if (!exitingVehicle && gReplaceWeaponWhenExitingVehicle)
            {
                gReplaceWeaponWhenExitingVehicle(ped);
                cjai::LogRuntime("CJ AI restored the saved weapon after the vehicle-exit task completed.");
                gVehicleWeaponHiddenPed = nullptr;
                gVehicleWeaponHiddenVehicle = nullptr;
            }
        }
        if (gVehicleDriveTask)
            ClearNativeVehicleDriveTask(ped);
        currentTask = CurrentPrimaryTask(taskManager);
        if (currentTask)
        {
            // Replace only GTA's ordinary car-drive task. Preserve mission,
            // cutscene, enter/exit, and every other task that owns this slot.
            void* defaultCarDriveTask = gFindTaskByType
                ? gFindTaskByType(taskManager, static_cast<int>(kPrimaryTaskSlot),
                                  kTaskSimpleCarDrive)
                : nullptr;
            if (currentTask != defaultCarDriveTask)
                return false;
        }

        void* task = gTaskNew(kVehicleDriveWanderTaskSize);
        if (!task)
        {
            cjai::LogRuntime("WARNING: GTA could not allocate the native vehicle-wander task.");
            return false;
        }
        std::memset(task, 0, kVehicleDriveWanderTaskSize);
        gVehicleDriveWanderConstructor(task, vehicle,
            kVehicleDrivingStyleNormal, kVehicleCruiseSpeed);
        *reinterpret_cast<void**>(task) =
            static_cast<uint8_t*>(gVehicleDriveWanderVtable) + 16;
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
        {
            cjai::LogRuntime("WARNING: GTA rejected the native vehicle-wander task. The existing vehicle task was preserved.");
            return false;
        }

        gVehicleDriveTask = task;
        gVehicleDrivePed = ped;
        gVehicleDriveVehicle = vehicle;
        gVehicleDriveStatusLogged = true;
        EnableNativePlayerTaskControl();
        cjai::LogRuntime("CJ AI installed GTA's native car-wander driver task. Road navigation, steering, and driver animations are handled by the original game tasks.");
        return true;
    }

    void ClearOurWanderTask(void* ped, bool preserveGangProp = false)
    {
        ClearNativeVehicleDriveTask(ped);
        ClearNativeGangGreeting();
        gGangHangoutTask = nullptr;
        gGangHangoutPed = nullptr;
        CancelGangPropPass();
        if (!preserveGangProp)
            ReleaseOwnedGangProp(ped);
        ReleaseGangGroupMembership(ped, true);
        if (gPassengerRideTask && gPassengerRidePed == ped)
        {
            void* passengerTaskManager = TaskManager(PedIntelligence(ped));
            if (passengerTaskManager && gSetTask &&
                CurrentPrimaryTask(passengerTaskManager) == gPassengerRideTask)
                gSetTask(passengerTaskManager, nullptr, 3, true);
            gPassengerRideTask = nullptr;
            gPassengerRidePed = nullptr;
            gPassengerRideVehicle = nullptr;
            gPassengerRideDriver = nullptr;
            gPassengerRideRetryFrames = 0;
        }

        if (!ped || !gWanderTask || gWanderPed != ped || !gSetTask)
        {
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            RestoreNativePlayerTaskControl();
            return;
        }

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (taskManager && CurrentPrimaryTask(taskManager) == gWanderTask)
        {
            // Clear only our primary task. GTA's default player-on-foot task and
            // secondary tasks remain intact, so normal manual controls resume.
            gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), false);
            if (logger)
                logger->Info("CJ AI native Grove Street wander task stopped. Manual player control restored.");
            cjai::LogRuntime("Native AI task stopped. Manual control restored.");
        }

        gWanderTask = nullptr;
        gWanderPed = nullptr;
        RestoreNativePlayerTaskControl();
    }

    bool StartNativeWander(void* ped)
    {
        if (!ped || !gTaskNew || !gSetTask)
            return false;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (!taskManager)
        {
            if (!gTaskRetryWarningLogged)
                cjai::LogRuntime("WARNING: CJ AI found the player ped, but its task manager is null.");
            gTaskRetryWarningLogged = true;
            return false;
        }

        const bool useGangWander =
            ReadField<uint16_t>(ped, kPedModelIndexOffset) == kFam2ModelId &&
            gGangWanderConstructor && gGangWanderVtable;
        if (!useGangWander && (!gWanderStandardConstructor || !gWanderStandardVtable))
        {
            if (!gTaskRetryWarningLogged)
                cjai::LogRuntime("WARNING: No compatible native task constructor is available for the current player model.");
            gTaskRetryWarningLogged = true;
            return false;
        }

        cjai::SetCrashStage(20);
        const size_t taskSize = useGangWander ? kGangWanderTaskSize : kWanderTaskSize;
        void* task = gTaskNew(taskSize);
        if (!task)
        {
            if (!gAllocationWarningLogged)
            {
                if (logger)
                    logger->Print(LogP_Warn, "GTA could not allocate a native wander task. CJ AI will retry shortly.");
                cjai::LogRuntime("WARNING: GTA task allocator returned null. AI will retry after a delay.");
            }
            gAllocationWarningLogged = true;
            return false;
        }

        std::memset(task, 0, taskSize);
        cjai::SetCrashStage(21);
        if (useGangWander)
        {
            // Match the native task assigned to ordinary Grove Street gang peds.
            // This is the regular gang-ped wander task, not a leadership task.
            gGangWanderConstructor(task, gGangMoveState.load(std::memory_order_acquire), 0, 5000, true, 0.5f);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gGangWanderVtable) + 16;
        }
        else
        {
            gWanderStandardConstructor(task, gGangMoveState.load(std::memory_order_acquire), 0, true);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gWanderStandardVtable) + 16;
        }

        cjai::SetCrashStage(22);
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
        {
            if (logger)
                logger->Print(LogP_Warn, "GTA did not accept the native wander task. CJ AI will not override another task.");
            cjai::LogRuntime("WARNING: GTA rejected the native AI task. Existing task was preserved.");
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderSuppressed = false;
            gWanderStarted = false;
            gTaskRetryFrames = 90U;
            return false;
        }

        gWanderTask = task;
        gWanderPed = ped;
        gAllocationWarningLogged = false;
        gTaskRetryFrames = 0;
        gWanderStarted = true;
        gTaskRetryWarningLogged = false;
        EnableNativePlayerTaskControl();
        cjai::SetCrashStage(23);
        cjai::LogRuntime(useGangWander ? "FAM2 native ordinary gang-member wander task installed." : "Native standard pedestrian wander task installed.");
        if (logger)
        {
            if (useGangWander)
                logger->Info("CJ AI started GTA's native ordinary Grove Street gang-member wander task. No gang leadership or recruitment behavior is used.");
            else
                logger->Info("CJ AI started GTA's native standard wander task. Camera controls remain available while GTA's task drives movement.");
        }
        return true;
    }

    void UpdateNativeWander(void* ped)
    {
        const cjai::State state = cjai::GetState();
        if (state == cjai::State::Requested)
        {
            const uint32_t activationGeneration = cjai::GetActivationGeneration();
            if (activationGeneration != gObservedActivationGeneration)
            {
                // A quick OFF/ON sequence can happen between two game-thread
                // callbacks, so the disabled state may never be observed here.
                // Start each explicit enable from clean internal task tracking,
                // while ClearOurWanderTask only removes tasks owned by this mod.
                ClearOurWanderTask(ped);
                gWanderTask = nullptr;
                gWanderPed = nullptr;
                gWanderStarted = false;
                gWanderSuppressed = false;
                gTaskRetryFrames = 0U;
                // Preserve the bounded exit-recovery counter across quick
                // OFF/ON toggles. Repeated enables must not restart the grace
                // period forever while GTA has no active primary task.
                gWanderBlockDiagnosticFrames = 0U;
                gPassengerRideRetryFrames = 0U;
                gObservedActivationGeneration = activationGeneration;
                cjai::LogRuntimef(
                    "CJ AI activation generation %u detected. Cleared stale AI task tracking and restarting from the current player state.",
                    activationGeneration);
            }
        }
        if (state != cjai::State::Requested)
        {
            // If CJ AI is disabled while driving, restore GTA's saved weapon
            // only after the native vehicle-exit task has completed.
            if (gVehicleWeaponHiddenPed == ped)
            {
                void* weaponTaskManager = TaskManager(PedIntelligence(ped));
                void* weaponTask = weaponTaskManager
                    ? CurrentPrimaryTask(weaponTaskManager) : nullptr;
                const int weaponTaskType = weaponTask ? NativeTaskType(weaponTask) : -1;
                void* weaponVehicle = ReadField<void*>(ped, kPedVehicleOffset);
                const bool stillInVehicle = weaponVehicle &&
                    IsPedActuallyInVehicle(ped, weaponVehicle);
                const bool exitingVehicle = weaponTaskType == 704 || weaponTaskType == 705 ||
                    weaponTaskType == 706 || weaponTaskType == 707 || weaponTaskType == 708 ||
                    weaponTaskType == 714 || weaponTaskType == 716 || weaponTaskType == 730 ||
                    (weaponTaskType >= 813 && weaponTaskType <= 825) ||
                    weaponTaskType == 834;
                if (!stillInVehicle && !exitingVehicle && gReplaceWeaponWhenExitingVehicle)
                {
                    gReplaceWeaponWhenExitingVehicle(ped);
                    cjai::LogRuntime("Restored CJ's saved weapon after leaving a vehicle while CJ AI was disabled.");
                    gVehicleWeaponHiddenPed = nullptr;
                    gVehicleWeaponHiddenVehicle = nullptr;
                }
            }
            void* fearTaskManager = TaskManager(PedIntelligence(ped));
            if (fearTaskManager && gSetTask)
            {
                void* activeTask = CurrentPrimaryTask(fearTaskManager);
                if (activeTask && (activeTask == gFearTask ||
                    activeTask == gDefensiveTask || activeTask == gCombatTask))
                    gSetTask(fearTaskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), true);
            }
            gFearTask = nullptr;
            gFearTaskPed = nullptr;
            gFearTaskFrames = 0U;
            gDefensiveTask = nullptr;
            gCombatTask = nullptr;
            ClearOurWanderTask(ped);
            gWanderStarted = false;
            gWanderSuppressed = false;
            gCutscenePaused = false;
            gTaskRetryFrames = 0;
            // Keep any partially elapsed stale-pointer recovery grace period
            // across STOP AI so a quick re-enable can still recover.
            gWanderBlockDiagnosticFrames = 0;
            gAllocationWarningLogged = false;
            gPendingGangAction.store(0, std::memory_order_release);
            gPendingGangMoveStyle.store(-1, std::memory_order_release);
            cjai::SetCrashAiEnabled(false);
            return;
        }

        cjai::SetCrashAiEnabled(true);

        if (gGangGroup &&
            ReadField<uint16_t>(ped, kPedModelIndexOffset) != kFam2ModelId)
        {
            ReleaseGangGroupMembership(ped, true);
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderStarted = false;
            gWanderSuppressed = false;
            cjai::LogRuntime("FAM2 group membership released because the player no longer uses model 106.");
        }

        if (gVehicleDrivePed && gVehicleDrivePed != ped)
        {
            if (gIsPedPointerValid && gIsPedPointerValid(gVehicleDrivePed))
                ClearNativeVehicleDriveTask(gVehicleDrivePed);
            else
            {
                gVehicleDriveTask = nullptr;
                gVehicleDrivePed = nullptr;
                gVehicleDriveVehicle = nullptr;
                RestoreNativePlayerTaskControl();
            }
        }

        if (gWanderPed && gWanderPed != ped)
        {
            // A respawn or player-ped replacement invalidates the old task owner.
            ReleaseOwnedGangProp(gWanderPed);
            // Remove the old ped from its ambient group only while the pool still
            // confirms that the pointer identifies a live ped.
            void* oldPed = gWanderPed;
            if (gGangGroup && oldPed && gIsPedPointerValid && gIsPedPointerValid(oldPed))
                ReleaseGangGroupMembership(oldPed, true);
            else
            {
                gGangGroupTask = nullptr;
                ReleaseGangGroupTracking();
            }
            RestoreNativePlayerTaskControl();
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderStarted = false;
            gWanderSuppressed = false;
            }

        // Let story cutscenes own the player task. Resume native wandering when
        // the cutscene ends if the wander task was displaced by the cutscene.
        if (gCutsceneRunning && *gCutsceneRunning != 0U)
        {
            if (gVehicleDriveTask)
                ClearNativeVehicleDriveTask(ped);
            RestoreNativePlayerTaskControl();
            gCutscenePaused = true;
            return;
        }

        void* tacticalTaskManager = TaskManager(PedIntelligence(ped));
        void* tacticalPrimaryTask = tacticalTaskManager
            ? CurrentPrimaryTask(tacticalTaskManager) : nullptr;
        const bool manualControl = gManualControlEnabled.load(std::memory_order_acquire);
        if ((gCombatTask && tacticalPrimaryTask == gCombatTask) ||
            (gDefensiveTask && tacticalPrimaryTask == gDefensiveTask) ||
            (gFearTask && gFearTaskPed == ped && tacticalPrimaryTask == gFearTask))
        {
            if (manualControl)
            {
                if (tacticalTaskManager && gSetTask)
                    gSetTask(tacticalTaskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), true);
                gCombatTask = nullptr;
                gDefensiveTask = nullptr;
                gFearTask = nullptr;
                gFearTaskPed = nullptr;
                gFearTaskFrames = 0U;
                gTacticalCooldownFrames = kTacticalRetryFrames;
                RestoreNativePlayerTaskControl();
                cjai::LogRuntime("Manual FAM2 control cleared only CJ AI-owned tactical tasks.");
                return;
            }
            EnableNativePlayerTaskControl();
            return;
        }
        if (gCombatTask || gDefensiveTask)
        {
            gCombatTask = nullptr;
            gDefensiveTask = nullptr;
            gTacticalCooldownFrames = kTacticalRetryFrames;
            cjai::LogRuntime("CJ tactical task completed. Returning control to the normal gang-member AI controller.");
        }

        if (gCutscenePaused)
        {
            gCutscenePaused = false;
            if (gWanderTask && gWanderPed == ped)
            {
                void* taskManager = TaskManager(PedIntelligence(ped));
                if (!taskManager || CurrentPrimaryTask(taskManager) != gWanderTask)
                {
                    gWanderTask = nullptr;
                    gWanderPed = nullptr;
                    gWanderStarted = false;
                }
            }
        }

        // When CJ is driving, switch from pedestrian wandering to GTA's native
        // road-system car AI. Only take over the wheel when CJ is the actual
        // driver. Passenger seats and mission-owned vehicle tasks are untouched.
        void* currentVehicle = ReadField<void*>(ped, kPedVehicleOffset);
        if (currentVehicle && !IsPedActuallyInVehicle(ped, currentVehicle))
        {
            // A failed native passenger-entry can leave CPed::m_pVehicle stale
            // after GTA has already removed CJ from every seat. Once GTA has no
            // primary task, remember this exact stale pointer after a bounded
            // grace period so pedestrian AI can resume without writing the
            // vehicle field or aborting a native enter/leave task.
            if (gIgnoredStaleVehiclePed == ped &&
                gIgnoredStaleVehicle == currentVehicle)
            {
                currentVehicle = nullptr;
            }
            else
            {
                void* exitTaskManager = TaskManager(PedIntelligence(ped));
                void* exitTask = exitTaskManager ? CurrentPrimaryTask(exitTaskManager) : nullptr;
                const int exitTaskType = exitTask ? NativeTaskType(exitTask) : -1;
                if (!gVehicleOccupancyMismatchLogged)
                {
                    cjai::LogRuntimef(
                        "CJ vehicle pointer no longer matches vehicle occupancy. Waiting for GTA's exit task before pedestrian recovery. vehicle=%p task=%p task_type=%d.",
                        currentVehicle, exitTask, exitTaskType);
                    gVehicleOccupancyMismatchLogged = true;
                }
                currentVehicle = nullptr;
                gWanderSuppressed = true;
                gWanderStarted = true;
            }
        }
        else if (currentVehicle)
        {
            gIgnoredStaleVehiclePed = nullptr;
            gIgnoredStaleVehicle = nullptr;
            gVehicleOccupancyMismatchLogged = false;
            // A vehicle task replaces pedestrian wandering. Reset the on-foot
            // start latch on every in-vehicle frame so exiting the vehicle always
            // creates a fresh native pedestrian task instead of waiting forever.
            gWanderStarted = false;
            gWanderSuppressed = false;
            gTaskRetryFrames = 0;
            gVehicleExitRecoveryFrames = 0;
            gWanderBlockDiagnosticFrames = 0;
            if (gVehicleIsDriver && gVehicleIsDriver(currentVehicle, ped) &&
                gVehicleWeaponHiddenPed != ped && gRemoveWeaponWhenEnteringVehicle)
            {
                // Use GTA's native save-and-hide routine so weapon ammo and
                // the selected weapon are preserved and restored on exit.
                gRemoveWeaponWhenEnteringVehicle(ped, 0);
                gVehicleWeaponHiddenPed = ped;
                gVehicleWeaponHiddenVehicle = currentVehicle;
                cjai::LogRuntime("CJ AI hid the equipped weapon using GTA's native vehicle weapon handling.");
            }
            if (gPassengerRideTask && gPassengerRidePed == ped)
            {
                gPassengerRideTask = nullptr;
                gPassengerRidePed = nullptr;
                gPassengerRideVehicle = nullptr;
                gPassengerRideDriver = nullptr;
                gPassengerRideRetryFrames = 0;
                cjai::LogRuntime("CJ entered a vehicle after the Grove Street passenger task. Passenger-entry tracking cleared.");
            }
            if (gWanderTask || gGangGroupTask || gGangGroup || gGangGreetingTrackingFrames > 0)
                ClearOurWanderTask(ped, true);
            if (gManualControlEnabled.load(std::memory_order_acquire))
            {
                if (gVehicleDriveTask)
                    ClearNativeVehicleDriveTask(ped);
                RestoreNativePlayerTaskControl();
                return;
            }
            if (StartNativeVehicleDrive(ped, currentVehicle))
                UpdateNativeVehicleAmbientAnimations(ped, currentVehicle);
            return;
        }
        if (gVehicleDriveTask)
            ClearNativeVehicleDriveTask(ped);

        // Restore the saved weapon after GTA finishes the vehicle-exit task.
        // This path also runs in manual-control mode, where native vehicle AI
        // is deliberately not started.
        if (gVehicleWeaponHiddenPed == ped)
        {
            void* weaponTaskManager = TaskManager(PedIntelligence(ped));
            void* weaponTask = weaponTaskManager
                ? CurrentPrimaryTask(weaponTaskManager) : nullptr;
            const int weaponTaskType = weaponTask ? NativeTaskType(weaponTask) : -1;
            void* weaponVehicle = ReadField<void*>(ped, kPedVehicleOffset);
            const bool stillInVehicle = weaponVehicle &&
                IsPedActuallyInVehicle(ped, weaponVehicle);
            const bool exitingVehicle = weaponTaskType == 704 || weaponTaskType == 705 ||
                weaponTaskType == 706 || weaponTaskType == 707 || weaponTaskType == 708 ||
                weaponTaskType == 714 || weaponTaskType == 716 || weaponTaskType == 730 ||
                (weaponTaskType >= 813 && weaponTaskType <= 825) ||
                weaponTaskType == 834;
            if (!stillInVehicle && !exitingVehicle && gReplaceWeaponWhenExitingVehicle)
            {
                gReplaceWeaponWhenExitingVehicle(ped);
                cjai::LogRuntime("Restored CJ's saved weapon after GTA completed the vehicle exit.");
                gVehicleWeaponHiddenPed = nullptr;
                gVehicleWeaponHiddenVehicle = nullptr;
            }
        }

        // GTA owns vehicle entry and death. Drop our task reference while those
        // states are active, then restart wandering after CJ returns on foot.
        if (!IsPlayerEligibleForWander(ped))
        {
            ClearOurWanderTask(ped);
            gWanderStarted = false;
            gWanderSuppressed = false;
            gTaskRetryFrames = 0;
            gVehicleExitRecoveryFrames = 0;
            return;
        }

        // Optional passenger behavior takes priority over ambient wandering,
        // but never replaces a mission, combat, or other GTA-owned primary task.
        if (UpdateNativePassengerRide(ped))
            return;

        // Paired FAM2 greetings and conversations temporarily own CJ's
        // primary task slot. Do not let the general wander controller interpret
        // GTA's native partner task as a displaced wander task or compete with
        // the interaction controller while the event is being processed.
        if (ReadField<uint16_t>(ped, kPedModelIndexOffset) == kFam2ModelId &&
            gGangGreetingTrackingFrames > 0 && gGangGreetingOwner == ped)
        {
            EnableNativePlayerTaskControl();
            return;
        }

        // Do not keep a non-FAM2 player ped attached to a Grove Street group
        // after a skin/model change while CJ AI remains enabled.
        if (gGangGroup && ReadField<uint16_t>(ped, kPedModelIndexOffset) != kFam2ModelId)
        {
            ReleaseGangGroupMembership(ped, true);
            RestoreNativePlayerTaskControl();
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderStarted = false;
            gWanderSuppressed = false;
        }

        // GTA owns the complete vehicle-exit transition. A failed passenger
        // entry can temporarily leave CPed::m_pVehicle and the seat arrays out
        // of sync while GTA is preparing CTaskComplexLeaveCar. Never write the
        // vehicle pointer directly and never abort a LeaveCar task. Its native
        // CreateFirstSubTask requires the original vehicle state to remain valid.
        if (gWanderSuppressed)
        {
            void* retryTaskManager = TaskManager(PedIntelligence(ped));
            void* retryPrimaryTask = retryTaskManager
                ? CurrentPrimaryTask(retryTaskManager) : nullptr;
            const void* trackedVehicle = ReadField<void*>(ped, kPedVehicleOffset);
            const int retryTaskType = retryPrimaryTask
                ? NativeTaskType(retryPrimaryTask) : -1;
            // TASK_SIMPLE_PLAYER_ON_FOOT (0) is GTA's normal default task after
            // a manual exit. It must not be mistaken for an active transition.
            if (retryPrimaryTask && retryTaskType != kTaskSimplePlayerOnFoot)
            {
                if (gWanderBlockDiagnosticFrames == 0U)
                {
                    cjai::LogRuntimef(
                        "CJ AI is safely yielding to GTA's active task during vehicle recovery. task=%p type=%d vehicle_pointer=%p. No task is aborted and no vehicle field is modified.",
                        retryPrimaryTask, retryTaskType, trackedVehicle);
                    gWanderBlockDiagnosticFrames = 120U;
                }
                else
                    --gWanderBlockDiagnosticFrames;
                gWanderStarted = true;
                return;
            }

            if (trackedVehicle)
            {
                // A null primary task means GTA no longer owns an exit task.
                // Do not wait forever for m_pVehicle to clear because failed
                // passenger entry can leave that pointer stale permanently.
                constexpr uint32_t kStaleVehiclePointerGraceFrames = 180U;
                if (++gVehicleExitRecoveryFrames < kStaleVehiclePointerGraceFrames)
                {
                    if (gWanderBlockDiagnosticFrames == 0U)
                    {
                        cjai::LogRuntimef(
                            "CJ AI is waiting for stale vehicle-pointer recovery. No GTA primary task is active. frame=%u/%u vehicle_pointer=%p.",
                            gVehicleExitRecoveryFrames, kStaleVehiclePointerGraceFrames,
                            trackedVehicle);
                        gWanderBlockDiagnosticFrames = 120U;
                    }
                    else
                        --gWanderBlockDiagnosticFrames;
                    gWanderStarted = true;
                    return;
                }

                gIgnoredStaleVehiclePed = ped;
                gIgnoredStaleVehicle = const_cast<void*>(trackedVehicle);
                cjai::LogRuntimef(
                    "CJ AI recovered from a stale vehicle pointer after %u frames with no GTA primary task. The pointer was left untouched. Restarting on-foot AI.",
                    gVehicleExitRecoveryFrames);
            }

            gVehicleOccupancyMismatchLogged = false;
            gVehicleExitRecoveryFrames = 0;
            gWanderSuppressed = false;
            gWanderStarted = false;
            gTaskRetryFrames = 0;
            gWanderBlockDiagnosticFrames = 0;
            RestoreNativePlayerTaskControl();
            cjai::LogRuntime("CJ AI recovery: GTA completed the vehicle-exit transition and cleared the vehicle pointer. Restarting pedestrian AI.");
        }

        // Manual mode leaves the player in full control while keeping the
        // FAM2 social-action and group systems alive. Only our own wander task
        // is removed. Paired GTA greetings and group membership are preserved.
        if (gManualControlEnabled.load(std::memory_order_acquire))
        {
            void* manualTaskManager = TaskManager(PedIntelligence(ped));
            void* manualCurrentTask = manualTaskManager
                ? CurrentPrimaryTask(manualTaskManager) : nullptr;
            if (gGangHangoutTask && gGangHangoutPed == ped)
            {
                if (manualCurrentTask == gGangHangoutTask)
                {
                    RestoreNativePlayerTaskControl();
                    return;
                }
                if (gWanderTask == gGangHangoutTask)
                    gWanderTask = nullptr;
                gGangHangoutTask = nullptr;
                gGangHangoutPed = nullptr;
            }
            if (gGangGreetingTrackingFrames > 0 && gGangGreetingOwner == ped)
            {
                RestoreNativePlayerTaskControl();
                return;
            }
            if (manualTaskManager && gWanderTask && gWanderPed == ped &&
                manualCurrentTask == gWanderTask && gSetTask)
                gSetTask(manualTaskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), false);
            gWanderTask = nullptr;
            gWanderPed = ped;
            gWanderStarted = false;
            gWanderSuppressed = false;
            gTaskRetryFrames = 0;
            RestoreNativePlayerTaskControl();
            return;
        }

        // Movement presets update the existing native gang-wander task. They
        // never touch player input, camera state, or unrelated GTA tasks.
        const int requestedMoveStyle = gPendingGangMoveStyle.exchange(-1, std::memory_order_acq_rel);
        if (requestedMoveStyle >= 0)
        {
            const int moveState = requestedMoveStyle == 1 ? kPedMoveRun : kPedMoveWalk;
            gGangMoveState.store(moveState, std::memory_order_release);
            void* moveTaskManager = TaskManager(PedIntelligence(ped));
            if (gWanderTask && gWanderPed == ped && moveTaskManager &&
                CurrentPrimaryTask(moveTaskManager) == gWanderTask)
            {
                if (!StartNativeWander(ped))
                    gTaskRetryFrames = 30U;
            }
            cjai::LogRuntimef("FAM2 movement preset selected: %s.",
                requestedMoveStyle == 1 ? "RUN" :
                requestedMoveStyle == 2 ? "WANDER" : "WALK");
        }

        // Keep CJ in the selected native Grove Street group for as long as
        // that group and its original leader remain valid. A temporary GTA task
        // may replace the wander task, but that must not eject CJ from membership.
        if (gGangGroup && gWanderPed == ped)
        {
            void* taskManager = TaskManager(PedIntelligence(ped));
            void* currentTask = taskManager ? CurrentPrimaryTask(taskManager) : nullptr;
            const bool stillMember = !gGangGroupExitPending &&
                IsGroupMember(gGangGroup, ped);
            void* currentLeader = ReadField<void*>(gGangGroup, kGroupLeaderOffset);
            const bool groupStillValid = stillMember &&
                currentLeader == gGangGroupLeader &&
                IsValidGroveStreetLeader(currentLeader);

            if (!groupStillValid)
            {
                ReleaseGangGroupMembership(ped, true);
                gWanderTask = nullptr;
                gWanderPed = nullptr;
                gWanderStarted = false;
                gWanderSuppressed = false;
                gTaskRetryFrames = 0;
                cjai::LogRuntime("FAM2 Grove Street group was disbanded or its leader became invalid. CJ is leaving the group.");
            }
            else if (currentTask == gWanderTask && gWanderTask)
            {
                // Membership is social identity only. Keep CJ's own native
                // gang wander task so he does not trail one NPC's footsteps.
                EnableNativePlayerTaskControl();
                return;
            }
            else if (currentTask && NativeTaskType(currentTask) != kTaskSimplePlayerOnFoot)
            {
                // Mission, combat, vehicle, and paired interaction tasks retain
                // priority. Membership is preserved until GTA returns control.
                gWanderStarted = true;
                gWanderSuppressed = true;
                RestoreNativePlayerTaskControl();
                return;
            }
            else
            {
                // GTA returned to its default on-foot task. Recreate independent
                // gang wandering without attaching the rigid BeInGroup wrapper.
                gWanderTask = nullptr;
                gWanderStarted = false;
                gWanderSuppressed = false;
                RestoreNativePlayerTaskControl();
                if (gTaskRetryFrames > 0)
                    --gTaskRetryFrames;
                else if (!StartNativeWander(ped))
                    gTaskRetryFrames = 30U;
                return;
            }
        }

        if (gWanderTask && gWanderPed == ped)
        {
            void* taskManager = TaskManager(PedIntelligence(ped));
            void* currentTask = taskManager ? CurrentPrimaryTask(taskManager) : nullptr;
            if (currentTask == gWanderTask)
            {
                EnableNativePlayerTaskControl();
                return;
            }

            ReleaseGangGroupMembership(ped, true);
            if (gGangHangoutTask == gWanderTask)
            {
                gGangHangoutTask = nullptr;
                gGangHangoutPed = nullptr;
            }
            gWanderTask = nullptr;
            gWanderPed = nullptr;
                if (!currentTask)
            {
                // GTA returned to its default player task, for example after
                // vehicle use. Release our input lock before retrying the task.
                RestoreNativePlayerTaskControl();
                gWanderStarted = false;
                gWanderSuppressed = false;
            }
            else
            {
                // A mission or another native event still owns the primary slot.
                // Respect it instead of repeatedly forcing wandering over it.
                gWanderSuppressed = true;
                gWanderStarted = true;
                RestoreNativePlayerTaskControl();
                if (logger)
                    logger->Info("CJ AI yielded to a native GTA task that took control of the player.");
                cjai::LogRuntime("AI yielded to a higher-priority GTA task and will not override it.");
            }
        }

        if (!gWanderStarted && !gWanderSuppressed)
        {
            void* startTaskManager = TaskManager(PedIntelligence(ped));
            void* blockingTask = startTaskManager
                ? CurrentPrimaryTask(startTaskManager) : nullptr;
            const int blockingTaskType = blockingTask ? NativeTaskType(blockingTask) : -1;
            const bool isDefaultPlayerOnFootTask =
                blockingTask && blockingTaskType == kTaskSimplePlayerOnFoot;
            if (!startTaskManager || (blockingTask != nullptr && !isDefaultPlayerOnFootTask))
            {
                // Never mark a transient GTA task as a permanent suppression.
                // The default player-on-foot task is intentionally replaced by CJ AI.
                if (gWanderBlockDiagnosticFrames == 0U)
                {
                    cjai::LogRuntimef(
                        "CJ AI cannot start pedestrian wandering yet. task_manager=%p blocking_task=%p task_type=%d activation=%u.",
                        startTaskManager, blockingTask,
                        blockingTask ? NativeTaskType(blockingTask) : -1,
                        cjai::GetActivationGeneration());
                    gWanderBlockDiagnosticFrames = 120U;
                }
                else
                    --gWanderBlockDiagnosticFrames;
                gWanderStarted = true;
                gWanderSuppressed = true;
                RestoreNativePlayerTaskControl();
                return;
            }
            gWanderBlockDiagnosticFrames = 0U;
            if (gTaskRetryFrames > 0)
                --gTaskRetryFrames;
            else if (!StartNativeWander(ped))
                gTaskRetryFrames = 90;
        }
    }

    template <typename T>
    void WriteField(void* object, size_t offset, const T& value)
    {
        if (object)
            std::memcpy(static_cast<uint8_t*>(object) + offset, &value, sizeof(T));
    }

    Vec3 PedPosition(void* ped)
    {
        const void* matrix = ReadField<void*>(ped, kPlaceableMatrixOffset);
        if (matrix)
            return ReadField<Vec3>(matrix, kMatrixPositionOffset);
        return ReadField<Vec3>(ped, kPlaceablePositionOffset);
    }

    float DistanceSquared(const Vec3& a, const Vec3& b)
    {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz;
    }

    template <typename Callback>
    bool ForEachPoolPed(Callback&& callback, int* poolSlotsOut = nullptr,
                        int* occupiedSlotsOut = nullptr)
    {
        if (!gPedPoolPointerAddress || !gGetPedByRef)
            return false;

        void* pool = ReadField<void*>(gPedPoolPointerAddress, 0);
        if (!pool)
            return false;

        auto* byteMap = ReadField<uint8_t*>(pool, kPedPoolByteMapOffset);
        const int poolSize = ReadField<int>(pool, kPedPoolSizeOffset);
        if (!byteMap || poolSize <= 0)
            return false;
        if (poolSize > kMaximumPedPoolSlots)
        {
            if (!gPedPoolLimitWarningLogged)
            {
                cjai::LogRuntimef("WARNING: Ped pool size %d exceeds the safe scan limit %d. Gang scanning is paused.", poolSize, kMaximumPedPoolSlots);
                gPedPoolLimitWarningLogged = true;
            }
            return false;
        }

        gPedPoolLimitWarningLogged = false;
        if (poolSlotsOut)
            *poolSlotsOut = poolSize;
        if (occupiedSlotsOut)
            *occupiedSlotsOut = 0;
        for (int slot = 0; slot < poolSize; ++slot)
        {
            const uint8_t flags = byteMap[slot];
            if ((flags & kPoolFlagIsFree) != 0)
                continue;
            if (occupiedSlotsOut)
                ++*occupiedSlotsOut;

            const int pedRef = (slot << 8) | flags;
            void* candidate = gGetPedByRef(pedRef);
            if (!candidate || !gIsPedPointerValid || !gIsPedPointerValid(candidate))
                continue;
            callback(candidate, slot);
        }
        return true;
    }

    template <typename Callback>
    bool ForEachNativeScannedPed(void* ownerPed, Callback&& callback)
    {
        if (!ownerPed || !gIsPedPointerValid)
            return false;
        void* intelligence = PedIntelligence(ownerPed);
        if (!intelligence)
            return false;
        const uint8_t* scanner = static_cast<const uint8_t*>(intelligence) +
            kPedIntelligencePedScannerOffset;
        const uint32_t count = ReadField<uint32_t>(scanner, kEntityScannerCountOffset);
        if (count > static_cast<uint32_t>(kNativeEntityScannerCapacity))
            return false;
        for (uint32_t i = 0; i < count; ++i)
        {
            void* candidate = ReadField<void*>(scanner,
                kEntityScannerEntitiesOffset + static_cast<size_t>(i) * sizeof(void*));
            if (candidate && candidate != ownerPed && gIsPedPointerValid(candidate))
                callback(candidate, static_cast<int>(i));
        }
        return true;
    }

    template <typename Callback>
    bool ForEachNativeScannedVehicle(void* ownerPed, Callback&& callback)
    {
        if (!ownerPed)
            return false;
        void* intelligence = PedIntelligence(ownerPed);
        if (!intelligence)
            return false;
        const uint8_t* scanner = static_cast<const uint8_t*>(intelligence) +
            kPedIntelligenceVehicleScannerOffset;
        const uint32_t count = ReadField<uint32_t>(scanner, kEntityScannerCountOffset);
        if (count > static_cast<uint32_t>(kNativeEntityScannerCapacity))
            return false;
        for (uint32_t i = 0; i < count; ++i)
        {
            void* vehicle = ReadField<void*>(scanner,
                kEntityScannerEntitiesOffset + static_cast<size_t>(i) * sizeof(void*));
            if (vehicle)
                callback(vehicle, static_cast<int>(i));
        }
        return true;
    }

    void RestoreNativeGangAwarenessProfile()
    {
        if (gNativeAwarenessProfile.valid && gNativeAwarenessProfile.ped &&
            gIsPedPointerValid && gIsPedPointerValid(gNativeAwarenessProfile.ped))
        {
            void* intelligence = PedIntelligence(gNativeAwarenessProfile.ped);
            if (intelligence)
            {
                WriteField<float>(intelligence, kPedIntelligenceHearingRangeOffset,
                                  gNativeAwarenessProfile.originalHearingRange);
                WriteField<float>(intelligence, kPedIntelligenceSeeingRangeOffset,
                                  gNativeAwarenessProfile.originalSeeingRange);
                WriteField<uint32_t>(intelligence, kPedIntelligencePedsToScanOffset,
                                     gNativeAwarenessProfile.originalPedsToScan);
                WriteField<float>(intelligence, kPedIntelligenceDecisionRadiusOffset,
                                  gNativeAwarenessProfile.originalDecisionRadius);
            }
        }
        if (gNativeAwarenessProfileLogged)
            cjai::LogRuntime("CJ native awareness profile restored to the player's original GTA settings.");
        gNativeAwarenessProfile = {};
        gNativeAwarenessProfileRefreshFrames = 0;
        gNativeAwarenessProfileLogged = false;
    }

    void UpdateNativeGangAwarenessProfile(void* playerPed)
    {
        if (!playerPed)
            return;
        const bool shouldUseGangProfile =
            cjai::GetState() == cjai::State::Requested &&
            ReadField<uint16_t>(playerPed, kPedModelIndexOffset) == kFam2ModelId &&
            ReadField<float>(playerPed, kPedHealthOffset) > 0.0f;
        if (!shouldUseGangProfile)
        {
            RestoreNativeGangAwarenessProfile();
            return;
        }

        if (gNativeAwarenessProfile.ped != playerPed)
        {
            RestoreNativeGangAwarenessProfile();
            void* intelligence = PedIntelligence(playerPed);
            if (!intelligence)
                return;
            gNativeAwarenessProfile.ped = playerPed;
            gNativeAwarenessProfile.originalHearingRange =
                ReadField<float>(intelligence, kPedIntelligenceHearingRangeOffset);
            gNativeAwarenessProfile.originalSeeingRange =
                ReadField<float>(intelligence, kPedIntelligenceSeeingRangeOffset);
            gNativeAwarenessProfile.originalPedsToScan =
                ReadField<uint32_t>(intelligence, kPedIntelligencePedsToScanOffset);
            gNativeAwarenessProfile.originalDecisionRadius =
                ReadField<float>(intelligence, kPedIntelligenceDecisionRadiusOffset);
            gNativeAwarenessProfile.valid = true;
            gNativeAwarenessProfileRefreshFrames = 0;
        }

        if (!gNativeAwarenessProfile.valid)
            return;
        if (gNativeAwarenessProfileRefreshFrames > 0U)
        {
            --gNativeAwarenessProfileRefreshFrames;
            return;
        }
        gNativeAwarenessProfileRefreshFrames = 300U;

        void* gangIntelligence = nullptr;
        ForEachPoolPed([&](void* candidate, int)
        {
            if (gangIntelligence || candidate == playerPed ||
                ReadField<int>(candidate, kPedTypeOffset) != kPedTypeGroveStreet ||
                ReadField<float>(candidate, kPedHealthOffset) <= 0.0f)
                return;
            void* intelligence = PedIntelligence(candidate);
            if (!intelligence)
                return;
            const float hearing = ReadField<float>(intelligence,
                kPedIntelligenceHearingRangeOffset);
            const float seeing = ReadField<float>(intelligence,
                kPedIntelligenceSeeingRangeOffset);
            if (std::isfinite(hearing) && hearing > 0.0f &&
                std::isfinite(seeing) && seeing > 0.0f)
                gangIntelligence = intelligence;
        });
        if (!gangIntelligence)
            return;

        const float hearing = ReadField<float>(gangIntelligence,
            kPedIntelligenceHearingRangeOffset);
        const float seeing = ReadField<float>(gangIntelligence,
            kPedIntelligenceSeeingRangeOffset);
        const uint32_t pedsToScan = ReadField<uint32_t>(gangIntelligence,
            kPedIntelligencePedsToScanOffset);
        const float decisionRadius = ReadField<float>(gangIntelligence,
            kPedIntelligenceDecisionRadiusOffset);
        if (!std::isfinite(hearing) || hearing <= 0.0f ||
            !std::isfinite(seeing) || seeing <= 0.0f)
            return;

        void* playerIntelligence = PedIntelligence(playerPed);
        if (!playerIntelligence)
            return;
        WriteField<float>(playerIntelligence, kPedIntelligenceHearingRangeOffset, hearing);
        WriteField<float>(playerIntelligence, kPedIntelligenceSeeingRangeOffset, seeing);
        // These decision-maker scan settings are copied only when the live
        // Grove Street profile exposes sane values. Hearing and seeing are
        // the native scanner's essential range controls.
        if (pedsToScan > 0U && pedsToScan <= 64U)
            WriteField<uint32_t>(playerIntelligence, kPedIntelligencePedsToScanOffset, pedsToScan);
        if (std::isfinite(decisionRadius) && decisionRadius > 0.0f)
            WriteField<float>(playerIntelligence, kPedIntelligenceDecisionRadiusOffset, decisionRadius);
        if (!gNativeAwarenessProfileLogged)
        {
            gNativeAwarenessProfileLogged = true;
            cjai::LogRuntimef(
                "CJ native awareness profile matched live Grove Street AI: hearing=%.1f seeing=%.1f peds_to_scan=%u decision_radius=%.1f. GTA's native scanners now use the same perception settings.",
                hearing, seeing, static_cast<unsigned>(pedsToScan), decisionRadius);
        }
    }

    void RestoreGangRecognitionForPed(GangRecognitionSnapshot& snapshot)
    {
        if (!snapshot.ped || !gClearAsAcquaintance || !gSetAsAcquaintance)
            return;

        void* acquaintance = static_cast<uint8_t*>(snapshot.ped) +
            kPedAcquaintanceOffset;
        const uint32_t playerFlag = gGetPedTypeFlag
            ? gGetPedTypeFlag(kPedTypePlayer) : 0U;
        if (!playerFlag)
            return;

        for (int relation = 0; relation < kAcquaintanceTypeCount; ++relation)
            gClearAsAcquaintance(acquaintance, relation, playerFlag);
        for (int relation = 0; relation < kAcquaintanceTypeCount; ++relation)
        {
            if (snapshot.originalPlayerRelations[relation])
                gSetAsAcquaintance(acquaintance, relation, playerFlag);
        }
        snapshot = {};
    }

    void UpdateNativeGangRecognition(void* playerPed)
    {
        if (!playerPed || !gGetPedTypeFlag || !gGetAcquaintances ||
            !gSetAsAcquaintance || !gClearAsAcquaintance)
            return;

        if (++gGangRecognitionScanFrames < kGangRecognitionScanIntervalFrames)
            return;
        gGangRecognitionScanFrames = 0;

        const bool fam2Player =
            ReadField<uint16_t>(playerPed, kPedModelIndexOffset) == kFam2ModelId;
        const uint32_t playerFlag = gGetPedTypeFlag(kPedTypePlayer);
        if (!playerFlag)
        {
            if (!gGangRecognitionLogged)
            {
                gGangRecognitionLogged = true;
                cjai::LogRuntime("WARNING: FAM2 recognition could not resolve GTA's player ped-type flag.");
            }
            return;
        }

        bool seen[kMaximumPedPoolSlots]{};
        int recognizedMembers = 0;
        const bool scanned = ForEachPoolPed([&](void* candidate, int slot)
        {
            if (slot < 0 || slot >= kMaximumPedPoolSlots)
                return;
            seen[slot] = true;
            GangRecognitionSnapshot& snapshot = gGangRecognitionSnapshots[slot];
            if (snapshot.ped && snapshot.ped != candidate)
                snapshot = {};

            const bool groveStreet =
                ReadField<int>(candidate, kPedTypeOffset) == kPedTypeGroveStreet &&
                ReadField<float>(candidate, kPedHealthOffset) > 0.0f;
            if (fam2Player && groveStreet)
            {
                if (!snapshot.ped)
                {
                    snapshot.ped = candidate;
                    const void* acquaintance = static_cast<uint8_t*>(candidate) +
                        kPedAcquaintanceOffset;
                    for (int relation = 0; relation < kAcquaintanceTypeCount; ++relation)
                        snapshot.originalPlayerRelations[relation] =
                            gGetAcquaintances(acquaintance, relation) & playerFlag;
                }

                void* acquaintance = static_cast<uint8_t*>(candidate) +
                    kPedAcquaintanceOffset;
                // Override only this Grove Street ped's relationship to the
                // local player type. Other player types and all rival gangs
                // retain their original relationship masks.
                for (int relation = kAcquaintanceLike;
                     relation < kAcquaintanceTypeCount; ++relation)
                    gClearAsAcquaintance(acquaintance, relation, playerFlag);
                gSetAsAcquaintance(acquaintance, kAcquaintanceRespect, playerFlag);
                ++recognizedMembers;
            }
            else if (snapshot.ped == candidate)
            {
                RestoreGangRecognitionForPed(snapshot);
            }
        });

        if (!scanned)
            return;

        // A missing pool slot means that pedestrian was removed. Drop its
        // snapshot without dereferencing a potentially recycled pointer.
        for (int slot = 0; slot < kMaximumPedPoolSlots; ++slot)
        {
            if (!seen[slot] && gGangRecognitionSnapshots[slot].ped)
                gGangRecognitionSnapshots[slot] = {};
        }

        if (fam2Player && recognizedMembers > 0 && !gGangRecognitionLogged)
        {
            gGangRecognitionLogged = true;
            cjai::LogRuntimef(
                "FAM2 player recognition active: %d Grove Street peds now respect the player without changing PEDTYPE_PLAYER or rival-gang relationships.",
                recognizedMembers);
        }
        else if (!fam2Player && gGangRecognitionLogged)
        {
            gGangRecognitionLogged = false;
            cjai::LogRuntime("FAM2 player recognition restored original Grove Street relationships after the player changed skin.");
        }
    }

    bool UpdateNativePassengerRide(void* ped)
    {
        if (!ped)
            return false;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        void* currentTask = taskManager ? CurrentPrimaryTask(taskManager) : nullptr;
        const bool enabled = gRideWithGroveEnabled.load(std::memory_order_acquire);

        if (!enabled)
        {
            if (gPassengerRideTask && gPassengerRidePed == ped)
            {
                // Never abort GTA's native enter/leave-car transition. Let an
                // already-running passenger task finish, even if the option is
                // switched off mid-entry. The normal completion path clears refs.
                if (currentTask == gPassengerRideTask)
                {
                    EnableNativePlayerTaskControl();
                    return true;
                }
                gPassengerRideTask = nullptr;
                gPassengerRidePed = nullptr;
                gPassengerRideVehicle = nullptr;
                gPassengerRideDriver = nullptr;
                gPassengerRideRetryFrames = 0;
                gWanderStarted = false;
                cjai::LogRuntime("Grove Street passenger preference disabled. GTA-owned vehicle transition was left untouched.");
            }
            return false;
        }

        // Do not schedule another passenger task while GTA is reconciling a
        // vehicle pointer/seat transition or running the native exit task.
        if (gWanderSuppressed)
            return false;
        void* pedVehicle = ReadField<void*>(ped, kPedVehicleOffset);
        if (pedVehicle && !IsPedActuallyInVehicle(ped, pedVehicle))
            return false;

        if (!gTaskNew || !gSetTask || !gPassengerEnterConstructor ||
            !gPassengerEnterVtable || !gVehicleIsDriver)
        {
            if (!gPassengerSymbolsWarningLogged)
            {
                cjai::LogRuntimef("WARNING: Ride with Grove Street is ON but passenger support is unavailable. task_alloc=%s set_task=%s constructor=%s vtable=%s passenger_array=OK vehicle_driver=%s",
                    gTaskNew ? "OK" : "MISSING", gSetTask ? "OK" : "MISSING",
                    gPassengerEnterConstructor ? "OK" : "MISSING",
                    gPassengerEnterVtable ? "OK" : "MISSING",
                    gVehicleIsDriver ? "OK" : "MISSING");
                gPassengerSymbolsWarningLogged = true;
            }
            return false;
        }
        gPassengerSymbolsWarningLogged = false;

        if (gPassengerRideTask && gPassengerRidePed == ped)
        {
            if (currentTask == gPassengerRideTask)
            {
                EnableNativePlayerTaskControl();
                return true;
            }

            // GTA completed or aborted the entry task. Do not retain a stale
            // pointer. Wait briefly before searching again to avoid task spam.
            gPassengerRideTask = nullptr;
            gPassengerRidePed = nullptr;
            gPassengerRideVehicle = nullptr;
            gPassengerRideDriver = nullptr;
            gPassengerRideRetryFrames = kPassengerRideRetryFrames;
            gWanderStarted = false;
        }

        if (gPassengerRideRetryFrames > 0)
        {
            --gPassengerRideRetryFrames;
            return false;
        }

        // Do not interrupt mission tasks, combat, partner conversations, or
        // other native GTA actions. Only replace our own ambient wander/group task.
        if (currentTask && currentTask != gWanderTask && currentTask != gGangGroupTask)
        {
            if (gPassengerRideDiagnosticFrames == 0)
            {
                cjai::LogRuntimef(
                    "Ride with Grove found a usable vehicle but is waiting for CJ's current primary task to finish. task=%p wander=%p group=%p.",
                    currentTask, gWanderTask, gGangGroupTask);
                gPassengerRideDiagnosticFrames = 120;
            }
            else
                --gPassengerRideDiagnosticFrames;
            return false;
        }

        const Vec3 playerPosition = PedPosition(ped);
        float nearestDistanceSquared = kPassengerRideRadiusSquared;
        void* nearestVehicle = nullptr;
        void* nearestDriver = nullptr;
        int nearestPassengerIndex = -1;
        int scannedPeds = 0;
        int groveDrivers = 0;
        int groveDriversInVehicles = 0;
        int confirmedDrivers = 0;
        int nearbyEligibleDrivers = 0;
        int vehiclesWithFreeSeats = 0;
        const bool scanned = ForEachNativeScannedPed(ped, 
            [&](void* candidate, int)
            {
                if (candidate == ped)
                    return;
                ++scannedPeds;
                if (!IsValidGroveStreetDriver(candidate))
                    return;
                ++groveDrivers;

                void* vehicle = ReadField<void*>(candidate, kPedVehicleOffset);
                if (!vehicle)
                    return;
                ++groveDriversInVehicles;
                if (!gVehicleIsDriver(vehicle, candidate))
                    return;
                ++confirmedDrivers;

                const float distanceSquared =
                    DistanceSquared(playerPosition, PedPosition(candidate));
                if (!std::isfinite(distanceSquared) ||
                    distanceSquared >= nearestDistanceSquared)
                    return;
                ++nearbyEligibleDrivers;

                // Only consider cars with an actually empty passenger seat.
                // Skip a closer full car and keep looking for a usable seat.
                int availablePassengerIndex = -1;
                const int passengerSeatCount = GetVehiclePassengerSeatCount(vehicle);
                for (int passengerIndex = 0; passengerIndex < passengerSeatCount; ++passengerIndex)
                {
                    if (GetVehiclePassengerFromLayout(vehicle, passengerIndex) != nullptr)
                        continue;
                    availablePassengerIndex = passengerIndex;
                    break;
                }
                if (availablePassengerIndex < 0)
                    return;
                ++vehiclesWithFreeSeats;

                nearestDistanceSquared = distanceSquared;
                nearestVehicle = vehicle;
                nearestDriver = candidate;
                nearestPassengerIndex = availablePassengerIndex;
            });

        if (!scanned || !nearestVehicle || !nearestDriver)
        {
            // Avoid rescanning CJ's native nearby-ped list every game frame when
            // no Grove Street driver with an available seat is close enough.
            gPassengerRideRetryFrames = 30;
            if (gPassengerRideDiagnosticFrames == 0)
            {
                cjai::LogRuntimef(
                    "Ride with Grove is ON, scan=%s peds=%d grove=%d grove_in_vehicle=%d confirmed_drivers=%d within_radius=%d free_seat_vehicles=%d radius=%.1fm. No passenger target selected.",
                    scanned ? "OK" : "FAILED", scannedPeds, groveDrivers,
                    groveDriversInVehicles, confirmedDrivers, nearbyEligibleDrivers,
                    vehiclesWithFreeSeats, std::sqrt(kPassengerRideRadiusSquared));
                gPassengerRideDiagnosticFrames = 300;
            }
            else
                --gPassengerRideDiagnosticFrames;
            return false;
        }
        gPassengerRideDiagnosticFrames = 0;
        cjai::LogRuntimef(
            "Ride with Grove selected driver=%p vehicle=%p distance=%.1fm free_seat_index=%d.",
            nearestDriver, nearestVehicle, std::sqrt(nearestDistanceSquared),
            nearestPassengerIndex);

        const int targetPassengerIndex = nearestPassengerIndex;
        const int targetDoor = PassengerSeatIndexToCarDoor(targetPassengerIndex);
        if (targetDoor < 0)
        {
            cjai::LogRuntimef("Ride with Grove rejected unsupported passenger seat index=%d.",
                targetPassengerIndex);
            return false;
        }

        const bool currentTaskIsOurGangGroup = currentTask && currentTask == gGangGroupTask;
        if (gWanderTask || gGangGroupTask || gGangGroup || gGangGreetingTrackingFrames > 0)
        {
            if (currentTaskIsOurGangGroup && taskManager && gSetTask)
                gSetTask(taskManager, nullptr, 3, true);
            ClearOurWanderTask(ped, true);
            gWanderStarted = false;
            gWanderSuppressed = false;
        }

        taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager || CurrentPrimaryTask(taskManager) != nullptr)
        {
            cjai::LogRuntimef(
                "Ride with Grove could not start passenger entry because CJ's primary task slot is still occupied. task_manager=%p current_task=%p.",
                taskManager, taskManager ? CurrentPrimaryTask(taskManager) : nullptr);
            gPassengerRideRetryFrames = 30;
            return false;
        }

        void* task = gTaskNew(kPassengerEnterTaskSize);
        if (!task)
        {
            gPassengerRideRetryFrames = kPassengerRideRetryFrames;
            cjai::LogRuntime("WARNING: Could not allocate GTA's native passenger-entry task.");
            return false;
        }

        // The timed native task requires a CAR_DOOR_* target, not a seat index.
        // Pass the exact passenger-side door selected from the vehicle's empty seat.
        gPassengerEnterConstructor(task, nearestVehicle,
                                   static_cast<int32_t>(targetDoor),
                                   static_cast<int32_t>(kPassengerEnterTimeoutMs), true);
        *reinterpret_cast<void**>(task) =
            reinterpret_cast<uint8_t*>(gPassengerEnterVtable) + 16;

        // Publish the exact target before SetTask. GTA can emit native events
        // while installing/starting the task, and the crime hook must already
        // know this is a passenger entry with the original Grove driver intact.
        gPassengerRideTask = task;
        gPassengerRidePed = ped;
        gPassengerRideVehicle = nearestVehicle;
        gPassengerRideDriver = nearestDriver;
        gSetTask(taskManager, task, 3, true);

        if (CurrentPrimaryTask(taskManager) != task)
        {
            gPassengerRideTask = nullptr;
            gPassengerRidePed = nullptr;
            gPassengerRideVehicle = nullptr;
            gPassengerRideDriver = nullptr;
            gPassengerRideRetryFrames = kPassengerRideRetryFrames;
            cjai::LogRuntime("GTA did not accept the native passenger-entry task. CJ will keep normal on-foot AI.");
            return false;
        }
        gWanderStarted = true;
        gWanderSuppressed = false;
        EnableNativePlayerTaskControl();
        cjai::LogRuntimef("CJ is walking to a nearby Grove Street member's vehicle to enter as a passenger. Distance=%.1fm passenger_slot=%d target_door=%d timeout=%dms",
            std::sqrt(nearestDistanceSquared), targetPassengerIndex, targetDoor,
            kPassengerEnterTimeoutMs);
        return true;
    }

    // Conservative situational awareness. Only the already-verified Grove
    // Street ped type is classified as friendly. Other ped types remain
    // unclassified until their GTA model/gang mapping is verified, preventing
    // civilians or mission actors from being mistaken for enemies.
    void UpdateNativeAwareness(void* playerPed)
    {
        constexpr uint32_t kAwarenessScanIntervalFrames = 15;
        constexpr uint32_t kAwarenessLogIntervalFrames = 300;
        if (!playerPed)
            return;
        if (++gAwarenessScanFrames < kAwarenessScanIntervalFrames)
            return;
        gAwarenessScanFrames = 0;

        // Use the exact nearby-ped and nearby-vehicle lists maintained by
        // GTA's own CPedIntelligence scanners. These are the same perception
        // inputs used by ordinary pedestrians and native gang members.
        int nearbyPeds = 0;
        int groveStreetPeds = 0;
        int hostileGangPeds = 0;
        int policePeds = 0;
        int otherPeds = 0;
        int armedPeds = 0;
        int occupiedVehicles = 0;
        int scannedVehicles = 0;
        int validVehicles = 0;
        float nearestPedSquared = 0.0f;
        float nearestVehicleSquared = 0.0f;
        const Vec3 playerPosition = PedPosition(playerPed);

        const bool pedScanValid = ForEachNativeScannedPed(playerPed,
            [&](void* candidate, int)
            {
                if (ReadField<float>(candidate, kPedHealthOffset) <= 0.0f)
                    return;
                const Vec3 position = PedPosition(candidate);
                const float distanceSquared = DistanceSquared(playerPosition, position);
                if (!std::isfinite(distanceSquared))
                    return;
                ++nearbyPeds;
                if (nearbyPeds == 1 || distanceSquared < nearestPedSquared)
                    nearestPedSquared = distanceSquared;

                const int type = ReadField<int>(candidate, kPedTypeOffset);
                if (type == kPedTypeGroveStreet)
                    ++groveStreetPeds;
                else if (IsHostileLosSantosGangType(type))
                    ++hostileGangPeds;
                else if (type == 6)
                    ++policePeds;
                else
                    ++otherPeds;

                void* intelligence = PedIntelligence(candidate);
                void* gunTask = intelligence && gGetTaskUseGun
                    ? gGetTaskUseGun(intelligence) : nullptr;
                if (gunTask)
                    ++armedPeds;

                void* vehicle = ReadField<void*>(candidate, kPedVehicleOffset);
                if (vehicle)
                    ++occupiedVehicles;
            });

        const bool vehicleScanValid = ForEachNativeScannedVehicle(playerPed,
            [&](void* vehicle, int)
            {
                ++scannedVehicles;
                const Vec3 position = PedPosition(vehicle);
                const float distanceSquared = DistanceSquared(playerPosition, position);
                if (!std::isfinite(distanceSquared))
                    return;
                ++validVehicles;
                if (validVehicles == 1 || distanceSquared < nearestVehicleSquared)
                    nearestVehicleSquared = distanceSquared;
            });

        if (!pedScanValid || !vehicleScanValid)
        {
            if (!gAwarenessScannerWarningLogged)
            {
                gAwarenessScannerWarningLogged = true;
                cjai::LogRuntimef(
                    "WARNING: Native awareness scanner unavailable or invalid. ped_scanner=%s vehicle_scanner=%s. Awareness will wait for GTA's scanner data instead of substituting a world-wide pool scan.",
                    pedScanValid ? "OK" : "UNAVAILABLE",
                    vehicleScanValid ? "OK" : "UNAVAILABLE");
            }
            return;
        }
        gAwarenessScannerWarningLogged = false;

        gAwarenessNearbyPedCount = nearbyPeds;
        gAwarenessNearbyGroveStreetCount = groveStreetPeds;
        gAwarenessNearbyUnclassifiedCount = otherPeds;
        gAwarenessOccupiedVehicleCount = occupiedVehicles;
        gAwarenessNearestPedDistance = nearbyPeds > 0
            ? std::sqrt(nearestPedSquared) : 0.0f;
        gAwarenessNearestVehicleDistance = validVehicles > 0
            ? std::sqrt(nearestVehicleSquared) : 0.0f;

        if (++gAwarenessLogFrames >= kAwarenessLogIntervalFrames /
                                      kAwarenessScanIntervalFrames)
        {
            gAwarenessLogFrames = 0;
            cjai::LogRuntimef(
                "CJ native awareness: scanned_peds=%d grove_friendly=%d hostile_gangs=%d police=%d other=%d armed=%d scanned_vehicles=%d occupied_vehicles=%d nearest_ped=%.1f nearest_vehicle=%.1f",
                nearbyPeds, groveStreetPeds, hostileGangPeds, policePeds,
                otherPeds, armedPeds, scannedVehicles, occupiedVehicles,
                gAwarenessNearestPedDistance, gAwarenessNearestVehicleDistance);
        }
    }

    bool StartNativeDefensiveDuck(void* playerPed, void* taskManager)
    {
        if (!gTaskNew || !gSetTaskSecondary || !gGetTaskSecondary ||
            !gDuckTaskConstructor || !gDuckTaskVtable ||
            gGetTaskSecondary(taskManager, kSecondaryDuckSlot))
            return false;
        void* task = gTaskNew(kDuckTaskSize);
        if (!task)
            return false;
        std::memset(task, 0, kDuckTaskSize);
        // GTA's standalone duck task provides a native crouched defensive
        // posture while the primary task moves CJ away from nearby threats.
        gDuckTaskConstructor(task, 0U, kDefensiveDuckDurationMs, -1);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gDuckTaskVtable) + 16;
        gSetTaskSecondary(taskManager, task, kSecondaryDuckSlot);
        const bool started = gGetTaskSecondary(taskManager, kSecondaryDuckSlot) == task;
        if (started)
            cjai::LogRuntime("Defensive AI: native GTA duck task started during retreat.");
        return started;
    }

    bool StartNativeDefensiveRetreat(void* playerPed, void* taskManager,
                                     const Vec3& playerPosition,
                                     const Vec3& hostileCenter)
    {
        if (!gTaskNew || !gSetTask || !gGoToPointConstructor || !gGoToPointVtable)
            return false;
        float dx = playerPosition.x - hostileCenter.x;
        float dy = playerPosition.y - hostileCenter.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (!std::isfinite(length) || length < 0.01f)
            return false;
        dx /= length;
        dy /= length;
        Vec3 retreatPoint{
            playerPosition.x + dx * kDefensiveRetreatDistance,
            playerPosition.y + dy * kDefensiveRetreatDistance,
            playerPosition.z
        };
        void* current = CurrentPrimaryTask(taskManager);
        if (current && current != gWanderTask && current != gGangGroupTask)
            return false;
        void* task = gTaskNew(kGoToPointTaskSize);
        if (!task)
            return false;
        std::memset(task, 0, kGoToPointTaskSize);
        gGoToPointConstructor(task, kPedMoveWalk, retreatPoint, 1.5f, 2.5f, false, false);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gGoToPointVtable) + 16;
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
            return false;
        gDefensiveTask = task;
        gCombatTask = nullptr;
        StartNativeDefensiveDuck(playerPed, taskManager);
        EnableNativePlayerTaskControl();
        cjai::LogRuntime("Defensive AI: hostile gang pressure triggered a native GTA retreat movement task.");
        return true;
    }


    bool IsGamePed(void* ped)
    {
        return ped && (ReadField<uint8_t>(ped, 0x5A) & 7U) == 3U;
    }

    bool HookWeaponFire(void* weapon, void* shooter, void* origin, void* muzzle,
                        void* target, void* targetPosition, void* alternatePosition)
    {
        if (!gOriginalWeaponFire) return false;
        const bool fired = gOriginalWeaponFire(weapon, shooter, origin, muzzle,
                                               target, targetPosition, alternatePosition);
        const int weaponType = weapon ? ReadField<int>(weapon, 0U) : 0;
        if (!fired || weaponType < 22 || weaponType > 38 || !IsGamePed(shooter) || !gFindPlayerPed)
            return fired;
        void* playerPed = gFindPlayerPed(-1);
        if (!playerPed || ReadField<void*>(playerPed, kPedVehicleOffset)) return fired;
        const Vec3 shooterPosition = PedPosition(shooter);
        if (DistanceSquared(PedPosition(playerPed), shooterPosition) > kFearGunshotRadiusSquared)
            return fired;
        if (gFearGunshotFrames > 0U) ++gFearGunshotBurst;
        else gFearGunshotBurst = 1U;
        gFearGunshotFrames = kFearGunshotMemoryFrames;
        gFearGunshotPosition = shooterPosition;
        gFearGunshotPositionValid = true;
        return fired;
    }

    void HookCrimeReport(int crimeType, void* victim, void* committedBy)
    {
        if (!gOriginalCrimeReport)
            return;

        if (gFindPlayerPed)
        {
            void* playerPed = gFindPlayerPed(-1);
            if (playerPed && committedBy == playerPed)
            {
                void* vehicle = ReadField<void*>(playerPed, kPedVehicleOffset);
                const bool isDriver = vehicle && gVehicleIsDriver &&
                    gVehicleIsDriver(vehicle, playerPed);
                const bool passengerEntryActive =
                    gPassengerRideTask && gPassengerRidePed == playerPed;
                const bool trackedGroveDriverStillDriving =
                    passengerEntryActive && gPassengerRideVehicle &&
                    victim == gPassengerRideVehicle && gPassengerRideDriver &&
                    gVehicleIsDriver &&
                    gVehicleIsDriver(gPassengerRideVehicle, gPassengerRideDriver);
                const bool falsePassengerTheftReport =
                    crimeType == 6 && trackedGroveDriverStillDriving &&
                    !isDriver;
                if (falsePassengerTheftReport)
                {
                    cjai::LogRuntimef(
                        "Suppressed false-positive vehicle-theft crime report during native Grove passenger entry. crime_type=%d vehicle=%p Grove_driver=%p CJ_is_driver=NO. No GTA wanted-level crime is registered for this passenger action.",
                        crimeType, gPassengerRideVehicle, gPassengerRideDriver);
                    return;
                }
                cjai::LogRuntimef(
                    "GTA crime report for CJ: crime_type=%d victim=%p vehicle=%p in_vehicle=%s driver=%s passenger_entry_task=%s tracked_vehicle_match=%s.",
                    crimeType, victim, vehicle, vehicle ? "YES" : "NO",
                    isDriver ? "YES" : (vehicle ? "NO" : "N/A"),
                    passengerEntryActive ? "YES" : "NO",
                    vehicle && vehicle == gPassengerRideVehicle ? "YES" : "NO");
            }
        }

        // Always preserve GTA's original crime processing.
        gOriginalCrimeReport(crimeType, victim, committedBy);
    }

    void HookSetWantedLevelNoDrop(void* wanted, uint32_t level)
    {
        if (!gOriginalSetWantedLevelNoDrop)
            return;

        if (level > 0U && gFindPlayerPed)
        {
            void* playerPed = gFindPlayerPed(-1);
            if (playerPed)
            {
                void* vehicle = ReadField<void*>(playerPed, kPedVehicleOffset);
                const bool isDriver = vehicle && gVehicleIsDriver &&
                    gVehicleIsDriver(vehicle, playerPed);
                const bool passengerEntryActive =
                    gPassengerRideTask && gPassengerRidePed == playerPed;
                cjai::LogRuntimef(
                    "GTA wanted-level increase requested: level=%u wanted=%p player_vehicle=%p in_vehicle=%s driver=%s passenger_entry_task=%s tracked_vehicle_match=%s.",
                    level, wanted, vehicle, vehicle ? "YES" : "NO",
                    isDriver ? "YES" : (vehicle ? "NO" : "N/A"),
                    passengerEntryActive ? "YES" : "NO",
                    vehicle && vehicle == gPassengerRideVehicle ? "YES" : "NO");
            }
        }

        // Always preserve GTA's original wanted-level processing.
        gOriginalSetWantedLevelNoDrop(wanted, level);
    }

    bool StartNativeFearAnimation(void* playerPed, void* taskManager,
                                  const char* blockName, const char* animationName,
                                  uint32_t durationFrames)
    {
        if (!playerPed || !taskManager || !blockName || !animationName ||
            !gTaskNew || !gRunAnimConstructor || !gRunAnimVtable ||
            !gSetTask || !gGetFirstAssocGroup || !gGetAnimAssociationByName)
            return false;
        void* current = CurrentPrimaryTask(taskManager);
        if (current && current != gWanderTask && current != gGangGroupTask && current != gFearTask)
            return false;
        const int groupId = gGetFirstAssocGroup(blockName);
        if (groupId < 0) return false;
        void* association = gGetAnimAssociationByName(groupId, animationName);
        if (!association) return false;
        const int animationId = ReadField<int16_t>(association, 0x44);
        if (animationId < 0) return false;
        void* task = gTaskNew(kRunAnimTaskSize);
        if (!task) return false;
        std::memset(task, 0, kRunAnimTaskSize);
        gRunAnimConstructor(task, groupId, animationId, 4.0f, true);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gRunAnimVtable) + 16;
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task) return false;
        gFearTask = task;
        gFearTaskPed = playerPed;
        gFearTaskFrames = durationFrames;
        gWanderTask = nullptr;
        gWanderPed = nullptr;
        gWanderStarted = false;
        gWanderSuppressed = false;
        EnableNativePlayerTaskControl();
        cjai::LogRuntimef("Fear AI: native GTA %s animation started from %s.", animationName, blockName);
        return true;
    }

    void UpdateNativeFear(void* playerPed)
    {
        if (!playerPed || cjai::GetState() != cjai::State::Requested ||
            ReadField<void*>(playerPed, kPedVehicleOffset) ||
            ReadField<float>(playerPed, kPedHealthOffset) <= 0.0f ||
            (gCutsceneRunning && *gCutsceneRunning != 0U))
            return;

        if (gFearReactionCooldown > 0U) --gFearReactionCooldown;
        if (gFearScreamCooldown > 0U) --gFearScreamCooldown;
        if (gFearGunshotFrames > 0U) --gFearGunshotFrames;
        if (gFearGunshotFrames == 0U) gFearGunshotBurst = 0U;

        void* taskManager = TaskManager(PedIntelligence(playerPed));
        if (!taskManager) return;
        if (HasAnyAvailableWeapon(playerPed))
        {
            if (gFearTask && gFearTaskPed == playerPed &&
                CurrentPrimaryTask(taskManager) == gFearTask && gSetTask)
                gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), true);
            gFearTask = nullptr;
            gFearTaskPed = nullptr;
            gFearTaskFrames = 0U;
            return;
        }
        if (gFearTask && gFearTaskPed == playerPed)
        {
            if (CurrentPrimaryTask(taskManager) == gFearTask && gFearTaskFrames > 0U)
            {
                --gFearTaskFrames;
                EnableNativePlayerTaskControl();
                return;
            }
            if (CurrentPrimaryTask(taskManager) == gFearTask && gSetTask)
                gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), true);
            gFearTask = nullptr;
            gFearTaskPed = nullptr;
            gFearTaskFrames = 0U;
            gWanderStarted = false;
            gWanderSuppressed = false;
        }

        const Vec3 playerPosition = PedPosition(playerPed);
        bool aimedAtCJ = false;
        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (!candidate || candidate == playerPed ||
                ReadField<float>(candidate, kPedHealthOffset) <= 0.0f || !gGetTaskUseGun)
                return;
            const Vec3 position = PedPosition(candidate);
            const float distanceSquared = DistanceSquared(playerPosition, position);
            if (!std::isfinite(distanceSquared) || distanceSquared > 900.0f) return;
            void* intelligence = PedIntelligence(candidate);
            void* useGunTask = intelligence ? gGetTaskUseGun(intelligence) : nullptr;
            if (useGunTask && ReadField<void*>(useGunTask, kGunTaskTargetOffset) == playerPed)
                aimedAtCJ = true;
        });

        const bool recentGunfire = gFearGunshotFrames > 0U && gFearGunshotPositionValid &&
            DistanceSquared(playerPosition, gFearGunshotPosition) <= kFearGunshotRadiusSquared;
        if (!aimedAtCJ && !recentGunfire) return;
        if (gFearReactionCooldown > 0U) return;

        if (gFearScreamCooldown == 0U && gPedSay)
        {
            // Ambient speech context 347 is documented as GTA's cower vocal set.
            gPedSay(playerPed, kSpeechContextCower, 0U, 0.85f, 1U, 1U, 0U);
            gFearScreamCooldown = kFearScreamCooldownFrames;
        }

        if (aimedAtCJ)
        {
            if (StartNativeFearAnimation(playerPed, taskManager, "SHOP", "SHP_HandsUp_Scr",
                                         kFearHandsUpDurationFrames))
            {
                gFearReactionCooldown = kFearReactionCooldownFrames;
                cjai::LogRuntime("Fear AI: nearby pedestrian aiming at unarmed CJ triggered the original hands-up surrender animation.");
            }
            return;
        }

        const float gunshotDistanceSquared = DistanceSquared(playerPosition, gFearGunshotPosition);
        const bool overwhelmed = gFearGunshotBurst >= 3U ||
            gunshotDistanceSquared <= kFearCloseGunshotRadiusSquared;
        if (overwhelmed)
        {
            if (StartNativeDefensiveRetreat(playerPed, taskManager, playerPosition, gFearGunshotPosition))
            {
                gFearReactionCooldown = kFearReactionCooldownFrames;
                cjai::LogRuntime("Fear AI: close or repeated gunfire made unarmed CJ flee using native GTA duck cover.");
            }
        }
        else if (StartNativeFearAnimation(playerPed, taskManager, "ped", "cower",
                                          kFearCowerDurationFrames))
        {
            gFearReactionCooldown = kFearReactionCooldownFrames;
            cjai::LogRuntime("Fear AI: nearby gunfire triggered GTA's original cower animation.");
        }
    }

    bool StartNativeCombatTask(void* targetPed, void* taskManager)
    {
        if (!targetPed || !gTaskNew || !gSetTask ||
            !gKillPedTaskConstructor || !gKillPedTaskVtable)
            return false;
        void* current = CurrentPrimaryTask(taskManager);
        if (current && current != gWanderTask && current != gGangGroupTask)
            return false;
        void* task = gTaskNew(kKillPedTaskSize);
        if (!task)
            return false;
        std::memset(task, 0, kKillPedTaskSize);
        // GTA's native task selects melee or the currently equipped weapon
        // and owns the original aiming and firing subtasks.
        gKillPedTaskConstructor(task, targetPed, -1, 0U, 0U, 0U,
                                kKillPedCompetenceAverage);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gKillPedTaskVtable) + 16;
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
            return false;
        gCombatTask = task;
        gDefensiveTask = nullptr;
        EnableNativePlayerTaskControl();
        cjai::LogRuntime("Combat AI: native GTA kill-ped task assigned against a verified hostile Los Santos gang member.");
        return true;
    }

    void UpdateNativeRecognitionTerritoryCombat(void* playerPed)
    {
        if (!playerPed || cjai::GetState() != cjai::State::Requested ||
            ReadField<uint16_t>(playerPed, kPedModelIndexOffset) != kFam2ModelId ||
            ReadField<void*>(playerPed, kPedVehicleOffset) ||
            (gCutsceneRunning && *gCutsceneRunning != 0U) ||
            gGangGreetingTrackingFrames > 0)
            return;

        if (gTacticalCooldownFrames > 0)
            --gTacticalCooldownFrames;
        if (++gTacticalScanFrames < kTacticalScanIntervalFrames)
            return;
        gTacticalScanFrames = 0;

        const Vec3 playerPosition = PedPosition(playerPed);
        if (!std::isfinite(playerPosition.x) || !std::isfinite(playerPosition.y) ||
            !std::isfinite(playerPosition.z))
            return;

        int groveCount = 0;
        int ballasCount = 0;
        int vagosCount = 0;
        int aztecasCount = 0;
        int otherGangCount = 0;
        int closeHostileCount = 0;
        float nearestHostileDistanceSquared = kTacticalScanRadiusSquared;
        Vec3 hostileCenter{};
        void* nearestHostile = nullptr;
        void* nearestGroupThreat = nullptr;
        float nearestGroupThreatDistanceSquared = 900.0f;
        int threatenedGroupMembers = 0;
        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (candidate == playerPed ||
                ReadField<float>(candidate, kPedHealthOffset) <= 0.0f ||
                ReadField<uint8_t>(candidate, kPedCreatedByOffset) != kPedCreatedByGame ||
                ReadField<void*>(candidate, kPedVehicleOffset))
                return;
            const int type = ReadField<int>(candidate, kPedTypeOffset);
            if (type < kPedTypeGangFirst || type > kPedTypeGangLast)
                return;
            const Vec3 position = PedPosition(candidate);
            const float distanceSquared = DistanceSquared(playerPosition, position);
            if (!std::isfinite(distanceSquared) ||
                distanceSquared > kTacticalScanRadiusSquared)
                return;
            if (type == kPedTypeGroveStreet)
                ++groveCount;
            else if (type == kPedTypeBallas)
                ++ballasCount;
            else if (type == kPedTypeVagos)
                ++vagosCount;
            else if (type == kPedTypeAztecas)
                ++aztecasCount;
            else
                ++otherGangCount;

            if (!IsHostileLosSantosGangType(type))
                return;
            if (distanceSquared <= kDefensiveThreatDistanceSquared)
            {
                ++closeHostileCount;
                hostileCenter.x += position.x;
                hostileCenter.y += position.y;
                hostileCenter.z += position.z;
            }
            if (distanceSquared < nearestHostileDistanceSquared)
            {
                nearestHostileDistanceSquared = distanceSquared;
                nearestHostile = candidate;
            }
            // Protect CJ's nearby Grove Street group as well. A rival within
            // 12 units of a living ambient group member is a valid defensive
            // response target when that rival is still within 30 units of CJ.
            if (gGangGroup && distanceSquared <= nearestGroupThreatDistanceSquared)
            {
                void* membership = GroupMembership(gGangGroup);
                bool threatensMember = false;
                for (int memberIndex = 0; membership &&
                     memberIndex < kMaximumGroupMembers; ++memberIndex)
                {
                    void* member = ReadField<void*>(membership,
                        sizeof(void*) + static_cast<size_t>(memberIndex) * sizeof(void*));
                    if (!member || member == playerPed || !IsEligibleGroveStreetPed(member))
                        continue;
                    if (DistanceSquared(position, PedPosition(member)) <=
                        kDefensiveThreatDistanceSquared)
                    {
                        threatensMember = true;
                        break;
                    }
                }
                if (threatensMember)
                {
                    ++threatenedGroupMembers;
                    nearestGroupThreatDistanceSquared = distanceSquared;
                    nearestGroupThreat = candidate;
                }
            }
        });

        // Detect an actual Grove Street gun engagement rather than treating
        // simple proximity as a fight. Ambient Grove peds can be RANDOM-created,
        // so classify them by their live gang type and current gun-task target.
        void* nearbyGrovePeds[64]{};
        int nearbyGrovePedCount = 0;
        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (candidate == playerPed ||
                ReadField<float>(candidate, kPedHealthOffset) <= 0.0f ||
                ReadField<int>(candidate, kPedTypeOffset) != kPedTypeGroveStreet ||
                ReadField<void*>(candidate, kPedVehicleOffset))
                return;
            if (nearbyGrovePedCount < 64)
                nearbyGrovePeds[nearbyGrovePedCount++] = candidate;
        });

        void* alliedBallasTarget = nullptr;
        float alliedBallasDistanceSquared = kTacticalScanRadiusSquared;
        if (gGetTaskUseGun && nearbyGrovePedCount > 0)
        {
            ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
            {
                if (ReadField<float>(candidate, kPedHealthOffset) <= 0.0f ||
                    ReadField<int>(candidate, kPedTypeOffset) != kPedTypeBallas ||
                    ReadField<void*>(candidate, kPedVehicleOffset))
                    return;
                const float playerDistanceSquared =
                    DistanceSquared(playerPosition, PedPosition(candidate));
                if (!std::isfinite(playerDistanceSquared) ||
                    playerDistanceSquared >= alliedBallasDistanceSquared)
                    return;

                for (int i = 0; i < nearbyGrovePedCount; ++i)
                {
                    void* grovePed = nearbyGrovePeds[i];
                    if (DistanceSquared(PedPosition(grovePed), PedPosition(candidate)) >
                        kDefensiveThreatDistanceSquared)
                        continue;
                    void* intelligence = PedIntelligence(grovePed);
                    void* useGunTask = intelligence ? gGetTaskUseGun(intelligence) : nullptr;
                    if (useGunTask &&
                        ReadField<void*>(useGunTask, kGunTaskTargetOffset) == candidate)
                    {
                        alliedBallasTarget = candidate;
                        alliedBallasDistanceSquared = playerDistanceSquared;
                        break;
                    }
                }
            });
        }

        const int hostileCount = ballasCount + vagosCount + aztecasCount;
        gNearbyBallasCount = ballasCount;
        gNearbyVagosCount = vagosCount;
        gNearbyAztecasCount = aztecasCount;
        gNearbyOtherGangCount = otherGangCount;
        gNearbyHostileGangCount = hostileCount;
        // Prefer GTA's actual navigation-zone gang-strength table. Its first
        // ten bytes are the native gang influence values. Fall back to nearby
        // gang presence only if this optional 2.11.311 symbol is unavailable.
        bool hasNativeTerritoryData = false;
        uint8_t zoneBallas = 0;
        uint8_t zoneGrove = 0;
        uint8_t zoneVagos = 0;
        uint8_t zoneAztecas = 0;
        if (gGetZoneInfo)
        {
            void* zoneInfo = gGetZoneInfo(&playerPosition, nullptr);
            if (zoneInfo)
            {
                zoneBallas = ReadField<uint8_t>(zoneInfo, 0);
                zoneGrove = ReadField<uint8_t>(zoneInfo, 1);
                zoneVagos = ReadField<uint8_t>(zoneInfo, 2);
                zoneAztecas = ReadField<uint8_t>(zoneInfo, 7);
                hasNativeTerritoryData = true;
            }
        }
        if (hasNativeTerritoryData &&
            (zoneBallas || zoneGrove || zoneVagos || zoneAztecas))
        {
            const unsigned rivalInfluence = static_cast<unsigned>(zoneBallas) +
                static_cast<unsigned>(zoneVagos) + static_cast<unsigned>(zoneAztecas);
            gHomeTerritoryPresence = zoneGrove > 0 && zoneGrove >= rivalInfluence;
            gHostileTerritoryPresence = rivalInfluence > zoneGrove;
        }
        else
        {
            gHomeTerritoryPresence = groveCount > 0 && groveCount >= hostileCount;
            gHostileTerritoryPresence = hostileCount > groveCount && hostileCount > 0;
        }

        if (++gTacticalLogFrames >= kTacticalLogIntervalFrames /
                                       kTacticalScanIntervalFrames)
        {
            gTacticalLogFrames = 0;
            const char* territory = gHostileTerritoryPresence ? "hostile_presence" :
                (gHomeTerritoryPresence ? "grove_presence" : "contested_or_neutral");
            cjai::LogRuntimef(
                "CJ recognition: grove=%d ballas=%d vagos=%d aztecas=%d other_gangs=%d territory=%s source=%s zone_strengths=%u/%u/%u/%u.",
                groveCount, ballasCount, vagosCount, aztecasCount, otherGangCount,
                territory, hasNativeTerritoryData ? "GTA_zone" : "local_presence",
                static_cast<unsigned>(zoneBallas), static_cast<unsigned>(zoneGrove),
                static_cast<unsigned>(zoneVagos), static_cast<unsigned>(zoneAztecas));
        }

        if (!nearestHostile || gTacticalCooldownFrames > 0)
            return;
        void* taskManager = TaskManager(PedIntelligence(playerPed));
        if (!taskManager)
            return;
        void* activePrimary = CurrentPrimaryTask(taskManager);
        if (activePrimary && activePrimary != gWanderTask &&
            activePrimary != gGangGroupTask)
            return;

        const float playerHealth = ReadField<float>(playerPed, kPedHealthOffset);
        const int retreatThreatCount = gHostileTerritoryPresence ? 2 : 3;
        const bool overwhelmed = closeHostileCount >= retreatThreatCount ||
            (playerHealth > 0.0f && playerHealth <= kLowHealthRetreatThreshold &&
             closeHostileCount >= 1);
        if (overwhelmed && hostileCount > 0)
        {
            hostileCenter.x /= static_cast<float>(closeHostileCount);
            hostileCenter.y /= static_cast<float>(closeHostileCount);
            hostileCenter.z /= static_cast<float>(closeHostileCount);
            if (StartNativeDefensiveRetreat(playerPed, taskManager,
                                            playerPosition, hostileCenter))
            {
                gTacticalCooldownFrames = kTacticalRetryFrames;
                return;
            }
        }

        const float engageDistanceSquared = gHomeTerritoryPresence
            ? 110.25f : (gHostileTerritoryPresence ? 25.0f : kCombatEngageDistanceSquared);
        const float groupEngageDistanceSquared = gHomeTerritoryPresence
            ? 256.0f : (gHostileTerritoryPresence ? 100.0f :
                        kCombatGroupEngageDistanceSquared);
        const bool groveAllyEngagingBallas = alliedBallasTarget != nullptr;
        const bool personalThreat = groveAllyEngagingBallas ||
            nearestHostileDistanceSquared <= engageDistanceSquared ||
            (hostileCount >= 2 &&
             nearestHostileDistanceSquared <= groupEngageDistanceSquared);
        const bool groupProtectionThreat = nearestGroupThreat && threatenedGroupMembers > 0;
        if (groupProtectionThreat || personalThreat)
        {
            void* target = groupProtectionThreat ? nearestGroupThreat :
                (groveAllyEngagingBallas ? alliedBallasTarget : nearestHostile);
            if (StartNativeCombatTask(target, taskManager))
            {
                gTacticalCooldownFrames = kTacticalRetryFrames;
                if (groupProtectionThreat)
                    cjai::LogRuntime("Defensive AI: CJ is protecting a nearby Grove Street group member from a close rival.");
                else if (groveAllyEngagingBallas)
                    cjai::LogRuntime("Combat AI: CJ is assisting a nearby Grove Street member actively targeting a Ballas.");
            }
        }
    }

    int GroupDefaultTaskAllocatorType(void* group)
    {
        if (!group)
            return -1;
        void* allocator = ReadField<void*>(group, kGroupDefaultAllocatorOffset);
        void* vtable = ReadField<void*>(allocator, 0);
        if (!vtable)
            return -1;
        const GroupAllocatorGetTypeFn getType =
            ReadField<GroupAllocatorGetTypeFn>(vtable, sizeof(void*));
        return getType ? getType(allocator) : -1;
    }

    int CountGroupMembers(void* group, int* emptySlotsOut = nullptr,
                          int* groveStreetMembersOut = nullptr)
    {
        if (emptySlotsOut)
            *emptySlotsOut = 0;
        if (groveStreetMembersOut)
            *groveStreetMembersOut = 0;
        void* membership = GroupMembership(group);
        if (!membership)
            return 0;

        int members = 0;
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            void* member = ReadField<void*>(
                membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
            if (!member)
            {
                if (emptySlotsOut)
                    ++*emptySlotsOut;
                continue;
            }
            ++members;
            if (groveStreetMembersOut && gIsPedPointerValid &&
                gIsPedPointerValid(member) &&
                ReadField<int>(member, kPedTypeOffset) == kPedTypeGroveStreet &&
                ReadField<uint8_t>(member, kPedCreatedByOffset) == kPedCreatedByGame &&
                ReadField<float>(member, kPedHealthOffset) > 0.0f)
                ++*groveStreetMembersOut;
        }
        return members;
    }

    bool FindNearbyNativeGangGroup(void* playerPed, void** groupOut,
                                   void** leaderOut)
    {
        if (groupOut)
            *groupOut = nullptr;
        if (leaderOut)
            *leaderOut = nullptr;
        if (!playerPed || !groupOut || !leaderOut || !gGetPedsGroup ||
            !gGetGroupId || !gAddGroupFollower || !gOriginalGroupProcess)
            return false;

        // CJ remains the leader of GTA's player mission group (group 0).
        // AddFollower does not remove a ped from another membership. The
        // ambient group therefore receives CJ as a follower while the player
        // mission group remains intact and continues to own player commands.
        const Vec3 playerPosition = PedPosition(playerPed);
        if (!std::isfinite(playerPosition.x) || !std::isfinite(playerPosition.y) ||
            !std::isfinite(playerPosition.z))
            return false;

        constexpr float kNativeGangGroupJoinRadiusSquared = 400.0f;
        float closestDistanceSquared = kNativeGangGroupJoinRadiusSquared;
        void* selectedGroup = nullptr;
        void* selectedLeader = nullptr;
        int nearbyGrovePeds = 0;
        int groupedGrovePeds = 0;
        int randomGroups = 0;
        int validLeaders = 0;
        int eligibleGroups = 0;

        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (candidate == playerPed || !IsEligibleGroveStreetPed(candidate))
                return;

            const Vec3 candidatePosition = PedPosition(candidate);
            if (!std::isfinite(candidatePosition.x) ||
                !std::isfinite(candidatePosition.y) ||
                !std::isfinite(candidatePosition.z))
                return;
            const float distanceSquared = DistanceSquared(playerPosition, candidatePosition);
            if (distanceSquared > kNativeGangGroupJoinRadiusSquared)
                return;
            ++nearbyGrovePeds;

            void* group = gGetPedsGroup(candidate);
            if (!group || gGetGroupId(group) <= 0)
                return;
            ++groupedGrovePeds;
            if (ReadField<int8_t>(group, kGroupCreatedByOffset) != kRandomGroup ||
                GroupDefaultTaskAllocatorType(group) != kRandomGroupTaskAllocator)
                return;
            ++randomGroups;

            void* leader = ReadField<void*>(group, kGroupLeaderOffset);
            if (!IsValidGroveStreetLeader(leader) || leader == playerPed)
                return;
            ++validLeaders;

            int emptySlots = 0;
            int groveStreetMembers = 0;
            const int memberCount = CountGroupMembers(
                group, &emptySlots, &groveStreetMembers);
            // A valid Grove Street-led random group can start with only its
            // leader. Do not require a second Grove member before CJ can join.
            if (memberCount < 1 || emptySlots < 1 || groveStreetMembers < 1 ||
                IsGroupMember(group, playerPed))
                return;
            ++eligibleGroups;
            if (distanceSquared >= closestDistanceSquared)
                return;

            closestDistanceSquared = distanceSquared;
            selectedGroup = group;
            selectedLeader = leader;
        });

        if (!selectedGroup || !selectedLeader)
        {
            if ((gGangScanDiagnosticCount++ % 5U) == 0U)
                cjai::LogRuntimef(
                    "FAM2 group-join scan: nearby_grove=%d grouped=%d random_allocator_groups=%d valid_leaders=%d eligible_groups=%d radius=20.",
                    nearbyGrovePeds, groupedGrovePeds, randomGroups,
                    validLeaders, eligibleGroups);
            return false;
        }
        cjai::LogRuntimef(
            "FAM2 group-join candidate found: group_id=%d distance_squared=%.1f members=%d.",
            gGetGroupId(selectedGroup), closestDistanceSquared,
            CountGroupMembers(selectedGroup));
        *groupOut = selectedGroup;
        *leaderOut = selectedLeader;
        return true;
    }

    int CountNearbyGroveStreetPeds(void* scannerPed, const Vec3& center,
                                   float maximumDistanceSquared)
    {
        if (!scannerPed || !gIsPedPointerValid)
            return 0;

        int count = 0;
        ForEachNativeScannedPed(scannerPed, [&](void* candidate, int)
        {
            if (candidate == scannerPed || !IsEligibleGroveStreetPed(candidate))
                return;
            const Vec3 position = PedPosition(candidate);
            if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                !std::isfinite(position.z))
                return;
            if (DistanceSquared(center, position) <= maximumDistanceSquared)
                ++count;
        });
        return count;
    }

    void* FindNearbyGroveStreetPed(void* ped)
    {
        if (!ped || !gIsPedPointerValid || !gFindTaskByType)
            return nullptr;

        const Vec3 playerPosition = PedPosition(ped);
        if (!std::isfinite(playerPosition.x) || !std::isfinite(playerPosition.y) ||
            !std::isfinite(playerPosition.z))
            return nullptr;

        cjai::GangInteractionCandidate candidates[kMaximumPedPoolSlots]{};
        size_t candidateCount = 0;
        int nativeScannedPeds = 0;
        int validPeds = 0;
        int groveStreetPeds = 0;
        int gameCreatedGrovePeds = 0;
        int inRangeGrovePeds = 0;
        int busyGrovePeds = 0;
        float nearestAvailableGroveDistanceSquared = -1.0f;

        const bool scannerAvailable = ForEachNativeScannedPed(ped, [&](void* candidate, int)
        {
            if (candidate == ped)
                return;
            ++validPeds;
            ++nativeScannedPeds;

            const int pedType = ReadField<int>(candidate, kPedTypeOffset);
            const int createdBy = ReadField<uint8_t>(candidate, kPedCreatedByOffset);
            const float health = ReadField<float>(candidate, kPedHealthOffset);
            const bool inVehicle = ReadField<void*>(candidate, kPedVehicleOffset) != nullptr;
            const Vec3 candidatePosition = PedPosition(candidate);
            if (!std::isfinite(candidatePosition.x) ||
                !std::isfinite(candidatePosition.y) ||
                !std::isfinite(candidatePosition.z))
                return;

            const float distanceSquared = DistanceSquared(playerPosition, candidatePosition);
            if (pedType == kPedTypeGroveStreet)
            {
                ++groveStreetPeds;
                if (createdBy == kPedCreatedByGame)
                    ++gameCreatedGrovePeds;
                if (createdBy == kPedCreatedByGame && health > 0.0f && !inVehicle)
                {
                    if (nearestAvailableGroveDistanceSquared < 0.0f ||
                        distanceSquared < nearestAvailableGroveDistanceSquared)
                        nearestAvailableGroveDistanceSquared = distanceSquared;
                    if (distanceSquared >= kGangGreetingMinimumDistanceSquared &&
                        distanceSquared <= kGangGreetingMaximumDistanceSquared)
                        ++inRangeGrovePeds;
                }
            }

            void* candidateTaskManager = TaskManager(PedIntelligence(candidate));
            if (!candidateTaskManager)
                return;
            if (gFindTaskByType(candidateTaskManager, kPartnerGreetingTempPriority,
                                kTaskComplexPartnerGreet) ||
                gFindTaskByType(candidateTaskManager, kPartnerGreetingNonTempPriority,
                                kTaskComplexPartnerGreet) ||
                gFindTaskByType(candidateTaskManager, kPartnerGreetingTempPriority,
                                kTaskComplexPartnerChat) ||
                gFindTaskByType(candidateTaskManager, kPartnerGreetingNonTempPriority,
                                kTaskComplexPartnerChat))
            {
                if (pedType == kPedTypeGroveStreet)
                    ++busyGrovePeds;
                return;
            }

            if (candidateCount < kMaximumPedPoolSlots)
            {
                candidates[candidateCount++] = {
                    reinterpret_cast<uintptr_t>(candidate),
                    pedType,
                    createdBy,
                    health,
                    inVehicle,
                    distanceSquared
                };
            }
        });

        if (!scannerAvailable)
            return nullptr;

        const int selected = cjai::FindClosestGangInteractionCandidate(
            candidates,
            candidateCount,
            reinterpret_cast<uintptr_t>(ped),
            kPedTypeGroveStreet,
            kPedCreatedByGame,
            kGangGreetingMinimumDistanceSquared,
            kGangGreetingMaximumDistanceSquared);

        ++gGangScanDiagnosticCount;
        if (gGangScanDiagnosticCount % 5U == 0U)
        {
            cjai::LogRuntimef(
                "FAM2 native awareness interaction scan: scanner_peds=%d valid=%d grove=%d game_created_grove=%d in_range=%d busy_grove=%d eligible=%d nearest_grove_dist2=%.1f selected=%s",
                nativeScannedPeds, validPeds, groveStreetPeds, gameCreatedGrovePeds,
                inRangeGrovePeds, busyGrovePeds, static_cast<int>(candidateCount),
                nearestAvailableGroveDistanceSquared,
                selected >= 0 ? "yes" : "no");
        }

        if (selected < 0)
            return nullptr;

        return reinterpret_cast<void*>(candidates[selected].ped);
    }

    void* AddPartnerTaskEvent(void* recipientPed, void* partnerPed,
                              int partnerType, bool interactionLeader,
                              float meetDistance = 0.0f)
    {
        if (!recipientPed || !partnerPed || !gEventConstructor ||
            !gPartnerEventDestructor || !gPartnerEventVtable ||
            !gEventGroupAdd || !gRegisterReference)
            return nullptr;

        void* intelligence = PedIntelligence(recipientPed);
        if (!intelligence)
            return nullptr;

        void* eventGroup = static_cast<uint8_t*>(intelligence) +
                           kPedIntelligenceEventGroupOffset;
        PartnerTaskEventStorage event{};
        gEventConstructor(event.bytes);

        *reinterpret_cast<void**>(event.bytes) =
            static_cast<uint8_t*>(gPartnerEventVtable) + 16;
        WriteField<int>(event.bytes, kPartnerEventTypeOffset, partnerType);
        WriteField<void*>(event.bytes, kPartnerEventPedOffset, partnerPed);
        WriteField<uint8_t>(event.bytes, kPartnerEventIsLeaderOffset,
                            interactionLeader ? 1U : 0U);
        WriteField<float>(event.bytes, kPartnerEventMeetDistanceOffset, meetDistance);

        // Match CEventCreatePartnerTask's native REGREF behavior. Add() clones
        // this stack event, and the clone registers its own partner reference.
        gRegisterReference(
            partnerPed,
            reinterpret_cast<void**>(event.bytes + kPartnerEventPedOffset));

        void* addedEvent = gEventGroupAdd(eventGroup, event.bytes, false);
        gPartnerEventDestructor(event.bytes);
        return addedEvent;
    }

    bool StartNativeGangGreeting(void* playerPed, void* gangPed)
    {
        if (!gEventGroupRemove || !playerPed || !gangPed)
            return false;

        const int greetingType = gNextGangGreetingType;
        ++gNextGangGreetingType;
        if (gNextGangGreetingType > kPartnerGreetTypeF)
            gNextGangGreetingType = kPartnerGreetTypeA;

        // Only ambient game-created peds are selected, never mission peds.
        // This flag coordinates the paired animation. It is not a gang-leader
        // role and does not change either pedestrian's group membership.
        void* gangEvent = AddPartnerTaskEvent(
            gangPed, playerPed, greetingType, true);
        if (!gangEvent)
        {
            cjai::LogRuntime("FAM2 greeting dispatch failed: Grove Street recipient rejected the partner event.");
            return false;
        }

        void* playerEvent = AddPartnerTaskEvent(
            playerPed, gangPed, greetingType, false);
        if (!playerEvent)
        {
            void* gangIntelligence = PedIntelligence(gangPed);
            if (gangIntelligence)
            {
                void* gangEventGroup = static_cast<uint8_t*>(gangIntelligence) +
                                       kPedIntelligenceEventGroupOffset;
                gEventGroupRemove(gangEventGroup, gangEvent);
            }
            cjai::LogRuntime("FAM2 greeting dispatch failed: CJ recipient rejected the partner event.");
            return false;
        }

        ReleaseGangGreetingTracking();
        gGangInteractionTaskType = kTaskComplexPartnerGreet;
        gGangGreetingOwner = playerPed;
        gGangGreetingPartner = gangPed;
        gGangGreetingOwnerEvent = playerEvent;
        gGangGreetingPartnerEvent = gangEvent;
        // Register these long-lived pointers so GTA nulls them if either
        // pedestrian is destroyed or recycled before the interaction expires.
        gRegisterReference(playerPed,
                           reinterpret_cast<void**>(&gGangGreetingOwner));
        gRegisterReference(gangPed,
                           reinterpret_cast<void**>(&gGangGreetingPartner));
        gGangGreetingTrackingFrames = kGangGreetingTrackingFrames;
        gGangInteractionMinimumFrames = kGangGreetingMinimumFrames;

        cjai::LogRuntimef(
            "FAM2 paired native greeting queued with nearby ambient Grove Street ped. Greeting type=%d.",
            greetingType);
        if (logger)
            logger->Info("FAM2 started a native paired greeting with a nearby Grove Street member.");
        return true;
    }

    void SeedGangAmbientRandom(void* ped)
    {
        if (gGangAmbientRandomSeeded || !ped)
            return;
        const uint64_t address = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(ped));
        const Vec3 position = PedPosition(ped);
        uint32_t xBits = 0;
        uint32_t yBits = 0;
        uint32_t zBits = 0;
        std::memcpy(&xBits, &position.x, sizeof(xBits));
        std::memcpy(&yBits, &position.y, sizeof(yBits));
        std::memcpy(&zBits, &position.z, sizeof(zBits));
        gGangAmbientRandomState = static_cast<uint32_t>(address) ^
            static_cast<uint32_t>(address >> 32U) ^ xBits ^
            (yBits * 0x9E3779B9U) ^ (zBits * 0x85EBCA6BU);
        if (gGangAmbientRandomState == 0U)
            gGangAmbientRandomState = 0xC0FFEEU;
        gGangAmbientRandomSeeded = true;
    }

    uint32_t NextGangAmbientRandom()
    {
        gGangAmbientRandomState = gGangAmbientRandomState * 1664525U + 1013904223U;
        return gGangAmbientRandomState;
    }

    bool HasAnyAvailableWeapon(void* ped)
    {
        if (!ped) return false;
        for (size_t slot = 0; slot < 13U; ++slot)
        {
            const size_t offset = kPedWeaponSlotsOffset + slot * kWeaponSlotSize;
            const int type = ReadField<int>(ped, offset);
            if (type > 0 && type <= 15) return true;
            if (type > 15 && ReadField<uint32_t>(ped, offset + kWeaponTotalAmmoOffset) > 0U) return true;
        }
        return false;
    }

    bool IsPedUnarmedForGangAmbient(void* ped)
    {
        if (!ped)
            return false;
        const uint8_t slot = ReadField<uint8_t>(ped, kPedCurrentWeaponSlotOffset);
        if (slot >= 13U)
            return false;
        const int weaponType = ReadField<int>(
            ped, kPedWeaponSlotsOffset + static_cast<size_t>(slot) * kWeaponSlotSize);
        return weaponType == kWeaponTypeUnarmed;
    }

    bool EnsureGangAnimationBlock()
    {
        if (!gAnimBlockIndex || !gAnimBlockGet || !gStreamingRequestModel)
            return false;
        if (gGangAnimBlockIndex == -2)
            gGangAnimBlockIndex = gAnimBlockIndex("gangs");
        if (gGangAnimBlockIndex < 0)
            return false;

        void* block = gAnimBlockGet("gangs");
        if (!block)
            return false;
        if (ReadField<uint8_t>(block, kAnimBlockLoadedOffset) == 0U)
        {
            gStreamingRequestModel(gGangAnimBlockIndex + kResourceIdIfp,
                                   kStreamingForceLoad);
            return false;
        }
        if (!gGangAnimBlockReferenced && gAddAnimBlockRef)
        {
            gAddAnimBlockRef(gGangAnimBlockIndex);
            gGangAnimBlockReferenced = true;
            cjai::LogRuntime("GTA original gangs animation block loaded and referenced by CJ AI.");
        }
        return gGangAnimBlockReferenced;
    }

    void ReleaseGangAnimationBlock()
    {
        if (gGangAnimBlockReferenced && gGangAnimBlockIndex >= 0 && gRemoveAnimBlockRef)
            gRemoveAnimBlockRef(gGangAnimBlockIndex);
        gGangAnimBlockReferenced = false;
    }

    void ReleaseOwnedGangProp(void* ped)
    {
        const bool ownerMatches = ped && gGangHeldObjectOwner == ped;
        const bool pedValid = ped && gIsPedPointerValid &&
                              gIsPedPointerValid(ped);
        const bool ownerValid = ownerMatches && pedValid;
        ResolveGangPropModels();
        void* heldEntity = pedValid && gGetHeldEntity ? gGetHeldEntity(ped) : nullptr;
        const uint16_t heldModel = heldEntity
            ? ReadField<uint16_t>(heldEntity, kPedModelIndexOffset) : 0xFFFFU;
        const bool isGangProp = heldEntity &&
            (heldModel == gGangSmokeModelId || heldModel == gGangDrinkModelId);
        if (heldEntity && pedValid && gDropHeldEntity &&
            ((gGangHeldObject && ownerValid && heldEntity == gGangHeldObject) || isGangProp))
        {
            gDropHeldEntity(ped, 1U);
            cjai::LogRuntime("FAM2 ambient cigarette or bottle prop released.");
        }
        if (gGangHeldObject && ownerValid && gCleanUpOldReference)
            gCleanUpOldReference(gGangHeldObject, reinterpret_cast<void**>(&gGangHeldObject));
        // Do not call through a stale CPed pointer after a respawn. The entity
        // reference will be cleared by GTA if the old prop is destroyed.
        gGangHeldObject = nullptr;
        gGangHeldObjectOwner = nullptr;
        gGangPropAssignmentAttempted = false;
        gGangAmbientRandomSeeded = false;
        ReleaseGangAnimationBlock();
    }

    void ResolveGangPropModels()
    {
        if (!gModelInfoGetUInt16)
            return;
        if (gGangSmokeModelId == 0xFFFFU)
            gModelInfoGetUInt16("CJ_CIGGY", &gGangSmokeModelId);
        if (gGangDrinkModelId == 0xFFFFU)
            gModelInfoGetUInt16("CJ_BEAR_BOTTLE", &gGangDrinkModelId);
        if (!gGangPropModelsLogged)
        {
            cjai::LogRuntimef("FAM2 native prop models resolved: cigarette=%s bottle=%s",
                gGangSmokeModelId != 0xFFFFU ? "OK" : "MISSING",
                gGangDrinkModelId != 0xFFFFU ? "OK" : "MISSING");
            gGangPropModelsLogged = true;
        }
    }

    bool IsGangPropModel(uint16_t modelId)
    {
        return modelId != 0xFFFFU &&
               (modelId == gGangSmokeModelId || modelId == gGangDrinkModelId);
    }

    uint16_t GetHeldGangPropModel(void* ped)
    {
        if (!ped || !gGetHeldEntity)
            return 0xFFFFU;
        void* held = gGetHeldEntity(ped);
        if (!held)
            return 0xFFFFU;
        return ReadField<uint16_t>(held, kPedModelIndexOffset);
    }

    void RemoveDisabledPlayerGangProp(void* ped)
    {
        if (!ped || !gGetHeldEntity || !gDropHeldEntity)
            return;
        ResolveGangPropModels();
        const uint16_t heldModel = GetHeldGangPropModel(ped);
        const bool disabled =
            (heldModel == gGangSmokeModelId &&
             !gGangCigaretteEnabled.load(std::memory_order_acquire)) ||
            (heldModel == gGangDrinkModelId &&
             !gGangBeerEnabled.load(std::memory_order_acquire));
        if (!disabled)
            return;

        if (gGangHeldObjectOwner == ped)
            ReleaseOwnedGangProp(ped);
        else
            gDropHeldEntity(ped, 1U);
        gGangPropAssignmentAttempted = false;
        gGangPlayerPropRetryFrames = 0;
        if (gGangPassRemainingFrames > 0 &&
            (gGangPassGiver == ped || gGangPassReceiver == ped))
            CancelGangPropPass();
        cjai::LogRuntime("CJ FAM2 prop removed because its overlay toggle is OFF.");
    }

    void* CreateGangPropForPed(void* ped, uint16_t modelId, bool trackForPlayer)
    {
        if (!ped || !IsGangPropModel(modelId) || !gGiveObjectToPedToHold ||
            !gGetHeldEntity || gGetHeldEntity(ped) || !IsPedUnarmedForGangAmbient(ped))
            return nullptr;

        void* held = gGiveObjectToPedToHold(ped, static_cast<int>(modelId), 0U);
        if (!held)
            return nullptr;

        if (trackForPlayer)
        {
            gGangHeldObject = held;
            gGangHeldObjectOwner = ped;
            gGangPropAssignmentAttempted = true;
            if (gRegisterReference)
                gRegisterReference(held, reinterpret_cast<void**>(&gGangHeldObject));
        }
        return held;
    }

    void TryAssignNativeGangProp(void* ped)
    {
        if (!ped || !gGiveObjectToPedToHold || !gGetHeldEntity ||
            !gRegisterReference || !gGetHoldingTask ||
            !gHoldEntityPlayAnim || !gDropHeldEntity)
            return;

        ResolveGangPropModels();
        const bool cigaretteEnabled =
            gGangCigaretteEnabled.load(std::memory_order_acquire);
        const bool beerEnabled =
            gGangBeerEnabled.load(std::memory_order_acquire);
        const uint16_t heldModel = GetHeldGangPropModel(ped);
        const bool heldPropDisabled = heldModel != 0xFFFFU &&
            ((heldModel == gGangSmokeModelId && !cigaretteEnabled) ||
             (heldModel == gGangDrinkModelId && !beerEnabled));
        if (heldPropDisabled)
        {
            if (gGangHeldObjectOwner == ped)
                ReleaseOwnedGangProp(ped);
            else if (gDropHeldEntity)
                gDropHeldEntity(ped, 1U);
            gGangPropAssignmentAttempted = false;
            gGangPlayerPropRetryFrames = 0;
        }

        if (heldPropDisabled)
            cjai::LogRuntime("CJ FAM2 prop disabled by its overlay toggle and removed.");
        if (gGangPropAssignmentAttempted || !IsPedUnarmedForGangAmbient(ped))
            return;
        if (gGetHeldEntity(ped))
        {
            gGangPropAssignmentAttempted = true;
            return;
        }
        if (!cigaretteEnabled && !beerEnabled)
            return;
        if ((!cigaretteEnabled || gGangSmokeModelId == 0xFFFFU) &&
            (!beerEnabled || gGangDrinkModelId == 0xFFFFU))
            return;

        const bool cigarette = cigaretteEnabled && gGangSmokeModelId != 0xFFFFU &&
            (!beerEnabled || gGangDrinkModelId == 0xFFFFU ||
             (NextGangAmbientRandom() & 1U) == 0U);
        const uint16_t modelId = cigarette ? gGangSmokeModelId : gGangDrinkModelId;
        const char* modelName = cigarette ? "CJ_CIGGY" : "CJ_BEAR_BOTTLE";
        if (modelId == 0xFFFFU)
            return;

        gGangPropAssignmentAttempted = true;
        if (!CreateGangPropForPed(ped, modelId, true))
        {
            gGangPlayerPropRetryFrames = 120U;
            cjai::LogRuntimef("WARNING: GTA did not create the enabled FAM2 prop %s.", modelName);
            return;
        }
        cjai::LogRuntimef("FAM2 enabled native gang prop created: %s.", modelName);
    }

    bool StartNativeGangTalkAnimation(
        void* ped, int animationId,
        uint32_t speechDelayOverride = 0xFFFFFFFFU)
    {
        if (!ped || !gTaskNew || !gRunAnimConstructor || !gRunAnimVtable ||
            !gSetTaskSecondary || !gGetTaskSecondary)
            return false;
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager || gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot))
            return false;
        void* task = gTaskNew(kRunAnimTaskSize);
        if (!task)
            return false;
        std::memset(task, 0, kRunAnimTaskSize);
        gRunAnimConstructor(task, kGangAnimationGroup, animationId, 4.0f, false);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gRunAnimVtable) + 16;
        gSetTaskSecondary(taskManager, task, kSecondaryPartialAnimSlot);
        const bool started = gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot) == task;
        if (started && animationId >= kGangTalkAnimationFirst &&
            animationId < kGangTalkAnimationFirst + kGangTalkAnimationCount && gPedSay)
        {
            // Tie FAM2 dialogue directly to the successful original GTA gang-talk
            // animation. This covers ambient gestures, paired responses, and
            // conversations started by CJ AI without relying on one caller.
            // Use the native general gang-chat bank for most ambient talk.
            // Keep greetings as an occasional opener instead of requesting the
            // same greeting category for every single talk animation.
            const uint32_t voiceRoll = NextGangAmbientRandom() % 100U;
            const uint16_t speechContext = voiceRoll < 75U
                ? kSpeechContextChat : kSpeechContextPconvGreetMale;
            const uint32_t speechDelay = speechDelayOverride == 0xFFFFFFFFU
                ? NextGangAmbientRandom() % 700U : speechDelayOverride;
            const int16_t speechResult = gPedSay(
                ped, speechContext, speechDelay,
                1.0f, 1U, 1U, 0U);
            cjai::LogRuntimef(
                "FAM2 talk animation voice: ped=%p animation=%d context=%u delay=%u result=%d.",
                ped, animationId, static_cast<unsigned>(speechContext),
                static_cast<unsigned>(speechDelay), static_cast<int>(speechResult));
        }
        return started;
    }

    bool StartNativeGangHandSignal(void* ped)
    {
        if (!ped || !gTaskNew || !gHandSignalConstructor || !gHandSignalVtable ||
            !gSetTaskSecondary || !gGetTaskSecondary ||
            (gIsPlayingHandSignal && gIsPlayingHandSignal(ped)))
            return false;
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager || gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot))
            return false;
        void* task = gTaskNew(kHandSignalTaskSize);
        if (!task)
            return false;
        std::memset(task, 0, kHandSignalTaskSize);
        // Ambient Grove Street peds can use -1 because their native gang
        // ped type selects the correct signal. CJ is still PEDTYPE_PLAYER,
        // so explicitly request the Families hand-signal animation set.
        const int animationId = ped == gWanderPed
            ? kGangHandSignalAnimation1 : -1;
        gHandSignalConstructor(task, animationId, 4.0f);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gHandSignalVtable) + 16;
        gSetTaskSecondary(taskManager, task, kSecondaryPartialAnimSlot);
        return gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot) == task;
    }

    void CancelGangPropPass()
    {
        if (gGangPassIkActive && gIkChainManager && gIkAbortPointArm &&
            gIkIsArmPointing && gGangPassGiver && gIsPedPointerValid &&
            gIsPedPointerValid(gGangPassGiver) &&
            gIkIsArmPointing(gIkChainManager, 0, gGangPassGiver))
        {
            gIkAbortPointArm(gIkChainManager, 0, gGangPassGiver, 500);
        }
        gGangPassIkActive = false;
        if (gCleanUpOldReference)
        {
            if (gGangPassGiver && gIsPedPointerValid && gIsPedPointerValid(gGangPassGiver))
                gCleanUpOldReference(gGangPassGiver,
                                     reinterpret_cast<void**>(&gGangPassGiver));
            if (gGangPassReceiver && gIsPedPointerValid && gIsPedPointerValid(gGangPassReceiver))
                gCleanUpOldReference(gGangPassReceiver,
                                     reinterpret_cast<void**>(&gGangPassReceiver));
        }
        gGangPassGiver = nullptr;
        gGangPassReceiver = nullptr;
        gGangPassModelId = 0xFFFFU;
        gGangPassRemainingFrames = 0;
    }

    void TrySeedGangGroupMemberProp(void* playerPed)
    {
        if (!playerPed || !gGangGroup || !gGetHeldEntity ||
            !gGiveObjectToPedToHold || !IsPlayerEligibleForWander(playerPed))
            return;
        ResolveGangPropModels();
        if (gGangSmokeModelId == 0xFFFFU && gGangDrinkModelId == 0xFFFFU)
            return;

        void* membership = GroupMembership(gGangGroup);
        if (!membership)
            return;

        void* candidates[kMaximumGroupMembers]{};
        int candidateCount = 0;
        // Seed an NPC even when CJ already has a prop. Otherwise the player-held
        // cigarette/bottle prevents every NPC from receiving one, making the
        // reverse NPC-to-CJ handoff impossible.
        bool groupAlreadyHasGangProp = false;
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            void* member = ReadField<void*>(
                membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
            if (!member || member == playerPed || !IsEligibleGroveStreetPed(member))
                continue;

            const uint16_t heldModel = GetHeldGangPropModel(member);
            if (IsGangPropModel(heldModel))
            {
                groupAlreadyHasGangProp = true;
                continue;
            }
            if (!gGetHeldEntity(member) && IsPedUnarmedForGangAmbient(member))
                candidates[candidateCount++] = member;
        }

        if (groupAlreadyHasGangProp || candidateCount == 0)
            return;

        const uint32_t roll = NextGangAmbientRandom() % 100U;
        // Seed at most one NPC prop, and only rarely when the group is empty.
        if (roll >= 10U)
            return;
        bool cigarette = (NextGangAmbientRandom() % 100U) < 50U;
        if (cigarette && gGangSmokeModelId == 0xFFFFU)
            cigarette = false;
        else if (!cigarette && gGangDrinkModelId == 0xFFFFU)
            cigarette = true;
        const uint16_t modelId = cigarette ? gGangSmokeModelId : gGangDrinkModelId;
        if (modelId == 0xFFFFU)
            return;

        void* recipient = candidates[NextGangAmbientRandom() % static_cast<uint32_t>(candidateCount)];
        if (CreateGangPropForPed(recipient, modelId, false))
            cjai::LogRuntimef("FAM2 ambient Grove Street member received a native %s prop.",
                cigarette ? "cigarette" : "beer");
    }

    void* FindNearbyGangGroupMember(void* playerPed, float maximumDistanceSquared)
    {
        if (!playerPed || !gGangGroup)
            return nullptr;
        void* membership = GroupMembership(gGangGroup);
        if (!membership)
            return nullptr;

        void* nearest = nullptr;
        float nearestDistanceSquared = maximumDistanceSquared;
        const Vec3 playerPosition = PedPosition(playerPed);
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            void* member = ReadField<void*>(
                membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
            if (!member || member == playerPed || !IsEligibleGroveStreetPed(member))
                continue;
            const float distanceSquared = DistanceSquared(playerPosition, PedPosition(member));
            if (distanceSquared < nearestDistanceSquared)
            {
                nearestDistanceSquared = distanceSquared;
                nearest = member;
            }
        }
        return nearest;
    }

    bool FindGangPropPassPair(void* playerPed, void** giverOut,
                              void** receiverOut, uint16_t* modelOut)
    {
        if (giverOut)
            *giverOut = nullptr;
        if (receiverOut)
            *receiverOut = nullptr;
        if (modelOut)
            *modelOut = 0xFFFFU;
        if (!playerPed || !gGangGroup || !giverOut || !receiverOut || !modelOut ||
            !gGetHeldEntity || !IsPedUnarmedForGangAmbient(playerPed))
            return false;

        const uint16_t playerProp = GetHeldGangPropModel(playerPed);
        if (IsGangPropModel(playerProp))
        {
            void* membership = GroupMembership(gGangGroup);
            if (!membership)
                return false;
            void* nearest = nullptr;
            float nearestDistanceSquared = 20.25f;
            const Vec3 playerPosition = PedPosition(playerPed);
            for (int i = 0; i < kMaximumGroupMembers; ++i)
            {
                void* member = ReadField<void*>(
                    membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
                if (!member || member == playerPed || !IsEligibleGroveStreetPed(member) ||
                    gGetHeldEntity(member) || !IsPedUnarmedForGangAmbient(member))
                    continue;
                const float distanceSquared = DistanceSquared(playerPosition, PedPosition(member));
                if (distanceSquared < nearestDistanceSquared)
                {
                    nearestDistanceSquared = distanceSquared;
                    nearest = member;
                }
            }
            if (!nearest)
                return false;
            *giverOut = playerPed;
            *receiverOut = nearest;
            *modelOut = playerProp;
            return true;
        }

        if (gGetHeldEntity(playerPed))
            return false;

        void* membership = GroupMembership(gGangGroup);
        if (!membership)
            return false;
        void* nearest = nullptr;
        uint16_t nearestModel = 0xFFFFU;
        float nearestDistanceSquared = 20.25f;
        const Vec3 playerPosition = PedPosition(playerPed);
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            void* member = ReadField<void*>(
                membership, sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
            if (!member || member == playerPed || !IsEligibleGroveStreetPed(member) ||
                !IsPedUnarmedForGangAmbient(member))
                continue;
            const uint16_t heldModel = GetHeldGangPropModel(member);
            if (!IsGangPropModel(heldModel))
                continue;
            if ((heldModel == gGangSmokeModelId && !gGangCigaretteEnabled.load(std::memory_order_acquire)) ||
                (heldModel == gGangDrinkModelId && !gGangBeerEnabled.load(std::memory_order_acquire)))
                continue;
            const float distanceSquared = DistanceSquared(playerPosition, PedPosition(member));
            if (distanceSquared < nearestDistanceSquared)
            {
                nearestDistanceSquared = distanceSquared;
                nearest = member;
                nearestModel = heldModel;
            }
        }
        if (!nearest)
            return false;

        *giverOut = nearest;
        *receiverOut = playerPed;
        *modelOut = nearestModel;
        return true;
    }

    bool StartGangPropPass(void* giver, void* receiver, uint16_t modelId)
    {
        if (!giver || !receiver || !IsGangPropModel(modelId) ||
            !gGetHeldEntity || !gGiveObjectToPedToHold || !gDropHeldEntity ||
            !gRegisterReference || gGetHeldEntity(receiver) ||
            GetHeldGangPropModel(giver) != modelId)
            return false;
        if ((receiver == gWanderPed || giver == gWanderPed) &&
            ((modelId == gGangSmokeModelId && !gGangCigaretteEnabled.load(std::memory_order_acquire)) ||
             (modelId == gGangDrinkModelId && !gGangBeerEnabled.load(std::memory_order_acquire))))
            return false;

        gGangPassGiver = giver;
        gGangPassReceiver = receiver;
        gGangPassModelId = modelId;
        gGangPassRemainingFrames = kGangPropPassDurationFrames;
        gRegisterReference(giver, reinterpret_cast<void**>(&gGangPassGiver));
        gRegisterReference(receiver, reinterpret_cast<void**>(&gGangPassReceiver));

        const bool cigarette = modelId == gGangSmokeModelId;
        const uint16_t requestContext = cigarette
            ? kSpeechContextSpliffRequest : kSpeechContextBoozeRequest;
        const uint16_t receiveContext = cigarette
            ? kSpeechContextSpliffReceive : kSpeechContextBoozeReceive;
        if (gPedSay)
        {
            const int16_t requestResult =
                gPedSay(receiver, requestContext, 0U, 1.0f, 1U, 1U, 0U);
            const int16_t receiveResult =
                gPedSay(giver, receiveContext, 1500U, 1.0f, 1U, 1U, 0U);
            cjai::LogRuntimef("FAM2 handoff speech: request_result=%d receive_result=%d.",
                static_cast<int>(requestResult), static_cast<int>(receiveResult));
        }

        EnsureGangAnimationBlock();
        if (gIkChainManager && gIkPointArm)
        {
            const Vec3 giverPosition = PedPosition(giver);
            const Vec3 receiverPosition = PedPosition(receiver);
            Vec3 passTarget{};
            passTarget.x = (giverPosition.x + receiverPosition.x) * 0.5f;
            passTarget.y = (giverPosition.y + receiverPosition.y) * 0.5f;
            passTarget.z = (giverPosition.z + receiverPosition.z) * 0.5f;
            gIkPointArm(gIkChainManager,
                const_cast<char*>("CTaskComplexPassObject"), 0, giver,
                nullptr, -1, &passTarget, 0.25f, 250, 30.0f);
            gGangPassIkActive = true;
            cjai::LogRuntime("FAM2 native pass-object arm IK started. The giver reaches toward the receiver using GTA's original right-arm pointing system.");
        }
        else
        {
            cjai::LogRuntime("FAM2 native pass-object IK unavailable. Check ik_manager, point_arm, and abort_point_arm symbols.");
        }
        const int giverAnimation = kGangTalkAnimationFirst +
            static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
        const int receiverAnimation = kGangTalkAnimationFirst +
            static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
        StartNativeGangTalkAnimation(giver, giverAnimation);
        StartNativeGangTalkAnimation(receiver, receiverAnimation);
        cjai::LogRuntimef("FAM2 native %s handoff started between CJ and a Grove Street member.",
            cigarette ? "cigarette" : "beer");
        return true;
    }

    void UpdateGangPropPass()
    {
        if (gGangPassRemainingFrames == 0)
            return;
        if (gGangPassRemainingFrames > 1U)
        {
            --gGangPassRemainingFrames;
            return;
        }

        void* giver = gGangPassGiver;
        void* receiver = gGangPassReceiver;
        const uint16_t modelId = gGangPassModelId;
        if (!giver || !receiver || !gIsPedPointerValid ||
            !gIsPedPointerValid(giver) || !gIsPedPointerValid(receiver) ||
            GetHeldGangPropModel(giver) != modelId || gGetHeldEntity(receiver) ||
            !IsPedUnarmedForGangAmbient(giver) ||
            !IsPedUnarmedForGangAmbient(receiver))
        {
            CancelGangPropPass();
            return;
        }

        void* receivedObject = gGiveObjectToPedToHold(receiver, static_cast<int>(modelId), 0U);
        if (!receivedObject || !gGetHeldEntity(receiver))
        {
            CancelGangPropPass();
            return;
        }

        const bool giverIsPlayer = giver == gWanderPed;
        const bool receiverIsPlayer = receiver == gWanderPed;
        if (giverIsPlayer)
        {
            if (gGangHeldObject && gCleanUpOldReference)
                gCleanUpOldReference(gGangHeldObject,
                                     reinterpret_cast<void**>(&gGangHeldObject));
            gGangHeldObject = nullptr;
            gGangHeldObjectOwner = nullptr;
            gGangPropAssignmentAttempted = true;
            gGangPlayerPropRetryFrames = 1800U;
        }

        gDropHeldEntity(giver, 1U);
        if (receiverIsPlayer)
        {
            gGangHeldObject = receivedObject;
            gGangHeldObjectOwner = receiver;
            gGangPropAssignmentAttempted = true;
            gGangPlayerPropRetryFrames = 1800U;
            gRegisterReference(receivedObject,
                reinterpret_cast<void**>(&gGangHeldObject));
        }

        cjai::LogRuntimef("FAM2 %s passed a native %s prop to %s.",
            giverIsPlayer ? "CJ" : "Grove Street member",
            modelId == gGangSmokeModelId ? "cigarette" : "beer",
            receiverIsPlayer ? "CJ" : "a Grove Street member");
        CancelGangPropPass();
    }

    void DispatchGangGestureSpeech(void* playerPed)
    {
        if (!playerPed)
            return;

        // Start the other side of the exchange. StartNativeGangTalkAnimation
        // now requests the matching FAM2 voice line itself after the native
        // animation task has been accepted.
        void* partner = FindNearbyGangGroupMember(playerPed, 25.0f);
        if (!partner)
            return;

        const int partnerAnimation = kGangTalkAnimationFirst +
            static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
        StartNativeGangTalkAnimation(partner, partnerAnimation);
    }

    void TryStartGangGroupConversation(void* playerPed)
    {
        if (!playerPed || gGangGreetingTrackingFrames > 0 ||
            HasAnyPartnerInteraction(playerPed))
            return;

        void* partner = FindNearbyGangGroupMember(playerPed, 25.0f);
        if (!partner)
            return;

        const int playerAnimation = kGangTalkAnimationFirst +
            static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
        const int partnerAnimation = kGangTalkAnimationFirst +
            static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
        // CJ starts the exchange. The Grove Street member's matching
        // animation is paired with a delayed FAM2 voice request so it sounds
        // like a reply instead of two simultaneous lines.
        StartNativeGangTalkAnimation(playerPed, playerAnimation);
        StartNativeGangTalkAnimation(partner, partnerAnimation, 1800U);
    }

    void LogGangPropPassScan(void* playerPed)
    {
        if (!playerPed || !gGangGroup || !gGetHeldEntity)
            return;
        ResolveGangPropModels();
        void* membership = GroupMembership(gGangGroup);
        if (!membership)
            return;
        int memberCount = 0;
        int propHolders = IsGangPropModel(GetHeldGangPropModel(playerPed)) ? 1 : 0;
        int emptyUnarmed = 0;
        float nearestPropDistanceSquared = 1000000.0f;
        float nearestEmptyDistanceSquared = 1000000.0f;
        const Vec3 playerPosition = PedPosition(playerPed);
        for (int i = 0; i < kMaximumGroupMembers; ++i)
        {
            void* member = ReadField<void*>(membership,
                sizeof(void*) + static_cast<size_t>(i) * sizeof(void*));
            if (!member || member == playerPed || !IsEligibleGroveStreetPed(member))
                continue;
            ++memberCount;
            const float distanceSquared = DistanceSquared(playerPosition, PedPosition(member));
            if (IsGangPropModel(GetHeldGangPropModel(member)))
            {
                ++propHolders;
                if (distanceSquared < nearestPropDistanceSquared)
                    nearestPropDistanceSquared = distanceSquared;
            }
            else if (!gGetHeldEntity(member) && IsPedUnarmedForGangAmbient(member))
            {
                ++emptyUnarmed;
                if (distanceSquared < nearestEmptyDistanceSquared)
                    nearestEmptyDistanceSquared = distanceSquared;
            }
        }
        cjai::LogRuntimef(
            "FAM2 prop pass scan: player_prop=%u members=%d prop_holders=%d empty_unarmed=%d nearest_prop=%.2f nearest_empty=%.2f.",
            static_cast<unsigned>(GetHeldGangPropModel(playerPed)), memberCount,
            propHolders, emptyUnarmed, std::sqrt(nearestPropDistanceSquared),
            std::sqrt(nearestEmptyDistanceSquared));
    }

    void UpdateNativeGangGroupAmbient(void* ped)
    {
        if (!ped || !gGangGroup || gWanderPed != ped ||
            !IsGroupMember(gGangGroup, ped) || !IsPlayerEligibleForWander(ped) ||
            (gCutsceneRunning && *gCutsceneRunning != 0U) ||
            (gGangGreetingTrackingFrames > 0 && gGangGreetingOwner == ped))
            return;

        SeedGangAmbientRandom(ped);
        ResolveGangPropModels();
        EnsureGangAnimationBlock();

        if (gGangHeldObjectOwner == ped && gGetHeldEntity &&
            gGetHeldEntity(ped) && !IsPedUnarmedForGangAmbient(ped))
        {
            ReleaseOwnedGangProp(ped);
            SeedGangAmbientRandom(ped);
        }

        bool allowPlayerPropAssignment = true;
        if (gGangPlayerPropRetryFrames > 0)
        {
            --gGangPlayerPropRetryFrames;
            allowPlayerPropAssignment = false;
        }
        else if (gGangPropAssignmentAttempted &&
                 (!gGetHeldEntity || !gGetHeldEntity(ped)))
        {
            gGangPropAssignmentAttempted = false;
        }
        // Check the policy even when CJ already holds a prop so OFF drops it immediately.
        if (allowPlayerPropAssignment)
            TryAssignNativeGangProp(ped);

        if (gGangGroupPropSeedFrames > 0)
            --gGangGroupPropSeedFrames;
        else
        {
            gGangGroupPropSeedFrames = kGangGroupPropSeedIntervalFrames;
            TrySeedGangGroupMemberProp(ped);
        }

        if (gGangPassRemainingFrames > 0 &&
            (gGangPassGiver == ped || gGangPassReceiver == ped))
        {
            const bool cigarettePass = gGangPassModelId == gGangSmokeModelId;
            const bool beerPass = gGangPassModelId == gGangDrinkModelId;
            if ((cigarettePass && !gGangCigaretteEnabled.load(std::memory_order_acquire)) ||
                (beerPass && !gGangBeerEnabled.load(std::memory_order_acquire)))
                CancelGangPropPass();
        }
        UpdateGangPropPass();

        // The native GangFollower controller normally schedules these exact
        // random gang gestures. BeInGroup does not run that controller for the
        // player, so mirror its native secondary-task selection for CJ.
        if (gGangPassRemainingFrames == 0)
        {
            void* taskManager = TaskManager(PedIntelligence(ped));
            const bool gangAnimationsLoaded = EnsureGangAnimationBlock();
            void* heldEntity = gGetHeldEntity ? gGetHeldEntity(ped) : nullptr;
            if (heldEntity)
            {
                const uint16_t heldModel = GetHeldGangPropModel(ped);
                if (gangAnimationsLoaded &&
                    (heldModel == gGangSmokeModelId || heldModel == gGangDrinkModelId) &&
                    gGetHoldingTask && gHoldEntityPlayAnim &&
                    NextGangAmbientRandom() % 100U == 50U)
                {
                    const int animationId = heldModel == gGangSmokeModelId
                        ? kGangSmokeAnimation : kGangDrinkAnimation;
                    void* holdingTask = gGetHoldingTask(ped);
                    if (holdingTask)
                    {
                        gHoldEntityPlayAnim(holdingTask, animationId, kGangAnimationGroup);
                        cjai::LogRuntimef("FAM2 native group prop animation started. Animation=%d model=%u.",
                            animationId, static_cast<unsigned>(heldModel));
                    }
                }
            }
            else if (gangAnimationsLoaded && taskManager && gGetTaskSecondary &&
                (!gIsPlayingHandSignal || !gIsPlayingHandSignal(ped)) &&
                !gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot))
            {
                const uint32_t gestureRoll = NextGangAmbientRandom() % 500U;
                if (gestureRoll > 50U && gestureRoll < 56U)
                {
                    const int animationId = kGangTalkAnimationFirst +
                        static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
                    if (StartNativeGangTalkAnimation(ped, animationId))
                    {
                        cjai::LogRuntimef("FAM2 native group gang gesture started. Animation=%d.", animationId);
                        if (gGangGroupSpeechRetryFrames == 0 && gPedSay)
                        {
                            DispatchGangGestureSpeech(ped);
                            gGangGroupSpeechRetryFrames = kGangGroupSpeechIntervalFrames +
                                (NextGangAmbientRandom() % kGangGroupSpeechIntervalFrames);
                        }
                    }
                }
                else if (gGangHandSignalRetryFrames > 0)
                {
                    --gGangHandSignalRetryFrames;
                }
                else if (StartNativeGangHandSignal(ped))
                {
                    cjai::LogRuntime("FAM2 native Grove Street gang sign animation started with the original hand-signal task.");
                    gGangHandSignalRetryFrames = 600U +
                        (NextGangAmbientRandom() % 600U);
                }
                else
                {
                    gGangHandSignalRetryFrames = 120U;
                }
            }
        }

        if (gGangGroupPassRetryFrames > 0)
            --gGangGroupPassRetryFrames;
        else
        {
            gGangGroupPassRetryFrames = kGangGroupPassIntervalFrames;
            // Even when a giver and receiver are nearby, most checks should
            // pass without a handoff. This averages several minutes between
            // exchanges during an uninterrupted hangout.
            if ((NextGangAmbientRandom() % 100U) < 6U)
            {
                void* giver = nullptr;
                void* receiver = nullptr;
                uint16_t modelId = 0xFFFFU;
                if (FindGangPropPassPair(ped, &giver, &receiver, &modelId))
                {
                    if (!StartGangPropPass(giver, receiver, modelId))
                        cjai::LogRuntime("FAM2 handoff candidate found, but native prop handoff setup was rejected.");
                }
                else
                {
                    LogGangPropPassScan(ped);
                }
            }
        }

        if (gGangGroupSpeechRetryFrames > 0)
            --gGangGroupSpeechRetryFrames;
        else
        {
            gGangGroupSpeechRetryFrames = kGangGroupSpeechIntervalFrames +
                (NextGangAmbientRandom() % kGangGroupSpeechIntervalFrames);
            TryStartGangGroupConversation(ped);
        }
    }

    void UpdateNativeGangAmbient(void* ped)
    {
        if (!ped || cjai::GetState() != cjai::State::Requested ||
            ReadField<uint16_t>(ped, kPedModelIndexOffset) != kFam2ModelId)
        {
            if (ped && (gGangHeldObjectOwner == ped || gGangAnimBlockReferenced))
                ReleaseOwnedGangProp(ped);
            return;
        }
        // Apply prop policy before any ambient or group handoff path can run.
        // This also removes a prop immediately after its toggle is switched OFF.
        RemoveDisabledPlayerGangProp(ped);

        // Native GangFollower tasks retain their original gestures and
        // animations. Add player-safe prop assignment, handoffs, and speech
        // without replacing the group's task allocator or membership.
        if (gGangGroup && gWanderPed == ped && IsGroupMember(gGangGroup, ped))
        {
            // Keep social voice and prop scheduling alive even while a temporary
            // GTA primary task has displaced the BeInGroup wrapper.
            UpdateNativeGangGroupAmbient(ped);
            return;
        }

        if (!gWanderTask || gWanderPed != ped)
        {
            // Manual mode keeps explicitly selected cigarette and beer props
            // available without installing an autonomous wander task.
            if (!gManualControlEnabled.load(std::memory_order_acquire) &&
                gGangGreetingTrackingFrames == 0 &&
                (gGangHeldObjectOwner == ped || gGangAnimBlockReferenced))
                ReleaseOwnedGangProp(ped);
            return;
        }

        SeedGangAmbientRandom(ped);
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager || CurrentPrimaryTask(taskManager) != gWanderTask ||
            !IsPlayerEligibleForWander(ped) || (gCutsceneRunning && *gCutsceneRunning != 0U) ||
            gGangGreetingTrackingFrames > 0)
            return;
        const bool gangAnimationsLoaded = EnsureGangAnimationBlock();
        TryAssignNativeGangProp(ped);
        void* heldEntity = gGetHeldEntity ? gGetHeldEntity(ped) : nullptr;
        if (heldEntity && gGangHeldObjectOwner == ped && !IsPedUnarmedForGangAmbient(ped))
        {
            ReleaseOwnedGangProp(ped);
            return;
        }
        if (heldEntity)
        {
            const uint16_t heldModel = ReadField<uint16_t>(heldEntity, kPedModelIndexOffset);
            if (gangAnimationsLoaded &&
                (heldModel == gGangSmokeModelId || heldModel == gGangDrinkModelId) &&
                gGetHoldingTask && gHoldEntityPlayAnim &&
                NextGangAmbientRandom() % 100U == 50U)
            {
                int animationId = kGangTalkAnimationFirst +
                    static_cast<int>(NextGangAmbientRandom() % 8U);
                if (heldModel == gGangSmokeModelId && (NextGangAmbientRandom() & 1U) == 0U)
                    animationId = kGangSmokeAnimation;
                else if (heldModel == gGangDrinkModelId && (NextGangAmbientRandom() & 1U) == 0U)
                    animationId = kGangDrinkAnimation;
                void* holdingTask = gGetHoldingTask(ped);
                if (holdingTask)
                    gHoldEntityPlayAnim(holdingTask, animationId, kGangAnimationGroup);
            }
            return;
        }

        if ((gIsPlayingHandSignal && gIsPlayingHandSignal(ped)) ||
            !gGetTaskSecondary || gGetTaskSecondary(taskManager, kSecondaryPartialAnimSlot))
            return;
        const uint32_t roll = NextGangAmbientRandom() % 500U;
        if (roll > 50U && roll < 56U && gangAnimationsLoaded)
        {
            const int animationId = kGangTalkAnimationFirst +
                static_cast<int>(NextGangAmbientRandom() % kGangTalkAnimationCount);
            if (StartNativeGangTalkAnimation(ped, animationId))
                cjai::LogRuntimef("FAM2 native gang talk gesture started. Animation=%d.", animationId);
        }
        else if (gGangHandSignalRetryFrames > 0)
        {
            --gGangHandSignalRetryFrames;
        }
        else if (StartNativeGangHandSignal(ped))
        {
            cjai::LogRuntime("FAM2 native gang hand-signal task started with the original hand-signal task.");
            gGangHandSignalRetryFrames = 600U +
                (NextGangAmbientRandom() % 600U);
        }
        else
        {
            gGangHandSignalRetryFrames = 120U;
        }
    }

    void* AddPartnerChatEvent(void* recipientPed, void* partnerPed,
                              bool interactionLeader)
    {
        if (!recipientPed || !partnerPed || !gEventConstructor ||
            !gChatEventDestructor || !gChatEventVtable ||
            !gEventGroupAdd || !gRegisterReference)
            return nullptr;

        void* intelligence = PedIntelligence(recipientPed);
        if (!intelligence)
            return nullptr;
        void* eventGroup = static_cast<uint8_t*>(intelligence) +
                           kPedIntelligenceEventGroupOffset;

        PartnerTaskEventStorage event{};
        gEventConstructor(event.bytes);
        *reinterpret_cast<void**>(event.bytes) =
            static_cast<uint8_t*>(gChatEventVtable) + 16;
        WriteField<uint8_t>(event.bytes, kChatEventIsLeaderOffset,
                            interactionLeader ? 1U : 0U);
        WriteField<void*>(event.bytes, kChatEventOtherPedOffset, partnerPed);
        gRegisterReference(partnerPed,
            reinterpret_cast<void**>(event.bytes + kChatEventOtherPedOffset));

        // The original CEventChatPartner is copied by CEventGroup::AddEvent.
        // Its destructor releases this temporary event's partner reference.
        void* addedEvent = gEventGroupAdd(eventGroup, event.bytes, false);
        gChatEventDestructor(event.bytes);
        return addedEvent;
    }

    bool StartNativeGangChat(void* playerPed, void* gangPed)
    {
        if (!playerPed || !gangPed || !gEventGroupRemove ||
            DistanceSquared(PedPosition(playerPed), PedPosition(gangPed)) > 25.0f)
            return false;

        void* gangEvent = AddPartnerChatEvent(gangPed, playerPed, false);
        if (!gangEvent)
        {
            cjai::LogRuntime("FAM2 native CEventChatPartner dispatch failed for the Grove Street pedestrian.");
            return false;
        }

        void* playerEvent = AddPartnerChatEvent(playerPed, gangPed, true);
        if (!playerEvent)
        {
            void* gangIntelligence = PedIntelligence(gangPed);
            if (gangIntelligence)
            {
                void* gangEventGroup = static_cast<uint8_t*>(gangIntelligence) +
                                       kPedIntelligenceEventGroupOffset;
                gEventGroupRemove(gangEventGroup, gangEvent);
            }
            cjai::LogRuntime("FAM2 native CEventChatPartner dispatch failed for CJ. The NPC event was rolled back.");
            return false;
        }

        // CEventChatPartner creates GTA's own paired conversation tasks.
        // These tasks can play native chat animations without going through
        // StartNativeGangTalkAnimation, so dispatch the matching FAM2 dialogue
        // when both sides of the native chat have been queued successfully.
        if (gPedSay)
        {
            // The paired CEventChatPartner tasks animate both pedestrians.
            // Use the FAM2 general chat bank and stagger the NPC reply so the
            // exchange sounds like a response rather than two greetings at once.
            const int16_t playerSpeech = gPedSay(
                playerPed, kSpeechContextChat, 0U,
                1.0f, 1U, 1U, 0U);
            const int16_t partnerSpeech = gPedSay(
                gangPed, kSpeechContextChat, 1800U,
                1.0f, 1U, 1U, 0U);
            cjai::LogRuntimef(
                "FAM2 native partner-chat voice: CJ result=%d, Grove Street member result=%d.",
                static_cast<int>(playerSpeech), static_cast<int>(partnerSpeech));
        }

        ReleaseGangGreetingTracking();
        gGangInteractionTaskType = kTaskComplexPartnerChat;
        gGangGreetingOwner = playerPed;
        gGangGreetingPartner = gangPed;
        gGangGreetingOwnerEvent = playerEvent;
        gGangGreetingPartnerEvent = gangEvent;
        gRegisterReference(playerPed, reinterpret_cast<void**>(&gGangGreetingOwner));
        gRegisterReference(gangPed, reinterpret_cast<void**>(&gGangGreetingPartner));
        gGangGreetingTrackingFrames = kGangChatTrackingFrames;
        gGangInteractionMinimumFrames = kGangChatMinimumFrames;
        cjai::LogRuntime("FAM2 native CEventChatPartner events queued for CJ and a nearby Grove Street member. GTA will create the paired conversation tasks.");
        if (logger)
            logger->Info("CJ started a native paired Grove Street conversation without joining an NPC group.");
        return true;
    }

    bool FindNearbyGangHangoutCenter(void* playerPed, Vec3* centerOut, int* memberCountOut)
    {
        if (centerOut)
            *centerOut = {};
        if (memberCountOut)
            *memberCountOut = 0;
        if (!playerPed || !centerOut || !memberCountOut)
            return false;

        const Vec3 playerPosition = PedPosition(playerPed);
        Vec3 anchor{};
        float nearestDistanceSquared = kGangHangoutScanRadiusSquared;
        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (candidate == playerPed || !IsEligibleGroveStreetPed(candidate))
                return;
            const Vec3 position = PedPosition(candidate);
            if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                !std::isfinite(position.z))
                return;
            const float distanceSquared = DistanceSquared(playerPosition, position);
            if (distanceSquared < nearestDistanceSquared)
            {
                nearestDistanceSquared = distanceSquared;
                anchor = position;
            }
        });
        if (nearestDistanceSquared >= kGangHangoutScanRadiusSquared)
            return false;

        // Only average Grove Street members present in CJ's native pedestrian
        // scanner and clustered around the nearest member.
        constexpr float kGangClusterRadiusSquared = 56.25f;
        Vec3 sum{};
        int count = 0;
        ForEachNativeScannedPed(playerPed, [&](void* candidate, int)
        {
            if (candidate == playerPed || !IsEligibleGroveStreetPed(candidate))
                return;
            const Vec3 position = PedPosition(candidate);
            if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                !std::isfinite(position.z) ||
                DistanceSquared(anchor, position) > kGangClusterRadiusSquared ||
                DistanceSquared(playerPosition, position) > kGangHangoutScanRadiusSquared)
                return;
            sum.x += position.x;
            sum.y += position.y;
            sum.z += position.z;
            ++count;
        });
        if (count < 2)
            return false;
        const float inverseCount = 1.0f / static_cast<float>(count);
        centerOut->x = sum.x * inverseCount;
        centerOut->y = sum.y * inverseCount;
        centerOut->z = sum.z * inverseCount;
        *memberCountOut = count;
        return true;
    }

    bool StartNativeGangHangoutApproach(void* ped, const Vec3& groupCenter, int memberCount)
    {
        const bool manualControl = gManualControlEnabled.load(std::memory_order_acquire);
        if (!ped || !gGoToPointConstructor || !gGoToPointVtable ||
            !gTaskNew || !gSetTask ||
            (!manualControl && (!gWanderTask || gWanderPed != ped)))
            return false;
        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return false;
        void* currentTask = CurrentPrimaryTask(taskManager);
        if (manualControl)
        {
            if (currentTask && NativeTaskType(currentTask) != kTaskSimplePlayerOnFoot)
                return false;
        }
        else if (currentTask != gWanderTask)
        {
            return false;
        }

        const Vec3 playerPosition = PedPosition(ped);
        float dx = playerPosition.x - groupCenter.x;
        float dy = playerPosition.y - groupCenter.y;
        const float lengthSquared = dx * dx + dy * dy;
        if (!std::isfinite(lengthSquared) || lengthSquared < 0.01f)
            return false;
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        dx *= inverseLength;
        dy *= inverseLength;
        const float side = (gGangHangoutCycle++ & 1U) == 0U ? 1.0f : -1.0f;
        const float sideX = -dy * side;
        const float sideY = dx * side;

        // Approach the near side of the group with a lateral offset rather than
        // following one member's footsteps.
        Vec3 target{};
        target.x = groupCenter.x + dx * 2.6f + sideX * 1.15f;
        target.y = groupCenter.y + dy * 2.6f + sideY * 1.15f;
        target.z = playerPosition.z;
        if (DistanceSquared(playerPosition, target) < 6.25f)
            return false;

        void* task = gTaskNew(kGoToPointTaskSize);
        if (!task)
        {
            cjai::LogRuntime("WARNING: GTA could not allocate the native FAM2 hangout approach task.");
            return false;
        }
        std::memset(task, 0, kGoToPointTaskSize);
        gGoToPointConstructor(task, kPedMoveWalk, target, 1.25f, 2.0f, false, false);
        *reinterpret_cast<void**>(task) = static_cast<uint8_t*>(gGoToPointVtable) + 16;
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
        {
            cjai::LogRuntime("FAM2 native hangout approach was rejected. Existing GTA task was preserved.");
            return false;
        }
        gWanderTask = task;
        gWanderPed = ped;
        gGangHangoutTask = task;
        gGangHangoutPed = ped;
        gWanderStarted = true;
        gWanderSuppressed = false;
        if (manualControl)
            RestoreNativePlayerTaskControl();
        else
            EnableNativePlayerTaskControl();
        gGangHangoutCooldownFrames = 720U;
        cjai::LogRuntimef(
            "FAM2 hangout approach: moving beside a nearby Grove Street cluster. members=%d center=(%.1f,%.1f) target=(%.1f,%.1f) offset=sideways.",
            memberCount, groupCenter.x, groupCenter.y, target.x, target.y);
        return true;
    }

    bool TryJoinNearbyNativeGangGroup(void* ped)
    {
        if (!ped || gGangGroup ||
            ReadField<uint16_t>(ped, kPedModelIndexOffset) != kFam2ModelId ||
            !IsPlayerEligibleForWander(ped) ||
            !gOriginalGroupProcess || !gGetPedsGroup || !gAddGroupFollower ||
            !gRemoveGroupMember || !gRegisterReference)
            return false;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (!taskManager)
            return false;
        void* currentTask = CurrentPrimaryTask(taskManager);
        const bool manualControl = gManualControlEnabled.load(std::memory_order_acquire);
        if (manualControl)
        {
            if (currentTask && NativeTaskType(currentTask) != kTaskSimplePlayerOnFoot)
                return false;
        }
        else if (!gWanderTask || gWanderPed != ped || currentTask != gWanderTask)
        {
            return false;
        }

        void* group = nullptr;
        void* leader = nullptr;
        if (!FindNearbyNativeGangGroup(ped, &group, &leader))
            return false;

        const int groupId = gGetGroupId(group);
        if (groupId <= 0 || !IsValidGroveStreetLeader(leader))
            return false;

        // Let the native membership function assign the normal gang-member
        // decision maker and its original one-third cigarette/bottle prop roll.
        ReleaseOwnedGangProp(ped);
        gAddGroupFollower(GroupMembership(group), ped);
        if (!IsGroupMember(group, ped))
        {
            cjai::LogRuntime("FAM2 native gang-group join was rejected by the membership manager.");
            return false;
        }

        gGangGroup = group;
        gGangGroupLeader = leader;
        gGangGroupOriginalCreatedBy = ReadField<int8_t>(group, kGroupCreatedByOffset);
        gGangGroupExitPending = false;
        gRegisterReference(leader,
            reinterpret_cast<void**>(&gGangGroupLeader));

        // Keep GTA's native group membership and allocator, but do not attach
        // CTaskComplexBeInGroup. That wrapper turns the player into a rigid
        // GangFollower. CJ remains a non-leader member while his own native
        // CTaskComplexWanderGang continues to choose independent paths.
        gOriginalGroupProcess(group);
        if (gGangGroupOriginalCreatedBy == kRandomGroup)
        {
            *reinterpret_cast<int8_t*>(static_cast<uint8_t*>(group) + kGroupCreatedByOffset) = 1;
            cjai::LogRuntime("FAM2 group persistence: disabled GTA's random-group auto-leave rule for CJ's joined group.");
        }

        gGangGroupTask = nullptr;
        gGangGroupJoinRequested.store(false, std::memory_order_release);
        // Joining a group is membership only. Keep the player in direct
        // control instead of inheriting any control lock or follower behavior
        // that the native membership manager may have left behind.
        gManualControlEnabled.store(true, std::memory_order_release);
        RestoreNativePlayerTaskControl();
        gWanderPed = ped;
        gWanderStarted = true;
        gWanderSuppressed = false;
        gTaskRetryFrames = 0;
        gGangGreetingCooldownFrames = kGangGreetingCooldownFrames;
        gGangGreetingRetryFrames = kGangGreetingRetryFrames;
        gGangPlayerPropRetryFrames = 0;
        gGangGroupPropSeedFrames = kGangGroupPropSeedIntervalFrames;
        gGangGroupPassRetryFrames = kGangGroupPassIntervalFrames;
        gGangGroupSpeechRetryFrames = 300U;

        // Track the prop created by CPedGroupMembership::AddFollower so STOP AI
        // can release it safely rather than leaving a cigarette or bottle held.
        if (gGetHeldEntity && gGetHeldEntity(ped))
        {
            gGangHeldObject = gGetHeldEntity(ped);
            gGangHeldObjectOwner = ped;
            gRegisterReference(gGangHeldObject,
                reinterpret_cast<void**>(&gGangHeldObject));
        }

        if (logger)
            logger->Info("FAM2 joined an existing native Grove Street group without enabling the rigid GangFollower task.");
        cjai::LogRuntimef(
            "FAM2 joined native random Grove Street group %d as a non-leader member. Independent gang wandering and native group ambient behaviors remain active.",
            groupId);
        return true;
    }

    void UpdateGangInteraction(void* ped)
    {
        if (gGangGreetingTrackingFrames > 0 && gGangGreetingOwner == ped)
        {
            void* partner = gGangGreetingPartner;
            void* playerIntelligence = PedIntelligence(ped);
            void* partnerIntelligence = partner && gIsPedPointerValid &&
                gIsPedPointerValid(partner) ? PedIntelligence(partner) : nullptr;
            const bool ownerEventPending = gGangGreetingOwnerEvent &&
                playerIntelligence && gEventGroupHasEvent &&
                gEventGroupHasEvent(static_cast<uint8_t*>(playerIntelligence) +
                                    kPedIntelligenceEventGroupOffset,
                                    gGangGreetingOwnerEvent);
            const bool partnerEventPending = gGangGreetingPartnerEvent &&
                partnerIntelligence && gEventGroupHasEvent &&
                gEventGroupHasEvent(static_cast<uint8_t*>(partnerIntelligence) +
                                    kPedIntelligenceEventGroupOffset,
                                    gGangGreetingPartnerEvent);
            const bool greetingActive = IsPartnerGreetingActive(ped) ||
                (partnerIntelligence && IsPartnerGreetingActive(partner));
            if (gGangInteractionMinimumFrames > 0)
                --gGangInteractionMinimumFrames;
            if (gGangInteractionMinimumFrames == 0 &&
                !ownerEventPending && !partnerEventPending && !greetingActive)
            {
                // Resume native gang wandering even if the partner walked away
                // or the other Grove Street members left the immediate area.
                gGangGreetingCooldownFrames = kGangGreetingCooldownFrames;
                gGangGreetingRetryFrames = kGangGreetingRetryFrames;
                // A paired greeting or conversation is temporary social
                // behavior, not an instruction to follow that NPC afterward.
                // Return CJ to GTA's ordinary gang-member wander task so he
                // chooses his own movement and can naturally meet other members.
                gWanderTask = nullptr;
                gWanderPed = ped;
                gWanderStarted = false;
                gWanderSuppressed = false;
                if (gManualControlEnabled.load(std::memory_order_acquire))
                {
                    RestoreNativePlayerTaskControl();
                    cjai::LogRuntime("FAM2 paired interaction completed. Manual player control remains active.");
                    ReleaseGangGreetingTracking();
                }
                else if (IsPlayerEligibleForWander(ped) && StartNativeWander(ped))
                {
                    cjai::LogRuntime("FAM2 paired interaction completed. CJ resumed independent native Grove Street gang wandering.");
                    ReleaseGangGreetingTracking();
                }
                else
                {
                    gTaskRetryFrames = 30;
                    cjai::LogRuntime("FAM2 paired interaction completed. Native gang wandering will retry when the player task slot is available.");
                    ReleaseGangGreetingTracking();
                }
            }
            else if (--gGangGreetingTrackingFrames == 0)
            {
                cjai::LogRuntime("FAM2 paired interaction timed out. Clearing its native events and restoring gang wandering.");
                ClearNativeGangGreeting();
                gGangGreetingCooldownFrames = kGangGreetingCooldownFrames;
                gWanderTask = nullptr;
                gWanderPed = ped;
                gWanderStarted = false;
                gWanderSuppressed = false;
                if (gManualControlEnabled.load(std::memory_order_acquire))
                    RestoreNativePlayerTaskControl();
                else if (IsPlayerEligibleForWander(ped))
                    StartNativeWander(ped);
            }
        }
        else if (gGangGreetingTrackingFrames > 0)
        {
            --gGangGreetingTrackingFrames;
            if (gGangGreetingTrackingFrames == 0)
                ReleaseGangGreetingTracking();
        }

        if (!ped || cjai::GetState() != cjai::State::Requested ||
            ReadField<uint16_t>(ped, kPedModelIndexOffset) != kFam2ModelId)
        {
            gGangGreetingCooldownFrames = 0;
            gGangGreetingRetryFrames = 0;
            gGangHangoutCooldownFrames = 0;
            gGangHangoutScanRetryFrames = 0;
            gGangGroupJoinRetryFrames = 0;
            return;
        }

        if (gGangGroupLeaveRequested.load(std::memory_order_acquire))
        {
            if (!gGangGroup)
            {
                gGangGroupLeaveRequested.store(false, std::memory_order_release);
            }
            else if (IsPlayerEligibleForWander(ped))
            {
                gGangGroupLeaveRequested.store(false, std::memory_order_release);
                ReleaseGangGroupMembership(ped, true);
                gWanderTask = nullptr;
                gWanderPed = ped;
                gWanderStarted = false;
                gWanderSuppressed = false;
                gTaskRetryFrames = 0;
                if (!gManualControlEnabled.load(std::memory_order_acquire) && !StartNativeWander(ped))
                    gTaskRetryFrames = 30U;
                RestoreNativePlayerTaskControl();
                cjai::LogRuntime(gManualControlEnabled.load(std::memory_order_acquire)
                    ? "FAM2 manually left the Grove Street group. Manual player control remains active."
                    : "FAM2 manually left the Grove Street group. Independent native gang wandering resumed.");
                return;
            }
        }

        if (gGangGroupExitPending || (gGangGroup && !IsGroupMember(gGangGroup, ped)))
        {
            ReleaseGangGroupMembership(ped, true);
            gWanderTask = nullptr;
            gWanderPed = ped;
            gWanderStarted = false;
            gWanderSuppressed = false;
            gTaskRetryFrames = 0;
            if (!gManualControlEnabled.load(std::memory_order_acquire) && !StartNativeWander(ped))
                gTaskRetryFrames = 30U;
            RestoreNativePlayerTaskControl();
            cjai::LogRuntime(gManualControlEnabled.load(std::memory_order_acquire)
                ? "FAM2 left the ambient Grove Street group safely. Manual player control remains active."
                : "FAM2 left the ambient Grove Street group safely. Ordinary gang wandering will resume.");
            return;
        }

        const int requestedAction = gPendingGangAction.load(std::memory_order_acquire);
        if (requestedAction != 0 && IsPlayerEligibleForWander(ped) &&
            gGangGreetingTrackingFrames == 0 && !HasAnyPartnerInteraction(ped))
        {
            gPendingGangAction.store(0, std::memory_order_release);
            bool actionStarted = false;
            if (requestedAction == static_cast<int>(cjai::GangAction::Greet) ||
                requestedAction == static_cast<int>(cjai::GangAction::Talk))
            {
                void* partner = FindNearbyGroveStreetPed(ped);
                if (partner)
                {
                    actionStarted = requestedAction == static_cast<int>(cjai::GangAction::Greet)
                        ? StartNativeGangGreeting(ped, partner)
                        : StartNativeGangChat(ped, partner);
                }
                else
                {
                    cjai::LogRuntime(requestedAction == static_cast<int>(cjai::GangAction::Greet)
                        ? "FAM2 GREET requested, but no available Grove Street member is nearby."
                        : "FAM2 TALK requested, but no available Grove Street member is nearby.");
                }
            }
            else if (requestedAction == static_cast<int>(cjai::GangAction::GangSign))
            {
                EnsureGangAnimationBlock();
                actionStarted = StartNativeGangHandSignal(ped);
                if (!actionStarted)
                    cjai::LogRuntime("FAM2 GANG SIGNS requested, but the native animation slot or gang animation block is not ready.");
            }
            else if (requestedAction == static_cast<int>(cjai::GangAction::Smoke) ||
                     requestedAction == static_cast<int>(cjai::GangAction::Drink))
            {
                const bool cigarette = requestedAction == static_cast<int>(cjai::GangAction::Smoke);
                const bool enabled = cigarette
                    ? gGangCigaretteEnabled.load(std::memory_order_acquire)
                    : gGangBeerEnabled.load(std::memory_order_acquire);
                if (!enabled)
                {
                    cjai::LogRuntime(cigarette
                        ? "FAM2 SMOKE requires CIGAR to be ON."
                        : "FAM2 DRINK requires BEER to be ON.");
                }
                else if (EnsureGangAnimationBlock())
                {
                    ResolveGangPropModels();
                    const uint16_t modelId = cigarette ? gGangSmokeModelId : gGangDrinkModelId;
                    const bool validModel = modelId != 0xFFFFU;
                    void* held = validModel ? CreateGangPropForPed(ped, modelId, true) : nullptr;
                    if (held)
                    {
                        void* holdingTask = gGetHoldingTask ? gGetHoldingTask(ped) : nullptr;
                        if (holdingTask && gHoldEntityPlayAnim)
                            gHoldEntityPlayAnim(holdingTask,
                                cigarette ? kGangSmokeAnimation : kGangDrinkAnimation,
                                kGangAnimationGroup);
                        actionStarted = true;
                        cjai::LogRuntime(cigarette
                            ? "FAM2 native cigarette prop action started."
                            : "FAM2 native beer prop action started.");
                    }
                }
            }
            else if (requestedAction == static_cast<int>(cjai::GangAction::HangOut))
            {
                Vec3 groupCenter{};
                int groupMembers = 0;
                if (FindNearbyGangHangoutCenter(ped, &groupCenter, &groupMembers))
                    actionStarted = StartNativeGangHangoutApproach(ped, groupCenter, groupMembers);
                if (!actionStarted)
                    cjai::LogRuntime("FAM2 HANG OUT requested, but no nearby Grove Street cluster needs an approach.");
            }
            cjai::LogRuntimef("FAM2 manual gang action %d: %s.",
                requestedAction, actionStarted ? "started" : "not started");
        }

        // Group ambient behavior is handled by UpdateNativeGangGroupAmbient.
        // Manual social and gesture requests above remain available while joined.
        if (gGangGroup)
        {
            gGangGroupJoinRequested.store(false, std::memory_order_release);
            // Group membership must never disable the player's movement
            // controller. Social and ambient gang behaviors use secondary
            // animations, while primary movement remains player-owned.
            if (gManualControlEnabled.load(std::memory_order_acquire))
                RestoreNativePlayerTaskControl();
            return;
        }

        const bool manualControl = gManualControlEnabled.load(std::memory_order_acquire);
        if (!gGangWanderConstructor || !gGangWanderVtable ||
            (!manualControl && (!gWanderTask || gWanderPed != ped)) ||
            !IsPlayerEligibleForWander(ped))
            return;

        if (gCutsceneRunning && *gCutsceneRunning != 0U)
            return;

        void* taskManager = TaskManager(PedIntelligence(ped));
        if (!taskManager)
            return;
        void* currentTask = CurrentPrimaryTask(taskManager);
        if (manualControl)
        {
            if (currentTask && NativeTaskType(currentTask) != kTaskSimplePlayerOnFoot)
                return;
        }
        else if (currentTask != gWanderTask)
        {
            return;
        }

        if (HasAnyPartnerInteraction(ped))
            return;

        // The player mission group remains untouched. Joining a Grove Street
        // group is explicit and never starts a BeInGroup follow task.
        if (!gPlayerMissionGroupDiagnosticLogged && gGetPedsGroup)
        {
            void* playerGroup = gGetPedsGroup(ped);
            if (playerGroup)
            {
                cjai::LogRuntime("FAM2 group safety: player mission group remains intact. Grove Street membership keeps independent native gang wandering.");
                gPlayerMissionGroupDiagnosticLogged = true;
            }
        }

        if (gGangGroupJoinRequested.load(std::memory_order_acquire))
        {
            if (gGangGroupJoinRetryFrames > 0)
                --gGangGroupJoinRetryFrames;
            if (gGangGroupJoinRetryFrames == 0)
            {
                gGangGroupJoinRetryFrames = 120U;
                if (TryJoinNearbyNativeGangGroup(ped))
                    return;
            }
        }

        // Manual mode keeps random primary-task changes out of the player's
        // way. Group ambient gestures are handled by the group-specific path.
        if (manualControl)
            return;

        if (gGangHangoutCooldownFrames > 0)
            --gGangHangoutCooldownFrames;
        if (gGangHangoutScanRetryFrames > 0)
            --gGangHangoutScanRetryFrames;
        if (gGangHangoutCooldownFrames == 0 && gGangHangoutScanRetryFrames == 0 &&
            gGoToPointConstructor && gGoToPointVtable &&
            gWanderTask && gWanderPed == ped)
        {
            gGangHangoutScanRetryFrames = 120U;
            Vec3 groupCenter{};
            int groupMembers = 0;
            if (FindNearbyGangHangoutCenter(ped, &groupCenter, &groupMembers) &&
                DistanceSquared(PedPosition(ped), groupCenter) >
                    kGangHangoutArrivalRadius * kGangHangoutArrivalRadius &&
                StartNativeGangHangoutApproach(ped, groupCenter, groupMembers))
                return;
        }

        if (gGangGreetingCooldownFrames > 0)
        {
            --gGangGreetingCooldownFrames;
            return;
        }

        if (!gEventConstructor || !gPartnerEventDestructor ||
            !gPartnerEventVtable || !gEventGroupAdd ||
            !gEventGroupRemove || !gRegisterReference ||
            !gIsPedPointerValid || !gFindTaskByType ||
            !gEventGroupHasEvent || !gCleanUpOldReference)
            return;

        if (gGangGreetingRetryFrames > 0)
        {
            --gGangGreetingRetryFrames;
            return;
        }

        gGangGreetingRetryFrames = kGangGreetingRetryFrames;
        void* gangPed = FindNearbyGroveStreetPed(ped);
        if (!gangPed)
            return;

        const bool startConversation = (gGangInteractionCycle++ % 3U) == 2U;
        const bool started = startConversation
            ? StartNativeGangChat(ped, gangPed)
            : StartNativeGangGreeting(ped, gangPed);
        if (started)
        {
            gGangGreetingCooldownFrames = startConversation
                ? kGangGreetingCooldownFrames * 2U
                : kGangGreetingCooldownFrames;
            gGangGreetingRetryFrames = 0;
        }
        else
        {
            gGangGreetingCooldownFrames = 300;
        }
    }

    void OnPedGroupProcess(void* group)
    {
        if (gReady.load(std::memory_order_acquire) && group && group == gGangGroup)
        {
            void* currentLeader = ReadField<void*>(group, kGroupLeaderOffset);
            if (IsValidGroveStreetLeader(currentLeader))
            {
                if (currentLeader != gGangGroupLeader)
                {
                    if (gGangGroupLeader && gCleanUpOldReference)
                        gCleanUpOldReference(gGangGroupLeader,
                            reinterpret_cast<void**>(&gGangGroupLeader));
                    gGangGroupLeader = currentLeader;
                    if (gRegisterReference)
                        gRegisterReference(currentLeader,
                            reinterpret_cast<void**>(&gGangGroupLeader));
                    cjai::LogRuntime("FAM2 group leader changed or became invalid. A valid Grove Street replacement was accepted, so CJ remains in the same group.");
                }
            }
            else
            {
                // Temporarily remove CJ before native leader succession so GTA
                // cannot promote the player. Rejoin after GTA appoints a valid
                // Grove Street replacement. If no replacement exists, the group
                // is genuinely disbanded and normal cleanup handles the exit.
                void* playerPed = gFindPlayerPed ? gFindPlayerPed(-1) : nullptr;
                RemovePlayerFromTrackedGroup(playerPed);
                gGangGroupExitPending = true;
                if (gGangGroupOriginalCreatedBy >= 0)
                    *reinterpret_cast<int8_t*>(static_cast<uint8_t*>(group) + kGroupCreatedByOffset) =
                        gGangGroupOriginalCreatedBy;
                if (gOriginalGroupProcess)
                    gOriginalGroupProcess(group);
                void* replacementLeader = ReadField<void*>(group, kGroupLeaderOffset);
                if (playerPed && IsPlayerEligibleForWander(playerPed) &&
                    IsValidGroveStreetLeader(replacementLeader) && gAddGroupFollower)
                {
                    gAddGroupFollower(GroupMembership(group), playerPed);
                    if (IsGroupMember(group, playerPed))
                    {
                        if (gGangGroupLeader && gCleanUpOldReference)
                            gCleanUpOldReference(gGangGroupLeader,
                                reinterpret_cast<void**>(&gGangGroupLeader));
                        gGangGroupLeader = replacementLeader;
                        if (gRegisterReference)
                            gRegisterReference(replacementLeader,
                                reinterpret_cast<void**>(&gGangGroupLeader));
                        gGangGroupExitPending = false;
                        gOriginalGroupProcess(group);
                        if (gGangGroupOriginalCreatedBy == kRandomGroup)
                            *reinterpret_cast<int8_t*>(static_cast<uint8_t*>(group) + kGroupCreatedByOffset) = 1;
                        cjai::LogRuntime("FAM2 stayed with the Grove Street group after GTA selected a replacement leader.");
                        return;
                    }
                }
                if (gGangGroupLeader && gCleanUpOldReference)
                    gCleanUpOldReference(gGangGroupLeader,
                        reinterpret_cast<void**>(&gGangGroupLeader));
                gGangGroupLeader = nullptr;
                cjai::LogRuntime("FAM2 Grove Street group has no valid replacement leader. The group is disbanded.");
                return;
            }
        }
        if (gOriginalGroupProcess)
            gOriginalGroupProcess(group);
    }

    void OnPedIntelligenceProcess(void* intelligence)
    {
        if (!gProcessHookLogged && intelligence)
        {
            gProcessHookLogged = true;
            cjai::LogRuntime("CPedIntelligence::Process hook is receiving game-thread calls.");
        }

        void* playerPed = nullptr;
        if (gReady.load(std::memory_order_acquire) && intelligence && gFindPlayerPed)
        {
            // CPedIntelligence::Process runs on the game thread for each ped.
            // Compare its owner with CJ so this hook does not steer ambient peds.
            void* ped = gFindPlayerPed(-1);
            if (ped && PedIntelligence(ped) == intelligence)
            {
                playerPed = ped;
                if (!gPlayerProcessLogged)
                {
                    gPlayerProcessLogged = true;
                    cjai::LogRuntime("CJ player intelligence matched. Native AI update loop is active.");
                }
                cjai::SetCrashStage(19);
                UpdateNativeGangAwarenessProfile(ped);
                UpdateNativeWander(ped);
            }
        }

        if (gOriginalPedIntelligenceProcess)
            gOriginalPedIntelligenceProcess(intelligence);

        // Read the player's native nearby-ped scanner after GTA updates it.
        // This leaves the scanner's own storage and timing untouched.
        if (playerPed && gReady.load(std::memory_order_acquire))
        {
            UpdateNativeGangRecognition(playerPed);
            UpdateNativeAwareness(playerPed);
            // Evaluate immediate weapon threats before the gang combat AI so
            // unarmed CJ can surrender or flee instead of initiating a fight.
            UpdateNativeFear(playerPed);
            UpdateNativeRecognitionTerritoryCombat(playerPed);
            UpdateGangInteraction(playerPed);
            UpdateNativeGangAmbient(playerPed);
        }
    }
}

namespace cjai
{
    bool InitializeGameBackend()
    {
        if (gReady.load(std::memory_order_acquire))
            return true;

#if !defined(__aarch64__)
        if (logger)
            logger->Error("CJ AI native pedestrian tasks require the arm64-v8a GTA SA 2.11.311 game.");
        cjai::LogRuntime("ERROR: Native pedestrian backend requires arm64-v8a.");
        return false;
#else
        const uintptr_t gameLibrary = aml ? aml->GetLib("libGame.so") : 0;
        if (!gameLibrary)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            cjai::LogRuntime("ERROR: Backend could not find libGame.so.");
            return false;
        }

        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gGetPedTypeFlag = reinterpret_cast<GetPedTypeFlagFn>(
            aml->GetSym(gameLibrary, "_ZN8CPedType10GetPedFlagEi"));
        gGetAcquaintances = reinterpret_cast<GetAcquaintancesFn>(
            aml->GetSym(gameLibrary, "_ZNK13CAcquaintance16GetAcquaintancesEi"));
        gSetAsAcquaintance = reinterpret_cast<SetAsAcquaintanceFn>(
            aml->GetSym(gameLibrary, "_ZN13CAcquaintance17SetAsAcquaintanceEij"));
        gClearAsAcquaintance = reinterpret_cast<ClearAsAcquaintanceFn>(
            aml->GetSym(gameLibrary, "_ZN13CAcquaintance19ClearAsAcquaintanceEij"));
        gGetTaskUseGun = reinterpret_cast<GetTaskUseGunFn>(
            aml->GetSym(gameLibrary, "_ZNK16CPedIntelligence13GetTaskUseGunEv"));
        gGetFirstAssocGroup = reinterpret_cast<GetFirstAssocGroupFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager18GetFirstAssocGroupEPKc"));
        gGetAnimAssociationByName = reinterpret_cast<GetAnimAssociationByNameFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager18GetAnimAssociationEiPKc"));
        gVehicleIsDriver = reinterpret_cast<VehicleIsDriverFn>(
            aml->GetSym(gameLibrary, "_ZNK8CVehicle8IsDriverEPK4CPed"));
        gRemoveWeaponWhenEnteringVehicle = reinterpret_cast<PedVehicleWeaponFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed31RemoveWeaponWhenEnteringVehicleEi"));
        gReplaceWeaponWhenExitingVehicle = reinterpret_cast<PedRestoreVehicleWeaponFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed31ReplaceWeaponWhenExitingVehicleEv"));
        cjai::LogRuntimef("Native vehicle weapon handling: hide=%s restore=%s.",
            gRemoveWeaponWhenEnteringVehicle ? "OK" : "MISSING",
            gReplaceWeaponWhenExitingVehicle ? "OK" : "MISSING");
        // Native constructor order is (CVehicle*, uint32 targetDoor, uint32 timeMs, bool).
        gPassengerEnterConstructor = reinterpret_cast<PassengerEnterConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN36CTaskComplexEnterCarAsPassengerTimedC2EP8CVehicleiib"));
        if (!gPassengerEnterConstructor)
            gPassengerEnterConstructor = reinterpret_cast<PassengerEnterConstructorFn>(
                aml->GetSym(gameLibrary, "_ZN36CTaskComplexEnterCarAsPassengerTimedC1EP8CVehicleiib"));
        gPassengerEnterVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV36CTaskComplexEnterCarAsPassengerTimed"));
        gVehicleCanPedLeanOut = reinterpret_cast<VehicleCanPedLeanOutFn>(
            aml->GetSym(gameLibrary, "_ZNK8CVehicle13CanPedLeanOutEP4CPed"));
        gKillPedTaskConstructor = reinterpret_cast<KillPedTaskConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN25CTaskComplexKillPedOnFootC2EP4CPedijjji"));
        if (!gKillPedTaskConstructor)
            gKillPedTaskConstructor = reinterpret_cast<KillPedTaskConstructorFn>(
                aml->GetSym(gameLibrary, "_ZN25CTaskComplexKillPedOnFootC1EP4CPedijjji"));
        gKillPedTaskVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV25CTaskComplexKillPedOnFoot"));
        // The enum's actual type name is eDuckControlTypes (plural) and its
        // underlying ABI type is uint8_t. The old singular symbol never resolves.
        gDuckTaskConstructor = reinterpret_cast<DuckTaskConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN15CTaskSimpleDuckC2E17eDuckControlTypests"));
        if (!gDuckTaskConstructor)
            gDuckTaskConstructor = reinterpret_cast<DuckTaskConstructorFn>(
                aml->GetSym(gameLibrary, "_ZN15CTaskSimpleDuckC1E17eDuckControlTypests"));
        gDuckTaskVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV15CTaskSimpleDuck"));
        gGetZoneInfo = reinterpret_cast<GetZoneInfoFn>(
            aml->GetSym(gameLibrary, "_ZN9CTheZones11GetZoneInfoEPK7CVectorPP5CZone"));
        gVehicleDriveWanderConstructor = reinterpret_cast<VehicleDriveWanderConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN26CTaskComplexCarDriveWanderC2EP8CVehicleif"));
        if (!gVehicleDriveWanderConstructor)
            gVehicleDriveWanderConstructor = reinterpret_cast<VehicleDriveWanderConstructorFn>(
                aml->GetSym(gameLibrary, "_ZN26CTaskComplexCarDriveWanderC1EP8CVehicleif"));
        gVehicleDriveWanderVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV26CTaskComplexCarDriveWander"));
        gGetPad = reinterpret_cast<GetPadFn>(
            aml->GetSym(gameLibrary, "_ZN4CPad6GetPadEi"));
        void* lookLeft = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad11GetLookLeftEb"));
        void* lookRight = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad12GetLookRightEb"));
        void* lookBehindCar = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad19GetLookBehindForCarEv"));
        void* lookBehindPed = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad19GetLookBehindForPedEv"));
        void* lookLeftRight = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad19LookAroundLeftRightEv"));
        void* lookUpDown = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN4CPad16LookAroundUpDownEv"));
        void* weaponFire = reinterpret_cast<void*>(aml->GetSym(
            gameLibrary, "_ZN7CWeapon4FireEP7CEntityP7CVectorS3_S1_S3_S3_"));
        void* crimeReport = reinterpret_cast<void*>(aml->GetSym(
            gameLibrary, "_ZN6CCrime11ReportCrimeE10eCrimeTypeP7CEntityP4CPed"));
        const bool crimeReportHooked = crimeReport &&
            aml->Hook(crimeReport, reinterpret_cast<void*>(&HookCrimeReport),
                      reinterpret_cast<void**>(&gOriginalCrimeReport)) && gOriginalCrimeReport;
        cjai::LogRuntimef("Native crime-report diagnostics: %s. Passenger-related wanted-level reports can now be identified by crime_type.",
            crimeReportHooked ? "HOOK INSTALLED" : "UNAVAILABLE");
        void* setWantedLevelNoDrop = reinterpret_cast<void*>(aml->GetSym(
            gameLibrary, "_ZN7CWanted20SetWantedLevelNoDropE12eWantedLevel"));
        const bool wantedLevelHooked = setWantedLevelNoDrop &&
            aml->Hook(setWantedLevelNoDrop, reinterpret_cast<void*>(&HookSetWantedLevelNoDrop),
                      reinterpret_cast<void**>(&gOriginalSetWantedLevelNoDrop)) &&
            gOriginalSetWantedLevelNoDrop;
        cjai::LogRuntimef("Native wanted-level diagnostics: %s. Every GTA wanted-level increase request is logged with CJ's vehicle seat state.",
            wantedLevelHooked ? "HOOK INSTALLED" : "UNAVAILABLE");
        if (weaponFire && aml->Hook(weaponFire, reinterpret_cast<void*>(&HookWeaponFire),
                                    reinterpret_cast<void**>(&gOriginalWeaponFire)) && gOriginalWeaponFire)
            cjai::LogRuntime("Fear AI: native CWeapon::Fire hook installed for gunshot awareness.");
        else
            cjai::LogRuntime("WARNING: Fear AI gunshot hook unavailable. Gunpoint detection remains enabled.");

        const bool cameraLookLeftHooked = lookLeft &&
            aml->Hook(lookLeft, reinterpret_cast<void*>(&HookPadGetLookLeft),
                      reinterpret_cast<void**>(&gOriginalPadGetLookLeft)) && gOriginalPadGetLookLeft;
        const bool cameraLookRightHooked = lookRight &&
            aml->Hook(lookRight, reinterpret_cast<void*>(&HookPadGetLookRight),
                      reinterpret_cast<void**>(&gOriginalPadGetLookRight)) && gOriginalPadGetLookRight;
        const bool cameraLookBehindCarHooked = lookBehindCar &&
            aml->Hook(lookBehindCar, reinterpret_cast<void*>(&HookPadGetLookBehindCar),
                      reinterpret_cast<void**>(&gOriginalPadGetLookBehindCar)) && gOriginalPadGetLookBehindCar;
        const bool cameraLookBehindPedHooked = lookBehindPed &&
            aml->Hook(lookBehindPed, reinterpret_cast<void*>(&HookPadGetLookBehindPed),
                      reinterpret_cast<void**>(&gOriginalPadGetLookBehindPed)) && gOriginalPadGetLookBehindPed;
        const bool cameraLookAxisHooked = lookLeftRight &&
            aml->Hook(lookLeftRight, reinterpret_cast<void*>(&HookPadGetLookLeftRight),
                      reinterpret_cast<void**>(&gOriginalPadGetLookLeftRight)) && gOriginalPadGetLookLeftRight;
        const bool cameraLookVerticalAxisHooked = lookUpDown &&
            aml->Hook(lookUpDown, reinterpret_cast<void*>(&HookPadGetLookUpDown),
                      reinterpret_cast<void**>(&gOriginalPadGetLookUpDown)) && gOriginalPadGetLookUpDown;
        cjai::LogRuntimef("Camera input passthrough hooks: look_left=%s look_right=%s look_behind_car=%s look_behind_ped=%s look_horizontal=%s look_vertical=%s",
            cameraLookLeftHooked ? "OK" : "MISSING",
            cameraLookRightHooked ? "OK" : "MISSING",
            cameraLookBehindCarHooked ? "OK" : "MISSING",
            cameraLookBehindPedHooked ? "OK" : "MISSING",
            cameraLookAxisHooked ? "OK" : "MISSING",
            cameraLookVerticalAxisHooked ? "OK" : "MISSING");
        gCameraInputPassthroughReady = cameraLookLeftHooked && cameraLookRightHooked &&
            cameraLookBehindCarHooked && cameraLookBehindPedHooked &&
            cameraLookAxisHooked && cameraLookVerticalAxisHooked;
        cjai::LogRuntime(gCameraInputPassthroughReady
            ? "Camera input passthrough is ready. CJ AI can lock movement while preserving camera look."
            : "WARNING: Camera input passthrough is incomplete. CJ AI will leave the player-control lock disabled to preserve camera movement.");
        gGetPedByRef = reinterpret_cast<GetPedByRefFn>(
            aml->GetSym(gameLibrary, "_ZN6CPools6GetPedEi"));
        gPedPoolPointerAddress = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN6CPools11ms_pPedPoolE"));
        gCutsceneRunning = reinterpret_cast<const uint8_t*>(
            aml->GetSym(gameLibrary, "_ZN12CCutsceneMgr10ms_runningE"));
        gTaskNew = reinterpret_cast<TaskNewFn>(
            aml->GetSym(gameLibrary, "_ZN5CTasknwEm"));
        gSetTaskSecondary = reinterpret_cast<SetTaskSecondaryFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager16SetTaskSecondaryEP5CTaski"));
        gGetTaskSecondary = reinterpret_cast<GetTaskSecondaryFn>(
            aml->GetSym(gameLibrary, "_ZNK12CTaskManager16GetTaskSecondaryEi"));
        gRunAnimConstructor = reinterpret_cast<RunAnimConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN18CTaskSimpleRunAnimC2E12AssocGroupId11AnimationIdfb"));
        gRunAnimVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV18CTaskSimpleRunAnim"));
        gHandSignalConstructor = reinterpret_cast<HandSignalConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN30CTaskComplexPlayHandSignalAnimC2E11AnimationIdf"));
        gHandSignalVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV30CTaskComplexPlayHandSignalAnim"));
        // g_ikChainMan is an unmangled global object in the game library.
        // Keep the mangled lookup as a fallback for toolchain variants.
        gIkChainManager = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "g_ikChainMan"));
        if (!gIkChainManager)
            gIkChainManager = reinterpret_cast<void*>(
                aml->GetSym(gameLibrary, "_Z12g_ikChainMan"));
        gIkPointArm = reinterpret_cast<IkPointArmFn>(
            aml->GetSym(gameLibrary, "_ZN16IKChainManager_c8PointArmEPciP4CPedP7CEntityiP5RwV3dfif"));
        gIkAbortPointArm = reinterpret_cast<IkAbortPointArmFn>(
            aml->GetSym(gameLibrary, "_ZN16IKChainManager_c13AbortPointArmEiP4CPedi"));
        gIkIsArmPointing = reinterpret_cast<IkIsArmPointingFn>(
            aml->GetSym(gameLibrary, "_ZN16IKChainManager_c13IsArmPointingEiP4CPed"));
        gChatEventDestructor = reinterpret_cast<PartnerEventDestructorFn>(
            aml->GetSym(gameLibrary, "_ZN17CEventChatPartnerD2Ev"));
        gChatEventVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV17CEventChatPartner"));
        gModelInfoGetUInt16 = reinterpret_cast<ModelInfoGetUInt16Fn>(
            aml->GetSym(gameLibrary, "_ZN10CModelInfo18GetModelInfoUInt16EPKcPt"));
        gGiveObjectToPedToHold = reinterpret_cast<GiveObjectToPedToHoldFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed21GiveObjectToPedToHoldEih"));
        gGetHoldingTask = reinterpret_cast<GetHoldingTaskFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed14GetHoldingTaskEv"));
        gGetHeldEntity = reinterpret_cast<GetHeldEntityFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed29GetEntityThatThisPedIsHoldingEv"));
        gHoldEntityPlayAnim = reinterpret_cast<HoldEntityPlayAnimFn>(
            aml->GetSym(gameLibrary, "_ZN21CTaskSimpleHoldEntity8PlayAnimE11AnimationId12AssocGroupId"));
        gDropHeldEntity = reinterpret_cast<DropHeldEntityFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed30DropEntityThatThisPedIsHoldingEh"));
        gIsPlayingHandSignal = reinterpret_cast<IsPlayingHandSignalFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed19IsPlayingHandSignalEv"));
        gPedSay = reinterpret_cast<PedSayFn>(
            aml->GetSym(gameLibrary, "_ZN4CPed3SayEtjfbbb"));
        if (!gPedSay)
            gPedSay = reinterpret_cast<PedSayFn>(
                aml->GetSym(gameLibrary, "_ZN4CPed3SayEtjfhhh"));
        gAnimBlockIndex = reinterpret_cast<AnimBlockIndexFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager22GetAnimationBlockIndexEPKc"));
        gAnimBlockGet = reinterpret_cast<AnimBlockGetFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager17GetAnimationBlockEPKc"));
        gAddAnimBlockRef = reinterpret_cast<AnimBlockRefFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager15AddAnimBlockRefEi"));
        gRemoveAnimBlockRef = reinterpret_cast<AnimBlockRefFn>(
            aml->GetSym(gameLibrary, "_ZN12CAnimManager18RemoveAnimBlockRefEi"));
        gStreamingRequestModel = reinterpret_cast<StreamingRequestModelFn>(
            aml->GetSym(gameLibrary, "_ZN10CStreaming12RequestModelEii"));
        // CTaskComplexWanderStandard inherits the base constructor. Resolve
        // CTaskComplexWander(int, unsigned char, bool, float), then install the
        // standard task's own vtable after construction.
        const char* wanderConstructorSymbol = nullptr;
        const char* wanderConstructorCandidates[] = {
            "_ZN18CTaskComplexWanderC2Eihbf",
            "_ZN18CTaskComplexWanderC1Eihbf"
        };
        for (const char* candidate : wanderConstructorCandidates)
        {
            void* symbol = reinterpret_cast<void*>(aml->GetSym(gameLibrary, candidate));
            if (symbol)
            {
                gWanderStandardConstructor =
                    reinterpret_cast<WanderStandardConstructorFn>(symbol);
                wanderConstructorSymbol = candidate;
                break;
            }
        }
        cjai::LogRuntimef("Wander constructor lookup: %s",
            wanderConstructorSymbol ? wanderConstructorSymbol : "no supported constructor symbol found");
        gWanderStandardVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV26CTaskComplexWanderStandard"));
        gSetTask = reinterpret_cast<SetTaskFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager7SetTaskEP5CTaskib"));

        // Native paired gang greetings. These are optional so missing event
        // symbols never disable the already-working wander backend.
        gEventConstructor = reinterpret_cast<EventConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN6CEventC2Ev"));
        gPartnerEventDestructor = reinterpret_cast<PartnerEventDestructorFn>(
            aml->GetSym(gameLibrary, "_ZN23CEventCreatePartnerTaskD2Ev"));
        gPartnerEventVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV23CEventCreatePartnerTask"));
        gEventGroupAdd = reinterpret_cast<EventGroupAddFn>(
            aml->GetSym(gameLibrary, "_ZN11CEventGroup3AddER6CEventb"));
        gEventGroupRemove = reinterpret_cast<EventGroupRemoveFn>(
            aml->GetSym(gameLibrary, "_ZN11CEventGroup6RemoveEP6CEvent"));
        gRegisterReference = reinterpret_cast<RegisterReferenceFn>(
            aml->GetSym(gameLibrary, "_ZN7CEntity17RegisterReferenceEPPS_"));
        gIsPedPointerValid = reinterpret_cast<IsPedPointerValidFn>(
            aml->GetSym(gameLibrary, "_Z17IsPedPointerValidP4CPed"));
        gFindTaskByType = reinterpret_cast<FindTaskByTypeFn>(
            aml->GetSym(gameLibrary, "_ZNK12CTaskManager14FindTaskByTypeEii"));
        gEventGroupHasEvent = reinterpret_cast<EventGroupHasEventFn>(
            aml->GetSym(gameLibrary, "_ZNK11CEventGroup8HasEventEPK6CEvent"));
        gCleanUpOldReference = reinterpret_cast<CleanUpOldReferenceFn>(
            aml->GetSym(gameLibrary, "_ZN7CEntity19CleanUpOldReferenceEPPS_"));

        // The 2.11.311 reference constructor is
        // CTaskComplexWanderGang(int, unsigned char, int, bool, float).
        const char* gangWanderConstructorSymbol = nullptr;
        const char* gangWanderConstructorCandidates[] = {
            "_ZN22CTaskComplexWanderGangC2Eihibf",
            "_ZN22CTaskComplexWanderGangC1Eihibf"
        };
        for (const char* candidate : gangWanderConstructorCandidates)
        {
            void* symbol = reinterpret_cast<void*>(aml->GetSym(gameLibrary, candidate));
            if (symbol)
            {
                gGangWanderConstructor = reinterpret_cast<GangWanderConstructorFn>(symbol);
                gangWanderConstructorSymbol = candidate;
                break;
            }
        }
        gGangWanderVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV22CTaskComplexWanderGang"));
        cjai::LogRuntimef("FAM2 ordinary gang-wander constructor lookup: %s",
            gangWanderConstructorSymbol ? gangWanderConstructorSymbol : "no supported constructor symbol found");
        gGoToPointConstructor = reinterpret_cast<GoToPointConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN34CTaskComplexGoToPointAndStandStillC2EiRK7CVectorffbb"));
        if (!gGoToPointConstructor)
            gGoToPointConstructor = reinterpret_cast<GoToPointConstructorFn>(
                aml->GetSym(gameLibrary, "_ZN34CTaskComplexGoToPointAndStandStillC1EiRK7CVectorffbb"));
        gGoToPointVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV34CTaskComplexGoToPointAndStandStill"));
        cjai::LogRuntimef("FAM2 native hangout approach symbols: goto_ctor=%s goto_vtable=%s task_size=0x%zx",
            gGoToPointConstructor ? "OK" : "MISSING",
            gGoToPointVtable ? "OK" : "MISSING", kGoToPointTaskSize);

        const char* beInGroupConstructorCandidates[] = {
            "_ZN21CTaskComplexBeInGroupC2Eib",
            "_ZN21CTaskComplexBeInGroupC1Eib"
        };
        for (const char* candidate : beInGroupConstructorCandidates)
        {
            void* symbol = reinterpret_cast<void*>(aml->GetSym(gameLibrary, candidate));
            if (symbol)
            {
                gBeInGroupConstructor = reinterpret_cast<BeInGroupConstructorFn>(symbol);
                break;
            }
        }
        gBeInGroupVtable = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZTV21CTaskComplexBeInGroup"));
        gGetPedsGroup = reinterpret_cast<GetPedsGroupFn>(aml->GetSym(gameLibrary, "_ZN10CPedGroups12GetPedsGroupEPK4CPed"));
        gGetGroupId = reinterpret_cast<GetGroupIdFn>(aml->GetSym(gameLibrary, "_ZN10CPedGroups10GetGroupIdEP9CPedGroup"));
        gAddGroupFollower = reinterpret_cast<AddGroupFollowerFn>(aml->GetSym(gameLibrary, "_ZN19CPedGroupMembership11AddFollowerEP4CPed"));
        gRemoveGroupMember = reinterpret_cast<RemoveGroupMemberFn>(aml->GetSym(gameLibrary, "_ZN19CPedGroupMembership12RemoveMemberEP4CPed"));
        void* groupProcess = reinterpret_cast<void*>(aml->GetSym(gameLibrary, "_ZN9CPedGroup7ProcessEv"));
        cjai::LogRuntimef(
            "FAM2 native gang recognition symbols: ped_flag=%s acquaintance_get=%s acquaintance_set=%s acquaintance_clear=%s acquaintance_offset=0x%zx",
            gGetPedTypeFlag ? "OK" : "MISSING",
            gGetAcquaintances ? "OK" : "MISSING",
            gSetAsAcquaintance ? "OK" : "MISSING",
            gClearAsAcquaintance ? "OK" : "MISSING",
            kPedAcquaintanceOffset);
        cjai::LogRuntimef("Native tactical AI symbols: kill_ped_ctor=%s kill_ped_vtable=%s retreat_goto_ctor=%s retreat_goto_vtable=%s duck_ctor=%s duck_vtable=%s",
            gKillPedTaskConstructor ? "OK" : "MISSING",
            gKillPedTaskVtable ? "OK" : "MISSING",
            gGoToPointConstructor ? "OK" : "MISSING",
            gGoToPointVtable ? "OK" : "MISSING",
            gDuckTaskConstructor ? "OK" : "MISSING",
            gDuckTaskVtable ? "OK" : "MISSING");
        cjai::LogRuntimef("Native territory lookup: CTheZones::GetZoneInfo=%s. Local gang-presence fallback remains enabled.",
            gGetZoneInfo ? "OK" : "MISSING");
        cjai::LogRuntimef("Native passenger ride symbols: passenger_array=OK@0x%zx max_seats=0x%zx enter_task_ctor=%s enter_task_vtable=%s task_size=0x%zx",
            kVehiclePassengersOffset, kVehicleMaxPassengersOffset,
            gPassengerEnterConstructor ? "OK" : "MISSING",
            gPassengerEnterVtable ? "OK" : "MISSING",
            kPassengerEnterTaskSize);
        cjai::LogRuntimef("Native vehicle AI symbols: driver_check=%s can_lean_out=%s car_wander_ctor=%s car_wander_vtable=%s task_size=0x%zx cruise_speed=%.1f", 
            gVehicleIsDriver ? "OK" : "MISSING",
            gVehicleCanPedLeanOut ? "OK" : "MISSING",
            gVehicleDriveWanderConstructor ? "OK" : "MISSING",
            gVehicleDriveWanderVtable ? "OK" : "MISSING",
            kVehicleDriveWanderTaskSize, kVehicleCruiseSpeed);
        cjai::LogRuntimef("FAM2 native group symbols: be_in_group_ctor=%s be_in_group_vtable=%s get_group=%s get_id=%s add_follower=%s remove_member=%s group_process=%s",
            gBeInGroupConstructor ? "OK" : "MISSING", gBeInGroupVtable ? "OK" : "MISSING",
            gGetPedsGroup ? "OK" : "MISSING", gGetGroupId ? "OK" : "MISSING",
            gAddGroupFollower ? "OK" : "MISSING", gRemoveGroupMember ? "OK" : "MISSING",
            groupProcess ? "OK" : "MISSING");

        void* intelligenceProcess = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN16CPedIntelligence7ProcessEv"));

        cjai::LogRuntimef("Required symbols: player=%s pad_getter=%s ped_pool=%s get_ped=%s allocator=%s wander_ctor=%s wander_vtable=%s set_task=%s intelligence_process=%s",
            gFindPlayerPed ? "OK" : "MISSING", gGetPad ? "OK" : "MISSING",
            gPedPoolPointerAddress ? "OK" : "MISSING", gGetPedByRef ? "OK" : "MISSING", gTaskNew ? "OK" : "MISSING",
            gWanderStandardConstructor ? "OK" : "MISSING", gWanderStandardVtable ? "OK" : "MISSING",
            gSetTask ? "OK" : "MISSING", intelligenceProcess ? "OK" : "MISSING");
        cjai::LogRuntimef("Optional safety symbol: cutscene_state=%s",
            gCutsceneRunning ? "OK" : "MISSING (cutscene pause unavailable)");
        cjai::LogRuntimef("FAM2 ordinary gang-wander symbols: ctor=%s vtable=%s",
            gGangWanderConstructor ? "OK" : "MISSING",
            gGangWanderVtable ? "OK" : "MISSING");
        cjai::LogRuntimef("FAM2 native pass-object IK symbols: manager=%s point_arm=%s is_arm_pointing=%s abort_point_arm=%s",
            gIkChainManager ? "OK" : "MISSING", gIkPointArm ? "OK" : "MISSING",
            gIkIsArmPointing ? "OK" : "MISSING", gIkAbortPointArm ? "OK" : "MISSING");
        cjai::LogRuntimef(
            "FAM2 native ambient symbols: secondary_set=%s secondary_get=%s talk_anim_ctor=%s talk_anim_vtable=%s hand_signal_ctor=%s hand_signal_vtable=%s chat_event_dtor=%s chat_event_vtable=%s model_lookup=%s give_prop=%s holding_task=%s held_entity=%s hold_play_anim=%s drop_prop=%s",
            gSetTaskSecondary ? "OK" : "MISSING", gGetTaskSecondary ? "OK" : "MISSING",
            gRunAnimConstructor ? "OK" : "MISSING", gRunAnimVtable ? "OK" : "MISSING",
            gHandSignalConstructor ? "OK" : "MISSING", gHandSignalVtable ? "OK" : "MISSING",
            gChatEventDestructor ? "OK" : "MISSING", gChatEventVtable ? "OK" : "MISSING",
            gModelInfoGetUInt16 ? "OK" : "MISSING", gGiveObjectToPedToHold ? "OK" : "MISSING",
            gGetHoldingTask ? "OK" : "MISSING", gGetHeldEntity ? "OK" : "MISSING",
            gHoldEntityPlayAnim ? "OK" : "MISSING", gDropHeldEntity ? "OK" : "MISSING");
        cjai::LogRuntimef("FAM2 gang animation streaming symbols: block_index=%s block_get=%s add_ref=%s remove_ref=%s request_model=%s",
            gAnimBlockIndex ? "OK" : "MISSING", gAnimBlockGet ? "OK" : "MISSING",
            gAddAnimBlockRef ? "OK" : "MISSING", gRemoveAnimBlockRef ? "OK" : "MISSING",
            gStreamingRequestModel ? "OK" : "MISSING");
        cjai::LogRuntimef("FAM2 native prop model lookup: %s",
            gModelInfoGetUInt16 ? "OK" : "MISSING");
        cjai::LogRuntimef("FAM2 native gang speech: CPed::Say=%s. Original FAM2 voice contexts are available for ambient group dialogue.",
            gPedSay ? "OK" : "MISSING");
        const bool partnerGreetingAvailable =
            gEventConstructor && gPartnerEventDestructor && gPartnerEventVtable &&
            gEventGroupAdd && gEventGroupRemove && gRegisterReference &&
            gIsPedPointerValid && gFindTaskByType &&
            gEventGroupHasEvent && gCleanUpOldReference;
        cjai::LogRuntimef(
            "FAM2 paired greeting symbols: event_ctor=%s event_dtor=%s event_vtable=%s group_add=%s group_remove=%s register_ref=%s ped_valid=%s",
            gEventConstructor ? "OK" : "MISSING",
            gPartnerEventDestructor ? "OK" : "MISSING",
            gPartnerEventVtable ? "OK" : "MISSING",
            gEventGroupAdd ? "OK" : "MISSING",
            gEventGroupRemove ? "OK" : "MISSING",
            gRegisterReference ? "OK" : "MISSING",
            gIsPedPointerValid ? "OK" : "MISSING");
        cjai::LogRuntimef(
            "FAM2 greeting cleanup symbols: find_task=%s has_event=%s cleanup_reference=%s",
            gFindTaskByType ? "OK" : "MISSING",
            gEventGroupHasEvent ? "OK" : "MISSING",
            gCleanUpOldReference ? "OK" : "MISSING");
        if (!partnerGreetingAvailable)
        {
            logger->Print(LogP_Warn, "FAM2 native paired greetings are unavailable because one or more optional event symbols could not be resolved.");
            cjai::LogRuntime("WARNING: Native FAM2 paired greetings disabled. Wander behavior remains available.");
        }

        // FAM2 uses CTaskComplexWanderGang, the ordinary gang-ped wander task.
        // It does not require a player group and never assigns gang leadership.
        const bool fam2TaskAvailable = gGangWanderConstructor && gGangWanderVtable;
        const bool standardWanderAvailable =
            gWanderStandardConstructor && gWanderStandardVtable;

        if (!gFindPlayerPed || !gGetPad || !gPedPoolPointerAddress || !gGetPedByRef ||
            !gTaskNew || !gSetTask || !intelligenceProcess ||
            (!standardWanderAvailable && !fam2TaskAvailable))
        {
            logger->Error("Required native pedestrian task symbols are incomplete. CJ AI remains disabled.");
            cjai::LogRuntime("ERROR: No supported native task constructor is available for this build.");
            return false;
        }

        // The cutscene flag is a safety enhancement, not a dependency of the
        // native task backend. SA:COOP also treats this exported global as
        // optional. UpdateNativeWander already null-checks it before reading.
        // Do not disable all autonomous control just because this one global
        // is absent from the active libGame symbol table.
        if (!gCutsceneRunning)
        {
            logger->Print(LogP_Warn, "CJ AI could not resolve the optional cutscene flag. Native task control will use GTA task ownership checks.");
            cjai::LogRuntime("WARNING: Optional cutscene flag missing. Backend can continue without direct cutscene-state polling.");
        }

        const bool groupApiAvailable = groupProcess && gGetPedsGroup && gGetGroupId &&
            gAddGroupFollower && gRemoveGroupMember;
        if (groupApiAvailable)
        {
            if (!aml->Hook(groupProcess, reinterpret_cast<void*>(&OnPedGroupProcess),
                           reinterpret_cast<void**>(&gOriginalGroupProcess)) || !gOriginalGroupProcess)
            {
                gOriginalGroupProcess = nullptr;
                cjai::LogRuntime("WARNING: CPedGroup::Process hook failed. Native group joining is disabled to protect CJ from leader promotion.");
            }
        }
        else
        {
            cjai::LogRuntime("WARNING: Native group APIs are incomplete. CJ will use ordinary gang wandering and paired greetings without joining NPC groups.");
        }

        if (!aml->Hook(intelligenceProcess,
                       reinterpret_cast<void*>(&OnPedIntelligenceProcess),
                       reinterpret_cast<void**>(&gOriginalPedIntelligenceProcess))
            || !gOriginalPedIntelligenceProcess)
        {
            logger->Error("Could not hook CPedIntelligence::Process for safe game-thread task control.");
            cjai::LogRuntime("ERROR: CPedIntelligence::Process hook installation failed.");
            return false;
        }

        gReady.store(true, std::memory_order_release);
        logger->Info("GTA 2.11.311 native pedestrian task backend initialized. Native task control uses CPad's ped-code flag without hooking SA:COOP's CPlayerPed controller.");
        cjai::LogRuntime("Backend ready. CPedIntelligence::Process hook installed for local CJ only.");
        if (gOriginalGroupProcess)
            cjai::LogRuntime("CPedGroup::Process safety hook installed to prevent CJ from becoming a gang leader.");
        if (fam2TaskAvailable)
        {
            logger->Info("FAM2 ordinary Grove Street gang-member wander task is available.");
            cjai::LogRuntime("FAM2 ordinary gang-member task support is available. CJ keeps GTA's player mission-group leadership, wanders independently, approaches Grove Street hangouts from the side, and uses paired conversations and original gang animations without joining an NPC follower chain.");
        }
        else if (standardWanderAvailable)
        {
            logger->Print(LogP_Warn, "FAM2 gang-wander task symbols unavailable. CJ AI will use standard native wandering.");
            cjai::LogRuntime("WARNING: FAM2 gang-wander task unavailable. Standard wandering fallback remains available.");
        }
        else
        {
            logger->Print(LogP_Warn, "No compatible native wander task is available.");
            cjai::LogRuntime("WARNING: No supported native wander task is available.");
        }
        return true;
#endif
    }

    void SetRideWithGroveEnabled(bool enabled)
    {
        gRideWithGroveEnabled.store(enabled, std::memory_order_release);
        LogRuntimef("Ride with Grove Street passenger option: %s", enabled ? "ENABLED" : "DISABLED");
    }

    void SetGangCigaretteEnabled(bool enabled)
    {
        gGangCigaretteEnabled.store(enabled, std::memory_order_release);
        LogRuntimef("CJ FAM2 cigarette prop: %s", enabled ? "ENABLED" : "DISABLED");
    }

    void SetGangBeerEnabled(bool enabled)
    {
        gGangBeerEnabled.store(enabled, std::memory_order_release);
        LogRuntimef("CJ FAM2 beer prop: %s", enabled ? "ENABLED" : "DISABLED");
    }

    void SetManualControlEnabled(bool enabled)
    {
        gManualControlEnabled.store(enabled, std::memory_order_release);
        LogRuntimef("FAM2 manual player control: %s", enabled ? "ENABLED" : "DISABLED");
    }

    void RequestGangAction(GangAction action)
    {
        const int value = static_cast<int>(action);
        if (value < 1 || value > 6)
            return;
        if (GetState() != State::Requested)
        {
            LogRuntime("FAM2 action ignored because CJ AI is not enabled.");
            return;
        }
        gPendingGangAction.store(value, std::memory_order_release);
        LogRuntimef("FAM2 manual gang action requested: %d.", value);
    }

    void RequestGangMovement(GangMovement movement)
    {
        const int value = static_cast<int>(movement);
        if (value < 0 || value > 2)
            return;
        if (GetState() != State::Requested)
        {
            LogRuntime("FAM2 movement preset ignored because CJ AI is not enabled.");
            return;
        }
        gManualControlEnabled.store(false, std::memory_order_release);
        gPendingGangMoveStyle.store(value, std::memory_order_release);
        LogRuntimef("FAM2 movement preset requested: %s. Manual control switched OFF.",
            value == 1 ? "RUN" : value == 2 ? "WANDER" : "WALK");
    }

    void RequestGangGroupJoin()
    {
        if (GetState() != State::Requested)
        {
            LogRuntime("FAM2 JOIN GROUP requires CJ AI to be enabled first.");
            return;
        }
        if (!gReady.load(std::memory_order_acquire) || !gOriginalGroupProcess)
        {
            LogRuntime("FAM2 JOIN GROUP request rejected because the native group safety hook is unavailable.");
            return;
        }
        gGangGroupLeaveRequested.store(false, std::memory_order_release);
        gGangGroupJoinRequested.store(true, std::memory_order_release);
        LogRuntimef("FAM2 JOIN GROUP requested. Searching for a nearby NPC-led Grove Street group. manual_control=%s.",
            gManualControlEnabled.load(std::memory_order_acquire) ? "ON" : "OFF");
    }

    void RequestGangGroupLeave()
    {
        gGangGroupJoinRequested.store(false, std::memory_order_release);
        gGangGroupLeaveRequested.store(true, std::memory_order_release);
        LogRuntime("FAM2 LEAVE GROUP requested.");
    }

    void ShutdownGameBackend()
    {
        gRideWithGroveEnabled.store(false, std::memory_order_release);
        gGangCigaretteEnabled.store(false, std::memory_order_release);
        gGangBeerEnabled.store(false, std::memory_order_release);
        gPendingGangAction.store(0, std::memory_order_release);
        gPendingGangMoveStyle.store(-1, std::memory_order_release);
        gGangGroupJoinRequested.store(false, std::memory_order_release);
        gGangGroupLeaveRequested.store(false, std::memory_order_release);
        RequestStop();
        gReady.store(false, std::memory_order_release);
    }
}
