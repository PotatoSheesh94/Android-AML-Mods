#include "game_backend.h"

#include "ai_controller.h"
#include "vehicle_threat.h"

#include <atomic>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <ctime>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    using FindPlayerPedFn = void* (*)(int playerId);
    using GetPadFn = void* (*)(int padNumber);
    using GetWalkAxisFn = int16_t (*)(void* pad);
    using TaskNewFn = void* (*)(size_t size);
    using JumpConstructorFn = void (*)(void* task, int forceClimb);
    using FindActiveTaskFn = void* (*)(const void* taskManager, int taskType);
    using SetTaskFn = void (*)(void* taskManager, void* task, int priority, bool forceNewTask);
    using VehicleCollisionScanFn = void (*)(void* scanner, const void* ped, void** entities, int count);

    constexpr size_t kEntityMatrixOffset = 0x18;
    constexpr size_t kEntityPlacementOffset = 0x08;
    constexpr size_t kPhysicalMoveSpeedOffset = 0x68;
    constexpr size_t kPedIntelligenceOffset = 0x538;
    constexpr size_t kPedHealthOffset = 0x6AC;
    constexpr size_t kPedVehicleOffset = 0x708;
    constexpr size_t kPedFlagsOffset = 0x585;
    constexpr size_t kTaskManagerOffset = 0x08;

    constexpr int kTaskSimpleJump = 210;
    constexpr int kTaskComplexJump = 211;
    constexpr size_t kTaskComplexJumpArm64Size = 0x40;
    constexpr int kPhysicalResponsePriority = 0;
    constexpr float kPredictionHorizonSeconds = 2.5f;
    constexpr float kVehicleSafetyRadius = 2.2f;
    constexpr uint64_t kDodgeInputDurationMs = 650;
    constexpr uint64_t kJumpCooldownMs = 1800;

    struct Vector3 { float x, y, z; };

    FindPlayerPedFn gFindPlayerPed = nullptr;
    GetPadFn gGetPad = nullptr;
    GetWalkAxisFn gOriginalWalkLeftRight = nullptr;
    GetWalkAxisFn gOriginalWalkUpDown = nullptr;
    TaskNewFn gTaskNew = nullptr;
    JumpConstructorFn gJumpConstructor = nullptr;
    FindActiveTaskFn gFindActiveTask = nullptr;
    SetTaskFn gSetTask = nullptr;
    VehicleCollisionScanFn gOriginalVehicleCollisionScan = nullptr;
    const uint8_t* gCutsceneRunning = nullptr;

    std::atomic<bool> gReady{false};
    std::atomic<bool> gVehicleAvoidanceReady{false};
    std::atomic<int16_t> gDodgeStick{0};
    std::atomic<uint64_t> gDodgeUntilMs{0};
    std::atomic<uint64_t> gLastJumpMs{0};

    uint64_t MonotonicMilliseconds()
    {
        timespec ts{};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
            return 0;
        return static_cast<uint64_t>(ts.tv_sec) * 1000ULL
             + static_cast<uint64_t>(ts.tv_nsec / 1000000ULL);
    }

    template <typename T>
    T ReadField(const void* object, size_t offset)
    {
        if (!object)
            return T{};
        const auto* bytes = static_cast<const uint8_t*>(object);
        return *reinterpret_cast<const T*>(bytes + offset);
    }

    Vector3 EntityPosition(const void* entity)
    {
        void* matrix = ReadField<void*>(entity, kEntityMatrixOffset);
        if (matrix)
        {
            const auto* bytes = static_cast<const uint8_t*>(matrix);
            return *reinterpret_cast<const Vector3*>(bytes + 0x30);
        }
        return ReadField<Vector3>(entity, kEntityPlacementOffset);
    }

    Vector3 EntityMoveSpeed(const void* entity)
    {
        return ReadField<Vector3>(entity, kPhysicalMoveSpeedOffset);
    }

    bool IsAutonomousPlayerPad(void* pad)
    {
        if (!gReady.load(std::memory_order_acquire)
            || cjai::GetState() != cjai::State::Requested
            || !pad || !gFindPlayerPed || !gGetPad)
            return false;
        if (!gFindPlayerPed(-1))
            return false;
        return pad == gGetPad(0);
    }

    int16_t AutonomousLeftRight()
    {
        const uint64_t now = MonotonicMilliseconds();
        if (now < gDodgeUntilMs.load(std::memory_order_acquire))
            return gDodgeStick.load(std::memory_order_acquire);
        const uint64_t phase = (now / 4200ULL) % 4ULL;
        const bool idle = (now % 24000ULL) >= 19000ULL;
        return idle ? 0 : ((phase == 0 || phase == 3) ? 34 : -34);
    }

    int16_t AutonomousUpDown()
    {
        const uint64_t now = MonotonicMilliseconds();
        const bool idle = (now % 24000ULL) >= 19000ULL;
        return idle ? 0 : -104;
    }

    int16_t OnGetPedWalkLeftRight(void* pad)
    {
        if (IsAutonomousPlayerPad(pad))
            return AutonomousLeftRight();
        return gOriginalWalkLeftRight ? gOriginalWalkLeftRight(pad) : 0;
    }

    int16_t OnGetPedWalkUpDown(void* pad)
    {
        if (IsAutonomousPlayerPad(pad))
            return AutonomousUpDown();
        return gOriginalWalkUpDown ? gOriginalWalkUpDown(pad) : 0;
    }

#if defined(__aarch64__)
    bool IsPlayerEligibleForEvasion(const void* ped)
    {
        if (!ped || !gFindPlayerPed || gFindPlayerPed(-1) != ped)
            return false;
        if (ReadField<float>(ped, kPedHealthOffset) <= 0.0f)
            return false;
        const uint8_t flags = ReadField<uint8_t>(ped, kPedFlagsOffset);
        if ((flags & 0x03U) != 0U || ReadField<void*>(ped, kPedVehicleOffset))
            return false;
        if (gCutsceneRunning && *gCutsceneRunning != 0U)
            return false;
        return true;
    }

    int16_t LocalDodgeDirection(const void* ped,
                                const cjai::VehicleThreatInput& input,
                                int dodgeSide)
    {
        const float lateralX = -input.relativeVelocity.y * static_cast<float>(dodgeSide);
        const float lateralY = input.relativeVelocity.x * static_cast<float>(dodgeSide);
        void* matrix = ReadField<void*>(ped, kEntityMatrixOffset);
        if (!matrix)
            return dodgeSide > 0 ? 100 : -100;
        const auto* bytes = static_cast<const uint8_t*>(matrix);
        const Vector3 right = *reinterpret_cast<const Vector3*>(bytes);
        const float projection = lateralX * right.x + lateralY * right.y;
        return projection >= 0.0f ? 100 : -100;
    }

    void TryIssueJumpTask(void* ped, uint64_t now)
    {
        if (!gTaskNew || !gJumpConstructor || !gFindActiveTask || !gSetTask)
            return;
        const uint64_t lastJump = gLastJumpMs.load(std::memory_order_acquire);
        if (now >= lastJump && now - lastJump < kJumpCooldownMs)
            return;
        void* intelligence = ReadField<void*>(ped, kPedIntelligenceOffset);
        if (!intelligence)
            return;
        auto* taskManager = static_cast<uint8_t*>(intelligence) + kTaskManagerOffset;
        if (gFindActiveTask(taskManager, kTaskComplexJump)
            || gFindActiveTask(taskManager, kTaskSimpleJump))
            return;
        void* task = gTaskNew(kTaskComplexJumpArm64Size);
        if (!task)
            return;
        gJumpConstructor(task, 0);
        gSetTask(taskManager, task, kPhysicalResponsePriority, false);
        gLastJumpMs.store(now, std::memory_order_release);
    }

    void OnVehicleCollisionScan(void* scanner, const void* ped, void** entities, int count)
    {
        if (gOriginalVehicleCollisionScan)
            gOriginalVehicleCollisionScan(scanner, ped, entities, count);

        if (!gReady.load(std::memory_order_acquire)
            || !gVehicleAvoidanceReady.load(std::memory_order_acquire)
            || cjai::GetState() != cjai::State::Requested
            || !IsPlayerEligibleForEvasion(ped)
            || !entities || count <= 0)
            return;

        if (count > 16)
            count = 16;

        const Vector3 pedPosition = EntityPosition(ped);
        const Vector3 pedSpeed = EntityMoveSpeed(ped);
        bool foundThreat = false;
        float bestDistance = kVehicleSafetyRadius;
        cjai::VehicleThreatInput bestInput{};
        cjai::VehicleThreat bestThreat{false, 0.0f, 0.0f, 1};

        for (int i = 0; i < count; ++i)
        {
            const void* vehicle = entities[i];
            if (!vehicle)
                continue;
            const Vector3 vehiclePosition = EntityPosition(vehicle);
            const Vector3 vehicleSpeed = EntityMoveSpeed(vehicle);
            cjai::VehicleThreatInput input{
                {vehiclePosition.x - pedPosition.x, vehiclePosition.y - pedPosition.y},
                {(vehicleSpeed.x - pedSpeed.x) * 50.0f,
                 (vehicleSpeed.y - pedSpeed.y) * 50.0f},
                kPredictionHorizonSeconds,
                kVehicleSafetyRadius
            };
            const cjai::VehicleThreat threat = cjai::EvaluateVehicleThreat(input);
            if (threat.imminent && threat.closestDistance <= bestDistance)
            {
                foundThreat = true;
                bestDistance = threat.closestDistance;
                bestInput = input;
                bestThreat = threat;
            }
        }

        if (!foundThreat)
            return;

        const uint64_t now = MonotonicMilliseconds();
        gDodgeStick.store(LocalDodgeDirection(ped, bestInput, bestThreat.dodgeSide),
                          std::memory_order_release);
        gDodgeUntilMs.store(now + kDodgeInputDurationMs, std::memory_order_release);
        TryIssueJumpTask(const_cast<void*>(ped), now);
    }

    void InstallVehicleAvoidanceHook(uintptr_t gameLibrary)
    {
        const uintptr_t scannerAddress = aml->GetSym(
            gameLibrary,
            "_ZN33CVehiclePotentialCollisionScanner38ScanForVehiclePotentialCollisionEventsERK4CPedPP7CEntityi");
        void* scanner = reinterpret_cast<void*>(scannerAddress);
        if (!scanner)
        {
            logger->Print(LogP_Warn, "Vehicle collision scanner is not exported. CJ AI will keep basic wandering only.");
            return;
        }

        gCutsceneRunning = reinterpret_cast<const uint8_t*>(
            aml->GetSym(gameLibrary, "_ZN12CCutsceneMgr10ms_runningE"));
        gTaskNew = reinterpret_cast<TaskNewFn>(aml->GetSym(gameLibrary, "_ZN5CTasknwEm"));
        gJumpConstructor = reinterpret_cast<JumpConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN16CTaskComplexJumpC2Ei"));
        gFindActiveTask = reinterpret_cast<FindActiveTaskFn>(
            aml->GetSym(gameLibrary, "_ZNK12CTaskManager20FindActiveTaskByTypeEi"));
        gSetTask = reinterpret_cast<SetTaskFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager7SetTaskEP5CTaskib"));

        if (!aml->Hook(scanner, reinterpret_cast<void*>(&OnVehicleCollisionScan),
                       reinterpret_cast<void**>(&gOriginalVehicleCollisionScan))
            || !gOriginalVehicleCollisionScan)
        {
            logger->Print(LogP_Warn, "Could not hook the 2.11.311 vehicle collision scanner. CJ AI will keep basic wandering only.");
            return;
        }

        gVehicleAvoidanceReady.store(true, std::memory_order_release);
        if (gTaskNew && gJumpConstructor && gFindActiveTask && gSetTask)
            logger->Info("2.11.311 vehicle prediction and evasive jump tasks are available.");
        else
            logger->Print(LogP_Warn, "Vehicle prediction is active, but jump-task symbols are incomplete. Lateral evasion only.");
    }
#endif

    bool ResolveGameFunctions(uintptr_t gameLibrary)
    {
        if (!aml || !gameLibrary)
            return false;

        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gGetPad = reinterpret_cast<GetPadFn>(
            aml->GetSym(gameLibrary, "_ZN4CPad6GetPadEi"));
        void* walkLeftRight = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad19GetPedWalkLeftRightEv"));
        void* walkUpDown = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad16GetPedWalkUpDownEv"));

        if (!gFindPlayerPed || !gGetPad || !walkLeftRight || !walkUpDown)
        {
            logger->Error("2.11.311 gameplay symbols are incomplete. Required player and pad accessors were not exported.");
            return false;
        }

        if (!aml->Hook(walkLeftRight, reinterpret_cast<void*>(&OnGetPedWalkLeftRight),
                       reinterpret_cast<void**>(&gOriginalWalkLeftRight)))
        {
            logger->Error("Could not hook the 2.11.311 left-right pad accessor.");
            return false;
        }
        if (!aml->Hook(walkUpDown, reinterpret_cast<void*>(&OnGetPedWalkUpDown),
                       reinterpret_cast<void**>(&gOriginalWalkUpDown)))
        {
            logger->Error("Could not hook the 2.11.311 up-down pad accessor.");
            return false;
        }
        if (!gOriginalWalkLeftRight || !gOriginalWalkUpDown)
        {
            logger->Error("A pad accessor hook is missing its original function. Controller disabled.");
            return false;
        }

#if defined(__aarch64__) && defined(CJAI_ENABLE_EXPERIMENTAL_VEHICLE_AVOIDANCE)
        // Experimental path reads game entity/task fields and hooks the collision
        // scanner. Keep it opt-in until verified against a live 2.11.311 process.
        InstallVehicleAvoidanceHook(gameLibrary);
#endif
        return true;
    }
}

namespace cjai
{
    bool InitializeGameBackend()
    {
        if (gReady.load(std::memory_order_acquire))
            return true;
        const uintptr_t gameLibrary = aml ? aml->GetLib("libGame.so") : 0;
        if (!gameLibrary)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            return false;
        }
        if (!ResolveGameFunctions(gameLibrary))
            return false;
        gReady.store(true, std::memory_order_release);
        logger->Info("GTA SA 2.11.311 gameplay input hooks initialized.");
        return true;
    }

    void ShutdownGameBackend()
    {
        gReady.store(false, std::memory_order_release);
        gVehicleAvoidanceReady.store(false, std::memory_order_release);
        cjai::RequestStop();
    }
}
